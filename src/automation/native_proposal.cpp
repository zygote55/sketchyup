#include "automation/native_proposal.hpp"
#include "automation/compact_preparation.hpp"
#include "automation/compact_targets.hpp"
#include "automation/inspection_session.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/native_assistant_grant.hpp"
#include "automation/native_assistant_session.hpp"
#include "automation/transactions.hpp"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <algorithm>
#include <array>
#include <limits>
#include <tuple>
#include <utility>

namespace sketchy {
namespace {
using namespace std::chrono_literals;
using Clock = StagingSession::Clock;
constexpr auto terminalLifetime = 5min;
constexpr auto expired = "EXPIRED";
constexpr auto stale = "STALE_REVISION";
constexpr auto discarded = "DISCARDED";
constexpr auto locked = "LOCKED_ENTITY";
using assistant_detail::NativeAssistantGrant;

[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}
[[noreturn]] void unavailable() {
    fail("INVALID_HANDLE", "The proposal or draft is unavailable.");
}
QByteArray wire(const QJsonObject &value) {
    return QJsonDocument(value).toJson(QJsonDocument::Compact);
}
QString randomToken(const char *prefix) {
    // Qt's system generator is backed by the operating system CSPRNG.
    std::array<quint32, 8> bytes{};
    QRandomGenerator::system()->fillRange(bytes.data(), qsizetype(bytes.size()));
    const auto raw = QByteArray::fromRawData(reinterpret_cast<const char *>(bytes.data()),
                                             qsizetype(sizeof(bytes)));
    const auto encoded = raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QString::fromLatin1(prefix) + QString::fromLatin1(encoded);
}
QByteArray verifier(const QString &secret) {
    return QCryptographicHash::hash(secret.toLatin1(), QCryptographicHash::Sha256);
}
bool equalVerifier(const QByteArray &expected, const QByteArray &actual) {
    volatile unsigned int difference = 0;
    for (qsizetype i = 0; i < 32; ++i)
        difference = difference | static_cast<unsigned char>(expected[i] ^ actual[i]);
    return difference == 0;
}
int remaining(Clock::time_point deadline, Clock::time_point now) {
    return int(std::max<int64_t>(
        0, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));
}
QJsonArray stepPrefix(const QJsonArray &steps, qsizetype size) {
    QJsonArray prefix;
    for (qsizetype i = 0; i < size; ++i)
        prefix.append(steps[i]);
    return prefix;
}
bool completion(const QJsonObject &result) {
    return result["status"] == "committed" || result["status"] == "aborted";
}
NativeProposalService::Pair pairFrom(const QJsonObject &object) {
    return {object["requestId"].toString(), object["payloadHash"].toString()};
}
void selectVersion(int expected, int actual) {
    if (expected != actual)
        throw InspectionError("STALE_STAGE_VERSION", "Use the current draft version.",
                              {{"currentVersion", actual}});
}
} // namespace

struct NativeProposalService::State {
    enum class Phase { Draft, Pending, Retiring, Unknown, Terminal };

    struct Record {
        uint64_t generation{};
        std::optional<Connection> replayOwner, attachment;
        QString draftHandle, handle;
        QByteArray proof;
        int version{};
        Clock::time_point deadline{};
        Clock::time_point terminalUntil{};
        Phase phase{Phase::Draft};
        QString reason, appliedRevision;
    };
    struct TargetKey {
        qsizetype index;
        QString token;
        CompactTargetKind kind;
        bool operator<(const TargetKey &other) const {
            return std::tie(index, token, kind) < std::tie(other.index, other.token, other.kind);
        }
    };
    struct Target {
        CompactDraftTarget resolve;
        // The checked lookup pins the exact occurrence hierarchy. Keep the
        // live identity for lock/scope rechecks through review and Apply.
        Id liveId;
    };
    struct Replay {
        QByteArray digest;
        qsizetype start, end;
        int version;
    };
    struct Slot {
        Origin origin{Origin::Embedded};
        Record record;
        QString transactionId;
        Document::SaveStamp base;
        uint64_t revision{};
        Scope scope;
        SelectionSet selection;
        Id context{};
        QJsonArray steps;
        std::map<TargetKey, Target> targets;
        std::map<QString, Replay> replays;
        std::vector<std::pair<qsizetype, Id>> resolvedScopes;
        Pair pair;
        QString abortReason;
        bool uncertainBegin{}, cleanupFailed{};
        QJsonObject summary;
        std::shared_ptr<const Document::PreparedEdit> edit;
    };

    Document &document;
    const QString outcomes;
    const Options options;
    const StagingSession::Now now;
    const Document::SaveStamp binding;
    const std::thread::id owner = std::this_thread::get_id();
    std::unique_ptr<TransactionCoordinator> actor;
    std::unique_ptr<TransactionDispatcher> dispatcher;
    InspectionSession inspection;
    std::optional<Grant> grant;
    uint64_t generation{}, nextConnection{}, embeddedGeneration{};
    std::set<uint64_t> connections;
    std::optional<Slot> slot;
    std::array<std::optional<Record>, 32> terminal;
    size_t nextTerminal{};
    Pair embeddedPair;
    QString embeddedDraft;
    QJsonObject embeddedOutcome, embeddedPairOutcome, embeddedPreviewRequest, embeddedPreview;
    std::optional<NativeAssistantGrant> embeddedGrant;
    bool embeddedHasRetirementReceipt{}, embeddedRetiredUnsealed{}, active{};

    State(Document &doc, QString root, Options opts)
        : document(doc), outcomes(std::move(root)), options(std::move(opts)),
          now(options.transactions.monotonic), binding(doc.saveStamp()) {
        if (!now)
            fail("INVALID_REQUEST", "The proposal service requires a monotonic clock.");
    }

