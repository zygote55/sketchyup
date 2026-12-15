#include "automation/native_proposal.hpp"
#include "automation/native_assistant_session.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTimeZone>
#include <iostream>

using namespace sketchy;

namespace {
using namespace std::chrono_literals;
using Phase = OutcomeStore::Phase;
void check(bool pass, const char *message) {
    if (!pass)
        throw std::runtime_error(message);
}

template <typename Call>
void refuses(Call call, const char *code) {
    try {
        call();
    } catch (const InspectionError &error) {
        check(error.code() == code, error.what());
        return;
    }
    throw std::runtime_error("Expected a proposal refusal.");
}

struct Fixture {
    Document doc;
    Selection selection;
    QTemporaryDir dir;
    StagingSession::Clock::time_point monotonic{};
    QDateTime wall = QDateTime::fromSecsSinceEpoch(1800000000, QTimeZone::utc());
    std::optional<Phase> fault;
    int failures{}, writes{};
    bool busy{};
    NativeProposalService host{doc, dir.path(), options()};
    uint64_t listener = host.startListener({{"geometry.face", "geometry.translate"}, {}});
    NativeProposalService::Connection client = host.connect(listener);

    NativeProposalService::Options options() {
        auto options = nativeAssistantTransactionOptions();
        options.monotonic = [&] { return monotonic; };
        options.wallClock = [&] { return wall; };
        options.fault = [&](Phase phase) {
            if (phase == Phase::BeforeWrite)
                ++writes;
            if (fault == phase && failures) {
                --failures;
                throw OutcomeStoreError("IO_FAILURE", "Injected checkpoint failure");
            }
        };
        return {options, &selection, [&] { return busy; }};
    }
    QString documentId() const { return QString::fromStdString(doc.identity()); }
    QJsonObject begin(int ttl = 60) {
        return host.begin(client, documentId(), doc.revision(), ttl);
    }
    QJsonArray face() {
        return {QJsonObject{{"stepId", "face"},
                            {"input", compactCommandDescription("geometry.face")["example"]}}};
    }
    QString handle(const QJsonObject &draft) { return draft["draftHandle"].toString(); }
    void stage(const QJsonObject &draft) {
        host.append(client, handle(draft), 0, "create", CompactStepClass::Create, face());
    }
    QJsonObject seal(int ttl = 60) {
        const auto draft = begin(ttl);
        stage(draft);
        host.preview(client, handle(draft), 1);
        return draft;
    }
};

void ownershipAndApply() {
    Fixture f;
    const auto other = f.host.connect(f.listener);
    const auto draft = f.begin();
    const auto proposal = draft["proposalHandle"].toString();
    const auto secret = draft["resumeSecret"].toString();
    check(secret.size() == 43 && proposal.startsWith("p_") && f.handle(draft).startsWith("d_"),
          "Begin issues independent proposal and draft handles and a 256-bit proof.");
    refuses([&] { f.host.reserveEmbedded(); }, "PROPOSAL_BUSY");
    refuses([&] { f.host.begin(other, f.documentId(), f.doc.revision()); }, "PROPOSAL_BUSY");
    refuses([&] { f.host.status(f.client, proposal); }, "INVALID_HANDLE");
    const auto writes = f.writes;
    auto forbidden = f.face();
    forbidden.append(QJsonObject{
        {"stepId", "denied"},
        {"input", compactCommandDescription("material.create")["example"]}});
    refuses([&] {
        f.host.append(f.client, f.handle(draft), 0, "denied", CompactStepClass::Create, forbidden);
    }, "PERMISSION_DENIED");
    check(f.host.describe(f.client, f.handle(draft), 0)["commandCount"] == 0 &&
              f.host.diff(f.client, f.handle(draft), 0)["changes"].toArray().isEmpty() &&
              f.writes == writes,
          "Denied cumulative requests and draft reads have no durable effect.");
    f.stage(draft);
    check(f.host.snapshot(f.client, f.handle(draft), 1).bodies().size() == 1 && f.doc.bodies().empty(),
          "Draft staging is private.");
    check(f.host.append(f.client, f.handle(draft), 0, "create", CompactStepClass::Create,
                        f.face())["replayed"] == true, "A retry returns the existing append.");
    const auto sealed = f.host.preview(f.client, f.handle(draft), 1);
    check(sealed["status"] == "pending" && !sealed.contains("requestId") &&
              !sealed.contains("payloadHash") && !sealed.contains("resumeSecret"),
          "Seal exposes review state without durable identity or proof.");
    const auto sealWrites = f.writes;
    check(f.host.preview(f.client, f.handle(draft), 1) == sealed && f.writes == sealWrites,
          "A matching seal retry reuses its original request.");
    refuses([&] { f.host.reattach(other, proposal, secret); }, "INVALID_HANDLE");
    f.host.disconnect(f.client);
    refuses([&] { f.host.reattach(other, proposal, QString(43, 'z')); }, "INVALID_HANDLE");
    check(f.host.reattach(other, proposal, secret)["status"] == "pending",
          "A checked connection can resume a detached seal with its proof.");
    refuses([&] { f.host.discardDraft(other, f.handle(draft)); }, "INVALID_HANDLE");

    const auto pair = f.host.review()->pair;
    f.busy = true;
    refuses([&] { f.host.apply(pair); }, "EDITOR_BUSY");
    check(f.host.review()->status == "pending" && f.writes == sealWrites,
          "A busy gesture keeps review pending and requires a fresh Apply.");
    f.busy = false;
    check(f.host.apply(pair)["status"] == "committed" && f.doc.bodies().size() == 1,
          "Only the exact host review pair publishes.");
    refuses([&] { f.host.apply(pair); }, "INVALID_STATE");
    const auto revision = QString::number(f.doc.revision());
    f.doc.undo();
    check(f.doc.bodies().empty() && !f.doc.canUndo(), "Apply created exactly one undo entry.");
    const auto late = f.host.discardProposal(other, proposal);
    check(late["status"] == "applied" && late["appliedRevision"] == revision,
          "A late discard preserves the original outcome and applied revision.");
}

void expireAtDispatch() {
    Fixture f;
    const auto first = f.begin(2);
    f.monotonic += 3s;
    refuses([&] { f.stage(first); }, "TRANSACTION_EXPIRED");
    auto draft = f.begin(2);
    f.stage(draft);
    f.monotonic += 3s;
    refuses([&] { f.host.preview(f.client, f.handle(draft), 1); }, "TRANSACTION_EXPIRED");
    f.begin(2);
    f.monotonic += 3s;
    f.host.reserveEmbedded();
    f.host.releaseEmbedded();
    f.begin(2);
    f.monotonic += 3s;
    const auto next = f.begin();
    check(!f.handle(next).isEmpty() && !f.doc.canUndo(),
          "A valid begin can claim an expired slot before the timer runs");
}

void lifetimeAndClose() {
    Fixture f;
    const auto first = f.begin();
    f.host.disconnect(f.client);
    f.host.reserveEmbedded();
    f.client = f.host.connect(f.listener);
    refuses([&] { f.host.status(f.client, first["proposalHandle"].toString()); }, "INVALID_HANDLE");
    f.host.stopListener(f.listener);
    f.listener = f.host.startListener({{"geometry.face"}, {}});
    f.client = f.host.connect(f.listener);
    refuses([&] { f.begin(); }, "PROPOSAL_BUSY");
    f.host.releaseEmbedded();

    const auto draft = f.seal(3);
    const auto proposal = draft["proposalHandle"].toString();
    const auto pair = f.host.review()->pair;
    f.monotonic += 3s;
    const auto writes = f.writes;
    check(f.host.status(f.client, proposal)["status"] == "retiring" && f.writes == writes,
          "Expired status is observable before the timer without a checkpoint write.");
    f.host.disconnect(f.client);
    f.host.maintain();
    check(!f.host.review() && !f.doc.canUndo(), "The timer retires a detached expired seal.");
    f.client = f.host.connect(f.listener);
    const auto next = f.seal();
    refuses([&] { f.host.discard(pair); }, "INVALID_STATE");

    f.fault = Phase::BeforeWrite;
    f.failures = 2;
    const auto before = f.writes;
    check(!f.host.retireForClose() && f.writes == before + 2 && f.host.blocksClose(),
          "Close is fenced after one failed cleanup retry.");
    f.host.maintain();
    check(f.writes == before + 2 && f.host.review()->status == "retiring",
          "Timer ticks leave explicit retry available after bounded automatic cleanup.");
    refuses([&] { f.host.status(f.client, next["proposalHandle"].toString()); }, "INVALID_HANDLE");
    check(f.host.retryCleanup()["status"] == "aborted" && f.host.retireForClose(),
          "Verified cleanup allows close.");
}

void competingEditAndWallExpiry() {
    Fixture f;
    f.seal();
    f.host.apply(f.host.review()->pair);
    f.selection.sync(f.doc);
    const auto second = f.seal();
    const auto id = f.doc.bodies().begin()->first;
    f.selection.apply(f.doc, {{id, SelectionKind::Body, 0}}, SelectionMode::Replace);
    f.host.maintain();
    check(f.host.review() && f.host.review()->status == "pending",
          "A draft without a selection dependency survives unrelated native selection.");
    f.doc.undo();
    const auto secondProposal = second["proposalHandle"].toString();
    const auto writes = f.writes;
    check(f.host.status(f.client, secondProposal)["reason"] == "STALE_REVISION" &&
              f.writes == writes, "A competing edit makes the proposal ineligible without read effects.");
    f.host.maintain();
    f.doc.redo();
    check(!f.host.review() && f.host.status(f.client, secondProposal)["status"] == "aborted",
          "Undo and redo do not revive a retired review.");

    const auto wallDraft = f.seal(4);
    const auto wallProposal = wallDraft["proposalHandle"].toString();
    const auto wallPair = f.host.review()->pair;
    f.wall = f.wall.addSecs(5);
    f.fault = Phase::AfterRename;
    f.failures = 1;
    const auto revision = f.doc.revision();
    check(f.host.apply(wallPair)["status"] == "unknown" && f.doc.revision() == revision,
          "An uncertain final wall-clock expiry retains an abort intent.");
    check(f.host.reconcile()["status"] == "aborted" &&
              f.host.status(f.client, wallProposal)["reason"] == "EXPIRED" &&
              f.doc.revision() == revision, "Reconciliation preserves expiry and never publishes.");
}

void embeddedRetirementReplay() {
    Fixture f;
    f.seal();
    f.host.apply(f.host.review()->pair);
    const auto request = [&](const char *operation, QJsonObject fields) {
        fields["apiVersion"] = 1;
        fields["operation"] = operation;
        fields["documentId"] = f.documentId();
        return fields;
    };
    f.host.reserveEmbedded();
    auto backend = f.host.embeddedBackend();
    auto begun = backend.call(request("transaction.begin",
        {{"expectedRevision", QString::number(f.doc.revision())}, {"ttlSeconds", 30}}));
    const auto id = begun["transactionId"];
    backend.call(request("transaction.apply",
        {{"transactionId", id}, {"expectedVersion", 0}, {"operationId", "edit"},
         {"commands", QJsonArray{compactCommandDescription("geometry.face")["example"]}}}));
    const auto sealed = backend.call(request("transaction.preview",
        {{"transactionId", id}, {"expectedVersion", 1}}));
    QJsonObject pair{{"requestId", sealed["requestId"]}, {"payloadHash", sealed["payloadHash"]}};
    f.doc.undo();
    f.host.maintain();
    check(backend.call(request("transaction.cancel", pair))["result"].toObject()["reason"] ==
              "STALE_REVISION" && backend.call(request("transaction.commit", pair))["status"] == "aborted",
          "An exact embedded action receives the terminal outcome after host-first retirement.");

    f.host.reserveEmbedded();
    backend = f.host.embeddedBackend();
    begun = backend.call(request("transaction.begin",
        {{"expectedRevision", QString::number(f.doc.revision())}, {"ttlSeconds", 2}}));
    f.monotonic += 3s;
    f.host.maintain();
    check(backend.call(request("transaction.abort", {{"transactionId", begun["transactionId"]}}))
                  ["result"].toObject()["reason"] == "EXPIRED",
          "An embedded volatile abort is harmless after host expiry drops the draft.");
}

void uncertainOutcomes() {
    Fixture f;
    const auto draft = f.begin();
    f.stage(draft);
    f.fault = Phase::AfterRename;
    f.failures = 1;
    const auto proposal = draft["proposalHandle"].toString();
    check(f.host.preview(f.client, f.handle(draft), 1)["status"] == "unknown" &&
              f.host.uncertain() && f.host.blocksClose(), "Uncertain seal fences the native host.");
    const auto before = f.writes;
    check(f.host.status(f.client, proposal)["status"] == "unknown" && f.writes == before,
          "Uncertain client status performs no recovery.");
    check(f.host.reconcile()["status"] == "aborted" && !f.host.uncertain(),
          "Reconcile retires a verified uncertain seal.");
    f.seal();
    const auto pair = f.host.review()->pair;
    f.fault = Phase::BeforeWrite;
    f.failures = 1;
    try {
        f.host.apply(pair);
        throw std::logic_error("Expected a known Apply failure.");
    } catch (const OutcomeStoreError &) {
        check(!f.host.uncertain() && f.host.review()->pair == pair,
              "A known Apply failure preserves the exact eligible review.");
    }
    f.fault = Phase::AfterRename;
    f.failures = 1;
    check(f.host.apply(pair)["status"] == "unknown" && f.doc.bodies().empty(),
          "An uncertain Apply retains the candidate without publishing.");
    f.host.stopListener(f.listener);
    check(f.host.uncertain() && !f.host.retireForClose(),
          "Listener teardown preserves the uncertain host outcome.");
    check(f.host.reconcile()["status"] == "committed" && f.doc.bodies().size() == 1 &&
              !f.host.uncertain(), "Host-only reconciliation publishes the retained candidate once.");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        ownershipAndApply();
        expireAtDispatch();
        lifetimeAndClose();
        competingEditAndWallExpiry();
        embeddedRetirementReplay();
        uncertainOutcomes();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