    void checkOwner() const {
        if (std::this_thread::get_id() != owner)
            fail("WRONG_THREAD", "Use the proposal service on the document owner thread.");
    }
    void checkBinding() const {
        checkOwner();
        if (!document.owns(binding))
            fail("WRONG_DOCUMENT", "The bound document session has ended.");
    }
    void read() const {
        checkBinding();
        if (active)
            fail("REENTRANT_TRANSACTION", "The proposal service is already handling an action.");
    }
    auto mutate() {
        read();
        active = true;
        return qScopeGuard([this] { active = false; });
    }
    void ensureActor() {
        if (actor)
            return;
        auto nextActor = std::make_unique<TransactionCoordinator>(
            TransactionCoordinator::BorrowedDocument{document}, outcomes, options.transactions);
        auto nextDispatcher = std::make_unique<TransactionDispatcher>(
            *nextActor,
            TransactionDispatcher::Limits{1, options.transactions.staging.retainedBytes,
                                          options.transactions.staging.maximumTtlSeconds},
            now);
        actor = std::move(nextActor);
        dispatcher = std::move(nextDispatcher);
    }
    QString documentId() const { return QString::fromStdString(document.identity()); }
    QJsonObject request(const char *operation, QJsonObject fields = {}) const {
        fields["apiVersion"] = 1;
        fields["operation"] = operation;
        fields["documentId"] = documentId();
        return fields;
    }
    bool fenced() const {
        return (slot && slot->record.phase == Phase::Unknown) || (actor && actor->uncertain());
    }
    void ready() const {
        if (fenced())
            fail("OUTCOME_UNKNOWN", "Reconcile the native outcome before starting dependent work.");
    }
    void idle() const {
        if (options.busy && options.busy())
            fail("EDITOR_BUSY", "Finish the current modeling gesture and try again.");
    }
    void connection(Connection c) const {
        if (!grant || c.generation != generation || !connections.contains(c.id))
            unavailable();
    }
    const Slot &draft(Connection c, const QString &handle) const {
        connection(c);
        if (!slot || slot->origin != Origin::External || slot->record.phase != Phase::Draft ||
            slot->record.attachment != c || slot->record.draftHandle != handle)
            unavailable();
        return *slot;
    }
    const Record *record(const QString &handle, bool alias = false) const {
        const auto same = [&](const Record &r) {
            return r.generation == generation && r.phase != Phase::Draft &&
                   (alias ? r.draftHandle : r.handle) == handle;
        };
        if (slot && slot->origin == Origin::External && same(slot->record))
            return &slot->record;
        const auto time = now();
        for (const auto &entry : terminal)
            if (entry && same(*entry) && entry->terminalUntil > time)
                return &*entry;
        return nullptr;
    }
    const Record &owned(Connection c, const QString &handle, bool alias = false) const {
        connection(c);
        const auto *r = record(handle, alias);
        if (!r || (alias ? r->replayOwner : r->attachment) != c)
            unavailable();
        return *r;
    }

    auto &engineDraft(const Slot &task) const {
        return dispatcher->drafts_.at(task.transactionId);
    }
    void checkScope(const Slot &task, const Document &candidate, Id id, qsizetype index) const {
        if (task.scope.check)
            task.scope.check(candidate, id, index);
        if (id && options.selection && options.selection->locked(candidate, id))
            fail("LOCKED_ENTITY", "A proposed target is locked in the native editor.");
    }
    void checkTargets(const Slot &task, const std::map<TargetKey, Target> &targets) const {
        for (const auto &[key, target] : targets) {
            if (target.resolve(document) != target.liveId ||
                !matchesCompactTargetKind(document, target.liveId, key.kind))
                fail("STALE_REVISION", "The target no longer resolves in its original hierarchy.");
            checkScope(task, document, target.liveId, key.index);
        }
    }
    void checkPrepared(const Slot &task, const Document::PreparedEdit &edit) const {
        validateNativeAssistantEdit(document, options.selection, edit);
        for (const auto &[index, id] : task.resolvedScopes) {
            if (id && document.bodies().contains(id))
                checkScope(task, document, id, index);
            if (!id || edit.snapshot().bodies().contains(id))
                checkScope(task, edit.snapshot(), id, index);
        }
    }
    QString baseIneligibility(const Slot &task) const {
        if (now() >= task.record.deadline)
            return expired;
        if (!document.isCurrentSnapshot(task.base) || document.revision() != task.revision)
            return stale;
        if (options.selection &&
            ((task.scope.bindSelection && task.selection != options.selection->entities()) ||
             (task.scope.bindEditingContext && task.context != options.selection->context())))
            return stale;
        return {};
    }
    QString ineligible(const Slot &task) const {
        const auto baseReason = baseIneligibility(task);
        if (!baseReason.isEmpty())
            return baseReason;
        try {
            checkTargets(task, task.targets);
            if (task.edit)
                checkPrepared(task, *task.edit);
            else if (!task.transactionId.isEmpty()) {
                auto &underlying = engineDraft(task);
                if (underlying.stage) {
                    underlying.stage->checkProposal(document, underlying.stageId);
                    const auto edit =
                        underlying.stage->proposal(document, underlying.stageId, false);
                    checkPrepared(task, *edit);
                }
            }
        } catch (const InspectionError &error) {
            if (task.origin == Origin::Embedded && embeddedGrant &&
                (task.record.phase == Phase::Draft || embeddedPreview.isEmpty()) &&
                error.code() == locked)
                return locked;
            return error.code() == "STAGE_UNAVAILABLE" ? expired : stale;
        } catch (const CompactTargetError &) {
            return stale;
        }
        return {};
    }
    static void requireEligible(const QString &reason) {
        if (reason == expired)
            fail("TRANSACTION_EXPIRED", "The proposal lease has expired.");
        if (reason == locked)
            fail(locked, "The proposed edit affects a locked native entity.");
        if (!reason.isEmpty())
            fail("STALE_REVISION", "The model or an authorized target changed.");
    }
    void eligible(const Slot &task) const { requireEligible(ineligible(task)); }
    QJsonObject draftInfo(const Slot &task) const {
        return {{"status", "draft"}, {"draftHandle", task.record.draftHandle},
                {"stageVersion", task.record.version}, {"baseRevision", QString::number(task.revision)},
                {"expiresInMs", remaining(task.record.deadline, now())}};
    }
    QJsonObject projection(const Record &r) const {
        QString status;
        auto reason = r.reason;
        switch (r.phase) {
        case Phase::Draft: status = "draft"; break;
        case Phase::Pending:
            if (slot && &r == &slot->record)
                reason = baseIneligibility(*slot);
            status = reason.isEmpty() ? "pending" : "retiring";
            break;
        case Phase::Retiring: status = "retiring"; break;
        case Phase::Unknown: status = "unknown"; break;
        case Phase::Terminal: status = r.appliedRevision.isEmpty() ? "aborted" : "applied"; break;
        }
        QJsonObject result{{"status", status}, {"proposalHandle", r.handle},
                           {"expiresInMs", r.phase == Phase::Terminal
                                               ? 0 : remaining(r.deadline, now())}};
        if (!reason.isEmpty())
            result["reason"] = reason;
        if (!r.appliedRevision.isEmpty())
            result["appliedRevision"] = r.appliedRevision;
        return result;
    }
    QJsonObject previewProjection(const Record &r) const {
        auto receipt = projection(r);
        if (receipt["status"] == "pending" && slot && &r == &slot->record)
            receipt["summary"] = slot->summary;
        return receipt;
    }
    void dropStage() {
        if (slot && !slot->transactionId.isEmpty()) {
            dispatcher->drafts_.erase(slot->transactionId);
            slot->transactionId.clear();
        }
    }
    void drop() {
        dropStage();
        slot.reset();
    }
    void finish(const QJsonObject &outcome) {
        auto &task = *slot;
        if (task.origin == Origin::Embedded) {
            embeddedPair = task.pair;
            embeddedPairOutcome = outcome;
            embeddedOutcome = outcome;
            embeddedRetiredUnsealed = false;
            const auto reason = outcome["result"].toObject().value("reason");
            embeddedHasRetirementReceipt = embeddedGrant && outcome["status"] == "aborted" &&
                                 (reason == expired || reason == "expired_before_commit" ||
                                  reason == locked);
        } else if (grant && task.record.generation == generation) {
            auto r = std::move(task.record);
            r.phase = Phase::Terminal;
            r.terminalUntil = now() + terminalLifetime;
            if (outcome["status"] == "committed") {
                r.appliedRevision = outcome["result"].toObject()["revision"].toString();
                r.reason.clear();
            } else {
                const auto reason = outcome["result"].toObject()["reason"].toString();
                r.reason = reason == "expired_before_commit" ? expired : reason;
                if (r.reason.isEmpty())
                    r.reason = task.abortReason;
            }
            terminal[nextTerminal] = std::move(r);
            nextTerminal = (nextTerminal + 1) % terminal.size();
        }
        drop();
    }
    void latchAbort(QString reason) {
        auto &task = *slot;
        task.abortReason = std::move(reason);
        task.record.reason = task.abortReason;
        task.record.phase = Phase::Retiring;
        task.edit.reset();
        task.summary = {};
    }
    void unknown() {
        slot->record.phase = Phase::Unknown;
        slot->record.reason = "OUTCOME_UNKNOWN";
        slot->edit.reset();
        slot->summary = {};
    }
    QJsonObject hostStatus() const {
        if (!slot)
            return {{"status", "ready"}};
        if (slot->record.phase == Phase::Unknown)
            return {{"status", "unknown"}, {"reconciliationRequired", true}};
        if (slot->record.phase == Phase::Retiring)
            return {{"status", "retiring"}, {"reason", slot->abortReason},
                    {"cleanupFailed", slot->cleanupFailed}};
        return {{"status", "pending"}};
    }
    QJsonObject cleanup(int attempts) {
        auto &task = *slot;
        for (int i = 0; i < attempts; ++i) {
            try {
                const auto outcome =
                    actor->cancelNative(task.pair.requestId, task.pair.payloadHash, task.abortReason);
                if (outcome["status"] == "aborted") {
                    finish(outcome);
                    return outcome;
                }
                // An unexpected identity or commit is never evidence of a
                // verified abort. Retain the fence for native recovery.
                unknown();
                return hostStatus();
            } catch (const std::exception &) {
                if (actor->uncertain()) {
                    unknown();
                    return hostStatus();
                }
            }
        }
        task.cleanupFailed = true;
        return hostStatus();
    }
    QJsonObject retire(QString reason) {
        if (!slot)
            return hostStatus();
        if (slot->record.phase == Phase::Draft) {
            const QJsonObject outcome{{"status", "aborted"},
                                      {"result", QJsonObject{{"reason", reason}}}};
            const bool embedded = slot->origin == Origin::Embedded;
            const auto draft = slot->transactionId;
            drop();
            if (embedded) {
                embeddedOutcome = outcome;
                embeddedHasRetirementReceipt = embeddedGrant && (reason == expired || reason == locked);
                embeddedRetiredUnsealed = !draft.isEmpty() && draft == embeddedDraft;
                if (embeddedHasRetirementReceipt && embeddedRetiredUnsealed)
                    embeddedGrant->releaseOverride(draft);
            }
            return outcome;
        }
        if (slot->record.phase != Phase::Pending)
            return hostStatus();
        latchAbort(std::move(reason));
        return cleanup(2);
    }
    // Called only after authorizing a mutation against this owner's draft.
    // Retiring the draft invalidates the reference, so always throw afterwards.
    void checkMutableDraft(Slot &task) {
        const auto reason = ineligible(task);
        if (reason.isEmpty())
            return;
        retire(reason);
        requireEligible(reason);
    }
    void tick() {
        const auto time = now();
        for (auto &entry : terminal)
            if (entry && entry->terminalUntil <= time)
                entry.reset();
        if (!slot || (slot->record.phase != Phase::Draft && slot->record.phase != Phase::Pending))
            return;
        auto reason = ineligible(*slot);
        if (!reason.isEmpty())
            retire(std::move(reason));
    }
    Slot embeddedSlot() const {
        Slot task;
        task.base = document.saveStamp();
        task.revision = document.revision();
        task.record.deadline = Clock::time_point::max();
        return task;
    }
    [[noreturn]] void rejectRetiredEmbeddedDraft() const {
        const auto reason = embeddedOutcome.value("result").toObject().value("reason");
        const auto error = reason == locked
                               ? InspectionError(locked, "The proposed edit affects a locked native entity.")
                               : InspectionError("TRANSACTION_EXPIRED", "The proposal lease has expired.");
        throw assistant_detail::retiredNativeDraft(error, embeddedDraft, embeddedRetiredUnsealed);
    }
    QJsonObject stageBegin(Slot &task, const QJsonObject &arguments) {
        ensureActor();
        const auto reply = dispatcher->execute(arguments);
        task.transactionId = reply["transactionId"].toString();
        if (task.origin == Origin::Embedded) {
            embeddedDraft = task.transactionId;
            embeddedOutcome = {};
            embeddedPreviewRequest = {};
            embeddedPreview = {};
            embeddedHasRetirementReceipt = false;
            embeddedRetiredUnsealed = false;
        }
        task.record.deadline = engineDraft(task).expires;
        return reply;
    }
    QJsonObject seal(Slot &task, int expectedVersion) {
        ready();
        idle();
        auto &engine = engineDraft(task);
        selectVersion(expectedVersion, engine.version);
        if (!engine.stage)
            fail("EMPTY_TRANSACTION", "Stage an edit before sealing a proposal.");
        checkMutableDraft(task);
        auto edit = engine.stage->proposal(document, engine.stageId, false);
        const auto ttl = int(std::min<int64_t>(
            300, std::chrono::duration_cast<std::chrono::seconds>(task.record.deadline - now())
                     .count()));
        if (ttl < 1)
            fail("TRANSACTION_EXPIRED", "Less than one second remains to seal the proposal.");

        const auto page = engine.stage->changes(document, engine.stageId, 0, 16, false);
        const auto detail = engine.stage->describe(document, engine.stageId, false);
        QJsonArray measurements;
        const auto assertions = detail["createdIds"].toObject()["assertions"].toArray();
        for (qsizetype i = 0; i < std::min<qsizetype>(assertions.size(), 8); ++i)
            measurements.append(assertions[i]);
        auto mode = task.scope.mode;
        if (mode.isEmpty()) {
            for (const auto &value : engine.commands) {
                const auto scope = value.toObject()["scope"].toString();
                if (scope == "instance" || scope == "definition")
                    mode = mode.isEmpty() || mode == scope ? scope : "mixed";
            }
        }
        auto target = task.scope.target;
        if (target.isEmpty() && !task.targets.empty()) {
            const auto id = task.targets.begin()->second.liveId;
            target = QString::fromStdString(document.bodies().at(id)->name);
            if (target.isEmpty())
                target = QString::number(id);
            if (std::ranges::any_of(task.targets, [id](const auto &entry) {
                    return entry.second.liveId != id;
                }))
                target.clear();
        }
        QJsonObject summary{{"origin", task.origin == Origin::External ? "external" : "embedded"},
                            {"target", target.left(512)}, {"scope", mode.left(64)},
                            {"changeCount", page["changeCount"]}, {"changes", page["changes"]},
                            {"measurements", measurements}, {"baseRevision", page["baseRevision"]},
                            {"proposedRevision", page["proposedRevision"]}};
        const auto legacyHash = engine.compact ? QString{} : QString::fromLatin1(
            QCryptographicHash::hash(wire({{"apiVersion", 1}, {"documentId", documentId()},
                                          {"expectedRevision", QString::number(task.revision)},
                                          {"commands", engine.commands}, {"history", engine.history}}),
                                     QCryptographicHash::Sha256).toHex());
        const auto sealTime = now();
        QJsonObject durable;
        try {
            durable = actor->sealNative(*engine.stage, engine.stageId, ttl, legacyHash,
                                        [&](const QString &id, const QString &hash) {
                // No durable write starts unless the prospective identity is retained.
                eligible(task);
                task.pair = {id, hash};
                task.abortReason = "SEAL_FAILED";
                task.uncertainBegin = true;
            });
        } catch (...) {
            if (actor->uncertain()) {
                unknown();
                dropStage();
                return hostStatus();
            }
            task.pair = {};
            task.abortReason.clear();
            task.uncertainBegin = false;
            throw;
        }
        task.uncertainBegin = false;
        task.abortReason.clear();
        task.record.phase = Phase::Pending;
        task.record.deadline = std::min(task.record.deadline, sealTime + std::chrono::seconds(ttl));
        task.edit = std::move(edit);
        task.summary = std::move(summary);
        task.steps = {};
        task.replays.clear();
        auto reason = ineligible(task);
        const auto transactionId = task.transactionId;
        dropStage();
        if (!reason.isEmpty())
            return retire(std::move(reason));
        durable.remove("stageId");
        durable["transactionId"] = transactionId;
        durable["operation"] = "transaction.preview";
        durable["stageVersion"] = expectedVersion;
        durable["currentVersion"] = expectedVersion;
        durable["status"] = "sealed";
        durable["expiresInMs"] = remaining(task.record.deadline, now());
        return durable;
    }
    QJsonObject apply(const Pair &pair) {
        if (!slot || slot->record.phase != Phase::Pending || slot->pair != pair)
            fail("INVALID_STATE", "Apply requires the exact proposal currently eligible for review.");
        auto &task = *slot;
        auto reason = ineligible(task);
        if (!reason.isEmpty())
            return retire(std::move(reason));
        idle();
        try {
            const auto result = actor->commitNative(pair.requestId, pair.payloadHash,
                [&] { return now() < task.record.deadline; },
                [&] { latchAbort(expired); });
            if (completion(result)) {
                finish(result);
                return result;
            }
            unknown();
            return hostStatus();
        } catch (...) {
            if (actor->uncertain()) {
                unknown();
                return hostStatus();
            }
            if (task.record.phase == Phase::Retiring)
                return cleanup(1);
            throw;
        }
    }
    QJsonObject discard(const Pair &pair) {
        if (!slot || slot->record.phase != Phase::Pending || slot->pair != pair)
            fail("INVALID_STATE", "Discard requires the exact proposal currently under review.");
        auto reason = ineligible(*slot);
        return retire(reason.isEmpty() ? QString(discarded) : std::move(reason));
    }
    QJsonObject reconcile() {
        if (!slot || slot->record.phase != Phase::Unknown)
            return hostStatus();
        auto &task = *slot;
        if (task.pair.requestId.isEmpty() || task.pair.payloadHash.isEmpty())
            fail("OUTCOME_UNKNOWN", "The durable checkpoint has no verified proposal identity.");
        const auto result = actor->reconcileNative(task.pair.requestId, task.pair.payloadHash,
                                                   task.abortReason, task.uncertainBegin);
        if (result["status"] == "absent" && task.uncertainBegin) {
            const QJsonObject absent{{"status", "aborted"},
                                     {"result", QJsonObject{{"reason", task.abortReason}}}};
            finish(absent);
            return absent;
        }
        if (result["status"] == "aborted" ||
            (result["status"] == "committed" && task.abortReason.isEmpty() && !task.uncertainBegin)) {
            finish(result);
            return result;
        }
        return hostStatus();
    }
    std::optional<Review> review() const {
        if (!slot || slot->record.phase == Phase::Draft)
            return std::nullopt;
        const auto projected = projection(slot->record);
        const auto status = projected["status"].toString();
        return Review{slot->origin, slot->pair, status, projected["reason"].toString(),
                      status == "pending" ? slot->summary : QJsonObject{},
                      status == "pending" ? slot->edit : nullptr};
    }
};

NativeProposalService::NativeProposalService(Document &document, const QString &outcomes)
    : NativeProposalService(document, outcomes, Options{nativeAssistantTransactionOptions(), {}, {}}) {}
NativeProposalService::NativeProposalService(Document &document, const QString &outcomes,
                                               Options options)
    : state_(std::make_unique<State>(document, outcomes, std::move(options))) {}
NativeProposalService::~NativeProposalService() = default;

uint64_t NativeProposalService::startListener(Grant grant) {
    auto guard = state_->mutate();
    if (state_->grant)
        fail("INVALID_STATE", "Stop the current proposal listener before starting one.");
    const auto registered = compactCommandNames();
    for (const auto &command : grant.commands)
        if (!registered.contains(command))
            fail("PERMISSION_DENIED", "The proposal grant includes an unregistered command.");
    if ((grant.scope.bindSelection || grant.scope.bindEditingContext) && !state_->options.selection)
        fail("INVALID_REQUEST", "The requested proposal scope requires native editor metadata.");
    if (state_->generation == std::numeric_limits<uint64_t>::max())
        fail("LIMIT_EXCEEDED", "Proposal listener generation space is exhausted.");
    state_->grant = std::move(grant);
    return ++state_->generation;
}
NativeProposalService::Connection NativeProposalService::connect(uint64_t generation) {
    auto guard = state_->mutate();
    if (!state_->grant || generation != state_->generation)
        unavailable();
    if (state_->nextConnection == std::numeric_limits<uint64_t>::max())
        fail("LIMIT_EXCEEDED", "Proposal connection identity space is exhausted.");
    const auto id = ++state_->nextConnection;
    state_->connections.insert(id);
    return {generation, id};
}
void NativeProposalService::disconnect(Connection connection) {
    auto guard = state_->mutate();
    if (connection.generation != state_->generation || !state_->connections.erase(connection.id))
        return;
    const auto detach = [&](State::Record &record) {
        if (record.attachment == connection)
            record.attachment.reset();
        if (record.replayOwner == connection)
            record.replayOwner.reset();
    };
    for (auto &entry : state_->terminal)
        if (entry)
            detach(*entry);
    if (!state_->slot || state_->slot->origin != Origin::External)
        return;
    auto &record = state_->slot->record;
    if (record.phase == State::Phase::Draft && record.attachment == connection)
        state_->drop();
    else
        detach(record);
}
void NativeProposalService::stopListener(uint64_t generation) {
    auto guard = state_->mutate();
    if (!state_->grant || generation != state_->generation)
        return;
    state_->grant.reset();
    state_->connections.clear();
    state_->terminal = {};
    state_->nextTerminal = 0;
    if (state_->slot && state_->slot->origin == Origin::External) {
        auto &record = state_->slot->record;
        record.attachment.reset();
        record.replayOwner.reset();
        record.proof.clear();
        state_->retire("LISTENER_STOPPED");
    }
}

QJsonObject NativeProposalService::begin(Connection connection, const QString &documentId,
                                         uint64_t expectedRevision, int ttlSeconds,
                                         const QJsonObject &history) {
    auto guard = state_->mutate();
    state_->connection(connection);
    if (documentId != state_->documentId())
        fail("WRONG_DOCUMENT", "Use the document ID of the bound model.");
    if (expectedRevision != state_->document.revision())
        fail("STALE_REVISION", "Start the draft at the current document revision.");
    if (ttlSeconds < 1 || ttlSeconds > 300)
        fail("INVALID_REQUEST", "The draft lifetime must be between 1 and 300 seconds.");
    if (wire(history).size() > transactionRequestBytes)
        fail("LIMIT_EXCEEDED", "Draft history exceeds the request budget.");
    if (history.contains("assistant") && history["assistant"] != false)
        fail("PERMISSION_DENIED", "This connection cannot set embedded assistant history metadata.");
    const auto request = state_->request("transaction.begin",
        {{"expectedRevision", QString::number(expectedRevision)}, {"ttlSeconds", ttlSeconds},
         {"history", history}});
    for (const auto &value : transactionCatalog())
        if (value.toObject()["name"] == "transaction.begin")
            inspection_detail::validateParameters(request, value.toObject()["parameters"].toObject());

    state_->ready();
    state_->tick();
    state_->ready();
    if (state_->slot)
        fail("PROPOSAL_BUSY", "A modeling task is already under preparation or review.");
    State::Slot task;
    task.origin = Origin::External;
    task.scope = state_->grant->scope;
    task.base = state_->document.saveStamp();
    task.revision = expectedRevision;
    if (state_->options.selection) {
        if (task.scope.bindSelection)
            task.selection = state_->options.selection->entities();
        if (task.scope.bindEditingContext)
            task.context = state_->options.selection->context();
    }
    auto &record = task.record;
    record.generation = connection.generation;
    record.replayOwner = connection;
    record.attachment = connection;
    record.draftHandle = randomToken("d_");
    record.handle = randomToken("p_");
    const auto secret = randomToken("");
    record.proof = verifier(secret);
    state_->stageBegin(task, request);
    auto result = state_->draftInfo(task);
    result["proposalHandle"] = record.handle;
    result["resumeSecret"] = secret;
    state_->slot = std::move(task);
    return result;
}

QJsonObject NativeProposalService::append(Connection connection, const QString &draftHandle,
                                          int expectedVersion, const QString &operationId,
                                          CompactStepClass wrapper, const QJsonArray &steps,
                                          const CompactDraftTargetLookup &lookup) {
    auto guard = state_->mutate();
    auto &task = const_cast<State::Slot &>(state_->draft(connection, draftHandle));
    state_->ready();
    static const QRegularExpression token("\\A[A-Za-z0-9_-]{1,128}\\z");
    if (!token.match(operationId).hasMatch())
        fail("INVALID_REQUEST", "Supply a valid operation ID.");
    if (wire({{"steps", steps}}).size() > transactionRequestBytes)
        fail("LIMIT_EXCEEDED", "Compact append exceeds the request budget.");
    checkAutomationDepth(wire({{"steps", steps}}));

    const auto prior = task.replays.find(operationId);
    const auto replay = prior != task.replays.end();
    auto batch = [&] {
        try {
            return compileCompactSteps(replay ? stepPrefix(task.steps, prior->second.start) : task.steps,
                                       steps, wrapper);
        } catch (const CompactStepError &error) {
            if (!replay || (error.code() != "INVALID_STEP_REFERENCE" &&
                            error.code() != "EMPTY_TRANSACTION"))
                throw;
            return compileCompactSteps(task.steps, steps, wrapper);
        }
    }();
    for (const auto &step : batch.steps)
        if (!state_->grant->commands.contains(step.toObject()["input"].toObject()["command"].toString()))
            fail("PERMISSION_DENIED", "A compact step is outside this listener's command grant.");

    state_->checkMutableDraft(task);
    const auto digest = QCryptographicHash::hash(
        wire({{"wrapper", int(wrapper)}, {"expectedVersion", expectedVersion}, {"steps", batch.steps}}),
        QCryptographicHash::Sha256);
    const auto receipt = [&](int version) {
        return QJsonObject{{"status", "draft"}, {"draftHandle", draftHandle},
                           {"operationId", operationId}, {"stageVersion", version},
                           {"currentVersion", task.record.version}, {"replayed", replay}};
    };
    const auto conflict = [&] {
        throw InspectionError("REQUEST_CONFLICT", "Operation ID already belongs to another append.",
                              {{"currentVersion", task.record.version}});
    };
    if (replay) {
        if (prior->second.digest == digest)
            return receipt(prior->second.version);
        if (batch.steps == stepPrefix(task.steps, prior->second.end))
            conflict();
    }

    auto targets = task.targets;
    if (replay)
        std::erase_if(targets, [&](const auto &entry) {
            return entry.first.index >= batch.incomingOffset;
        });
    for (auto i = batch.incomingOffset; i < batch.steps.size(); ++i) {
        const auto input = batch.steps[i].toObject()["input"].toObject();
        for (const auto &target : compactStepHandles(input)) {
            const State::TargetKey key{i, target.token, target.kind};
            if (targets.contains(key))
                continue;
            const auto path = "/steps/" + QString::number(i - batch.incomingOffset) + "/input" +
                              target.fieldPath;
            try {
                if (!lookup)
                    unavailable();
                auto resolve = lookup(target.token, target.kind, draftHandle, task.record.version);
                if (!resolve)
                    unavailable();
                const auto id = resolve(state_->document);
                if (!matchesCompactTargetKind(state_->document, id, target.kind))
                    unavailable();
                state_->checkScope(task, state_->document, id, i);
                targets.emplace(key, State::Target{std::move(resolve), id});
            } catch (const CompactTargetError &error) {
                throw CompactStepError(error.code.toStdString(), "The target is unavailable in this scope.",
                                       path, false, error.details);
            } catch (const InspectionError &error) {
                throw CompactStepError(error.code(), error.what(), path, false, error.details());
            }
        }
    }
    if (replay)
        conflict();
    selectVersion(expectedVersion, task.record.version);
    const CompactTargetResolver resolve = [&](const QString &handle, CompactTargetKind kind,
                                               const Document &candidate, qsizetype index) {
        const auto found = targets.find(State::TargetKey{index, handle, kind});
        if (found == targets.end())
            unavailable();
        try {
            return found->second.resolve(candidate);
        } catch (const CompactTargetError &error) {
            throw InspectionError(error.code.toStdString(), "Target no longer resolves in the draft.");
        }
    };
    std::vector<std::pair<qsizetype, Id>> resolvedScopes;
    resolvedScopes.reserve(size_t(batch.steps.size()) * 2);
    const CompactScopeCheck scope = [&](const Document &candidate, Id id, qsizetype index) {
        state_->checkScope(task, candidate, id, index);
        resolvedScopes.emplace_back(index, id);
    };
    auto replays = task.replays;
    replays.emplace(operationId, State::Replay{digest, batch.incomingOffset, batch.steps.size(),
                                                task.record.version + 1});
    CompactPreparation preparation{batch, resolve, {}, scope};
    const auto result = state_->dispatcher->dispatch(
        state_->request("transaction.apply", {{"transactionId", task.transactionId},
                                              {"expectedVersion", expectedVersion},
                                              {"operationId", operationId}}),
        InspectionSurface::External, &preparation);
    task.record.version = result["stageVersion"].toInt();
    task.steps = std::move(batch.steps);
    task.targets = std::move(targets);
    task.replays = std::move(replays);
    task.resolvedScopes = std::move(resolvedScopes);
    return receipt(task.record.version);
}

QJsonObject NativeProposalService::preview(Connection connection, const QString &draftHandle,
                                           int expectedVersion) {
    auto guard = state_->mutate();
    state_->connection(connection);
    if (const auto *existing = state_->record(draftHandle, true)) {
        if (existing->replayOwner != connection)
            unavailable();
        selectVersion(expectedVersion, existing->version);
        return state_->previewProjection(*existing);
    }
    auto &task = const_cast<State::Slot &>(state_->draft(connection, draftHandle));
    const auto handle = task.record.handle;
    state_->seal(task, expectedVersion);
    return state_->previewProjection(state_->owned(connection, handle));
}
const Document &NativeProposalService::snapshot(Connection connection, const QString &draftHandle,
                                                int expectedVersion) const {
    state_->read();
    const auto &task = state_->draft(connection, draftHandle);
    selectVersion(expectedVersion, task.record.version);
    state_->eligible(task);
    return state_->dispatcher->compactSnapshot(task.transactionId, expectedVersion);
}
QJsonObject NativeProposalService::describe(Connection connection, const QString &draftHandle,
                                            int expectedVersion) const {
    state_->read();
    const auto &task = state_->draft(connection, draftHandle);
    selectVersion(expectedVersion, task.record.version);
    state_->eligible(task);
    auto result = state_->draftInfo(task);
    result["commandCount"] = task.steps.size();
    auto &draft = state_->engineDraft(task);
    if (draft.stage) {
        const auto underlying = draft.stage->describe(state_->document, draft.stageId, false);
        result["changeCount"] = underlying["changeCount"];
        result["proposedRevision"] = underlying["proposedRevision"];
    }
    return result;
}
QJsonObject NativeProposalService::diff(Connection connection, const QString &draftHandle,
                                        int expectedVersion, size_t offset, size_t limit) const {
    state_->read();
    const auto &task = state_->draft(connection, draftHandle);
    selectVersion(expectedVersion, task.record.version);
    state_->eligible(task);
    if (!limit || limit > 100)
        fail("INVALID_REQUEST", "Diff pages must contain between 1 and 100 records.");
    auto &draft = state_->engineDraft(task);
    if (!draft.stage) {
        if (offset)
            fail("INVALID_REQUEST", "The draft diff offset is outside the available change rows.");
        auto result = state_->draftInfo(task);
        result["changes"] = QJsonArray{};
        result["offset"] = 0;
        result["nextOffset"] = QJsonValue::Null;
        return result;
    }
    auto result = draft.stage->changes(state_->document, draft.stageId, offset, limit, false);
    result.remove("stageId");
    result["draftHandle"] = draftHandle;
    result["stageVersion"] = task.record.version;
    return result;
}
QJsonObject NativeProposalService::discardDraft(Connection connection, const QString &draftHandle) {
    auto guard = state_->mutate();
    state_->connection(connection);
    if (const auto *existing = state_->record(draftHandle, true)) {
        if (existing->replayOwner != connection)
            unavailable();
        const auto handle = existing->handle;
        if (existing->phase == State::Phase::Pending)
            state_->discard(state_->slot->pair);
        return state_->projection(state_->owned(connection, handle));
    }
    (void)state_->draft(connection, draftHandle);
    state_->drop();
    return {{"status", "discarded"}, {"draftHandle", draftHandle}};
}
QJsonObject NativeProposalService::discardProposal(Connection connection,
                                                   const QString &proposalHandle) {
    auto guard = state_->mutate();
    const auto &existing = state_->owned(connection, proposalHandle);
    if (existing.phase == State::Phase::Pending)
        state_->discard(state_->slot->pair);
    return state_->projection(state_->owned(connection, proposalHandle));
}
QJsonObject NativeProposalService::status(Connection connection, const QString &proposalHandle) const {
    state_->read();
    return state_->projection(state_->owned(connection, proposalHandle));
}
QJsonObject NativeProposalService::reattach(Connection connection, const QString &proposalHandle,
                                             const QString &resumeSecret) {
    auto guard = state_->mutate();
    state_->connection(connection);
    if (resumeSecret.size() != 43)
        unavailable();
    const auto proof = verifier(resumeSecret);
    auto *existing = const_cast<State::Record *>(state_->record(proposalHandle));
    const QByteArray dummy(32, '\0');
    const bool valid = equalVerifier(existing ? existing->proof : dummy, proof);
    if (!valid || !existing || (existing->attachment && existing->attachment != connection))
        unavailable();
    existing->attachment = connection;
    return state_->projection(*existing);
}

std::optional<NativeProposalService::Review> NativeProposalService::review() const {
    state_->read();
    return state_->review();
}
QJsonObject NativeProposalService::apply(const Pair &pair) {
    auto guard = state_->mutate();
    return state_->apply(pair);
}
QJsonObject NativeProposalService::discard(const Pair &pair) {
    auto guard = state_->mutate();
    return state_->discard(pair);
}
QJsonObject NativeProposalService::retryCleanup() {
    auto guard = state_->mutate();
    if (!state_->slot || state_->slot->record.phase != State::Phase::Retiring)
        return state_->hostStatus();
    return state_->cleanup(1);
}
QJsonObject NativeProposalService::reconcile() {
    auto guard = state_->mutate();
    return state_->reconcile();
}
void NativeProposalService::maintain() {
    auto guard = state_->mutate();
    state_->tick();
}
bool NativeProposalService::uncertain() const {
    state_->checkBinding();
    return state_->fenced();
}
bool NativeProposalService::blocksClose() const {
    state_->checkBinding();
    return state_->fenced() ||
           (state_->slot && state_->slot->record.phase == State::Phase::Retiring);
}
bool NativeProposalService::retireForClose() {
    auto guard = state_->mutate();
    if (state_->fenced())
        return false;
    state_->grant.reset();
    state_->connections.clear();
    state_->terminal = {};
    state_->nextTerminal = 0;
    if (state_->slot) {
        auto &record = state_->slot->record;
        record.attachment.reset();
        record.replayOwner.reset();
        record.proof.clear();
        state_->retire("DOCUMENT_CLOSED");
    }
    state_->embeddedHasRetirementReceipt = false;
    return !state_->slot;
}

void NativeProposalService::reserveEmbedded() {
    auto guard = state_->mutate();
    state_->ready();
    state_->tick();
    state_->ready();
    if (state_->slot)
        fail("PROPOSAL_BUSY", "A modeling task is already under preparation or review.");
    if (state_->embeddedGeneration == std::numeric_limits<uint64_t>::max())
        fail("LIMIT_EXCEEDED", "Embedded task identity space is exhausted.");
    ++state_->embeddedGeneration;
    state_->embeddedPair = {};
    state_->embeddedDraft.clear();
    state_->embeddedOutcome = {};
    state_->embeddedPairOutcome = {};
    state_->embeddedPreviewRequest = {};
    state_->embeddedPreview = {};
    state_->embeddedGrant.reset();
    state_->embeddedHasRetirementReceipt = false;
    state_->embeddedRetiredUnsealed = false;
    state_->slot = state_->embeddedSlot();
}
void NativeProposalService::releaseEmbedded() {
    auto guard = state_->mutate();
    if (state_->slot && state_->slot->origin == Origin::Embedded)
        state_->retire(discarded);
    state_->embeddedHasRetirementReceipt = false;
    state_->inspection.clear();
}
std::optional<NativeProposalService::Review> NativeProposalService::embeddedReview() const {
    state_->read();
    if (!state_->slot || state_->slot->origin != Origin::Embedded)
        return std::nullopt;
    return state_->review();
}
AssistantBackend NativeProposalService::embeddedBackend() {
    return makeEmbeddedBackend(nullptr);
}
AssistantBackend NativeProposalService::embeddedBackend(const AssistantTask::Options &options) {
    return makeEmbeddedBackend(&options);
}
AssistantBackend
NativeProposalService::makeEmbeddedBackend(const AssistantTask::Options *options) {
    state_->read();
    if (!state_->slot || state_->slot->origin != Origin::Embedded)
        fail("INVALID_STATE", "Reserve the native modeling slot before starting an assistant task.");
    if (options) {
        if (state_->embeddedGrant || !state_->embeddedDraft.isEmpty())
            fail("INVALID_STATE", "Bind the assistant grant once before staging.");
        state_->embeddedGrant.emplace(*options, state_->document, state_->options.selection);
    }
    const auto generation = state_->embeddedGeneration;
    return {
        [this, generation](const QJsonObject &request) -> QJsonObject {
            auto guard = state_->mutate();
            if (generation != state_->embeddedGeneration)
                fail("INVALID_STATE", "The embedded task has ended.");
            const auto bytes = wire(request);
            if (bytes.size() > transactionRequestBytes)
                fail("LIMIT_EXCEEDED", "Native request exceeds its byte budget.");
            checkAutomationDepth(bytes);
            if (request.contains("query") == request.contains("operation"))
                fail("INVALID_REQUEST", "Use exactly one native request discriminator.");
            auto *grant = state_->embeddedGrant ? &*state_->embeddedGrant : nullptr;
            if (request.contains("query")) {
                NativeAssistantGrant::authorizeQuery(grant, request, false);
                return state_->inspection.execute(
                    state_->document, request,
                    NativeAssistantGrant::querySelection(grant, request, state_->options.selection));
            }

            const auto operation = request["operation"].toString();
            const auto catalog = transactionCatalog(state_->options.transactions.staging.maximumTtlSeconds);
            bool registered = false;
            for (const auto &value : catalog) {
                const auto spec = value.toObject();
                if (spec["name"] != operation)
                    continue;
                // The dispatcher validates apply after the task grant rejects forbidden commands.
                if (!grant || operation != "transaction.apply")
                    inspection_detail::validateParameters(request, spec["parameters"].toObject());
                registered = true;
                break;
            }
            if (!registered)
                fail("UNSUPPORTED_CAPABILITY", "The native assistant exposes registered transactions.");
            if (request["apiVersion"] != 1)
                fail("UNSUPPORTED_VERSION", "Transactions require API version 1.");
            if (request["documentId"] != state_->documentId())
                fail("WRONG_DOCUMENT", "The transaction targets another document.");
            const bool ownsSlot = state_->slot && state_->slot->origin == Origin::Embedded;
            const auto pair = pairFrom(request);
            if (operation == "transaction.status" || operation == "transaction.commit" ||
                operation == "transaction.cancel") {
                if (!state_->embeddedPair.requestId.isEmpty() && state_->embeddedPair == pair)
                    return state_->embeddedPairOutcome;
                if (!ownsSlot || state_->slot->pair != pair)
                    unavailable();
                if (operation == "transaction.status" ||
                    state_->slot->record.phase != State::Phase::Pending)
                    return state_->hostStatus();
                return operation == "transaction.commit" ? state_->apply(pair) : state_->discard(pair);
            }
            if (operation == "transaction.reconcile")
                return ownsSlot ? state_->reconcile() : state_->embeddedOutcome;
            if (operation == "transaction.abort") {
                if (state_->embeddedDraft.isEmpty() || request["transactionId"] != state_->embeddedDraft)
                    fail("TRANSACTION_UNAVAILABLE", "The embedded draft is unavailable.");
                if (!ownsSlot || !state_->embeddedOutcome.isEmpty())
                    return state_->embeddedOutcome;
                auto &task = *state_->slot;
                const auto reason = state_->ineligible(task);
                if (!reason.isEmpty() || task.record.phase != State::Phase::Draft)
                    return state_->retire(reason.isEmpty() ? QString(discarded) : reason);
                // The assistant can abandon its staging and start over in
                // this same task. The panel releases the reservation at task end.
                const auto draft = task.transactionId;
                state_->dropStage();
                if (grant)
                    grant->releaseOverride(draft);
                task.record.deadline = Clock::time_point::max();
                state_->embeddedOutcome = {
                    {"status", "aborted"}, {"result", QJsonObject{{"reason", discarded}}}};
                return state_->embeddedOutcome;
            }
            if (!ownsSlot) {
                if (grant && state_->embeddedHasRetirementReceipt) {
                    if (!state_->embeddedDraft.isEmpty() &&
                        request["transactionId"] == state_->embeddedDraft)
                        state_->rejectRetiredEmbeddedDraft();
                    if (operation == "transaction.begin") {
                        if (!state_->embeddedRetiredUnsealed)
                            fail("STAGE_LIMIT", "This task already sealed a proposal.");
                        state_->ready();
                        state_->idle();
                        if (state_->slot)
                            fail("PROPOSAL_BUSY", "A modeling task is already under preparation or review.");
                        auto task = state_->embeddedSlot();
                        auto reply = state_->stageBegin(task, request);
                        state_->slot = std::move(task);
                        return reply;
                    }
                }
                fail("TRANSACTION_UNAVAILABLE", "The embedded task has released its modeling slot.");
            }
            auto &task = *state_->slot;
            state_->ready();
            state_->idle();
            if (operation == "transaction.begin") {
                state_->eligible(task);
                if (!task.transactionId.isEmpty() || task.record.phase != State::Phase::Draft)
                    fail("PROPOSAL_BUSY", "The embedded task already has a private draft.");
                return state_->stageBegin(task, request);
            }
            if (grant && operation == "transaction.preview" &&
                request == state_->embeddedPreviewRequest && task.record.phase == State::Phase::Pending) {
                const auto reason = state_->ineligible(task);
                if (!reason.isEmpty()) {
                    const auto outcome = state_->retire(reason);
                    if (outcome["status"] != "aborted")
                        fail("OUTCOME_UNKNOWN", "The native proposal requires reconciliation.");
                    if (state_->embeddedHasRetirementReceipt)
                        state_->rejectRetiredEmbeddedDraft();
                    State::requireEligible(reason);
                }
                auto receipt = state_->embeddedPreview;
                receipt["expiresInMs"] = remaining(task.record.deadline, state_->now());
                return receipt;
            }
            if (task.transactionId.isEmpty() || request["transactionId"] != task.transactionId) {
                if (grant)
                    fail("TRANSACTION_UNAVAILABLE", "The embedded draft is unavailable.");
                unavailable();
            }
            const auto reason = state_->ineligible(task);
            if (grant && (reason == expired || reason == locked)) {
                state_->retire(reason);
                state_->rejectRetiredEmbeddedDraft();
            }
            State::requireEligible(reason);
            if (operation == "transaction.inspect")
                NativeAssistantGrant::authorizeQuery(grant, request["request"].toObject(), true);
            try {
                if (operation == "transaction.preview") {
                    auto result = state_->seal(task, request["expectedVersion"].toInt());
                    if (result["status"] == "unknown" || result["status"] == "retiring")
                        fail("OUTCOME_UNKNOWN", "The native proposal requires reconciliation.");
                    if (result["status"] != "sealed") {
                        if (grant && state_->embeddedHasRetirementReceipt)
                            state_->rejectRetiredEmbeddedDraft();
                        fail("TRANSACTION_EXPIRED", "The proposal retired before review.");
                    }
                    if (grant) {
                        state_->embeddedPreviewRequest = request;
                        state_->embeddedPreview = result;
                    }
                    return result;
                }
                const auto dispatch = [this, grant](const QJsonObject &call) {
                    return state_->dispatcher->execute(
                        call, InspectionSurface::Shared,
                        grant && grant->compact() ? InstanceEditPolicy::RejectImplicitPromotion
                                                  : InstanceEditPolicy::AllowImplicitPromotion);
                };
                return operation == "transaction.apply"
                           ? NativeAssistantGrant::apply(grant, request, dispatch)
                           : dispatch(request);
            } catch (const InspectionError &error) {
                if (grant && error.code() == "TRANSACTION_EXPIRED" &&
                    state_->slot && state_->slot->record.phase == State::Phase::Draft)
                    state_->retire(expired);
                if (grant && state_->embeddedHasRetirementReceipt &&
                    request["transactionId"] == state_->embeddedDraft)
                    state_->rejectRetiredEmbeddedDraft();
                throw;
            }
        },
        [this, generation] {
            state_->checkBinding();
            if (generation != state_->embeddedGeneration)
                fail("INVALID_STATE", "The embedded task has ended.");
            const auto &doc = state_->document;
            return QJsonObject{{"apiVersion", 1}, {"documentId", state_->documentId()},
                               {"revision", QString::number(doc.revision())}, {"dirty", doc.dirty()},
                               {"outcomeUncertain", state_->fenced()},
                               {"selectionAvailable", state_->options.selection != nullptr},
                               {"viewAvailable", false}, {"saveAvailable", false},
                               {"busy", state_->options.busy && state_->options.busy()}};
        }};
}
} // namespace sketchy
