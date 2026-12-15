#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "automation/transaction_coordinator.hpp"
#include "core/wall_commands.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <csignal>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

using namespace sketchy;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

QJsonObject xy(double x, double y) { return {{"x", x}, {"y", y}}; }

QJsonObject batch(const Document &doc, const QJsonArray &commands) {
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())},
            {"commands", commands},
            {"history", QJsonObject{{"label", "Adjust wall graph"}, {"taskId", "wall-transaction"}}}};
}

void checkUndo(TransactionCoordinator &actor, const Document &base, const QByteArray &committed) {
    const auto floor = actor.document().nextWallNodeId();
    auto baseGraph = base.wallGraph();
    baseGraph->nextNodeId = floor;
    actor.edit([](Document &doc) { doc.undo(); });
    const auto &undone = actor.document();
    check(undone.wallGraph() == baseGraph && undone.nextWallNodeId() == floor &&
              undone.bodies().size() == base.bodies().size(),
          "One undo must restore the original graph and retain the allocated node IDs");
    for (const auto &[id, body] : base.bodies()) {
        auto expected = *body;
        const auto &actual = *undone.bodies().at(id);
        expected.surface.nextId = actual.surface.nextId;
        expected.topology.nextId = actual.topology.nextId;
        check(actual == expected, "One undo must restore every projected and placed body");
    }
    actor.edit([](Document &doc) { doc.redo(); });
    auto expected = decodeContainer(committed);
    check(actor.document().wallGraph() == expected.wallGraph() &&
              actor.document().bodies().size() == expected.bodies().size(),
          "One redo must restore the committed graph");
    for (const auto &[id, body] : expected.bodies())
        check(*actor.document().bodies().at(id) == *body,
              "One redo must restore every committed body");
}

void crashDuringCommit(const Document &base, const QJsonArray &commands, const QString &root,
                       OutcomeStore::Phase crashPhase) {
    const auto child = ::fork();
    check(child >= 0, "Fork wall transaction coordinator");
    if (child == 0) {
        bool committing = false;
        try {
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (committing && phase == crashPhase)
                    ::kill(::getpid(), SIGKILL);
            };
            TransactionCoordinator actor(base, root, options);
            const auto prepared = actor.prepare(batch(actor.document(), commands));
            committing = true;
            actor.commit(prepared["requestId"].toString(), prepared["payloadHash"].toString());
        } catch (...) {
            ::_exit(2);
        }
        ::_exit(3);
    }
    int status = 0;
    check(::waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
              WTERMSIG(status) == SIGKILL,
          "Wall transaction coordinator must die at the injected phase");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir files;
        check(files.isValid(), "Create wall transaction test directory");
        Document source;
        const auto fixture = test::createWallOpeningFixture(source);
        const auto lower = createWall(source, WallPointNode{0, 0}, WallPointNode{10, 0}, .2,
                                      WallJustification::Center, 3.5, .25);
        const auto upper = createWall(source, WallPointNode{0, 6}, WallPointNode{10, 6}, .2,
                                      WallJustification::Center, 3.5, .25);
        const auto divider = createWall(source, WallTeeNode{lower, 4}, WallTeeNode{upper, 4}, .2,
                                        WallJustification::Center, 3.5, .25);
        const auto wallId = QString::number(divider);
        const auto windowId = QString::number(fixture.window);
        QJsonObject opening{{"command", "wall.opening.set"}, {"placement", windowId},
                            {"wall", wallId}, {"side", "left"}, {"kind", "window"},
                            {"station", 3}, {"sill", .8}, {"width", 1}, {"height", 1.2}};
        executeBatch(source, batch(source, QJsonArray{opening}));
        const auto base = decodeContainer(encodeContainer(source));
        const auto original = encodeContainer(base);
        const auto dividerStart = base.wallGraph()->walls.at(divider).start;

        opening["station"] = 3.4;
        const QJsonObject create{{"command", "wall.create"}, {"start", xy(20, 10)},
                                 {"end", xy(25, 10)}, {"thickness", .2}};
        for (auto bad : {create, opening}) {
            const bool creating = bad["command"] == "wall.create";
            bad[creating ? "start" : "wall"] = "999999";
            Document doc = base;
            bool missing = false;
            try {
                executeBatch(doc, batch(doc, QJsonArray{bad}));
            } catch (const InspectionError &error) {
                missing = error.code() == "NOT_FOUND";
            }
            check(missing && encodeContainer(doc) == original, "Missing wall or node must be NOT_FOUND");
        }
        const QJsonArray commands{
            QJsonObject{{"command", "wall.slide"}, {"wall", wallId}, {"distance", 1}},
            QJsonObject{{"command", "wall.detach_end"}, {"wall", wallId}, {"end", "start"},
                        {"position", xy(3, .5)}},
            opening,
            QJsonObject{{"command", "wall.opening.set"}, {"placement", QString::number(fixture.door)},
                        {"wall", wallId}, {"side", "right"}, {"kind", "door"},
                        {"station", 1.4}, {"sill", 0}, {"width", 1.2}, {"height", 2.1}},
            create};
        QString requestId, hash;
        QByteArray committedBytes;
        QJsonObject committed;
        {
            TransactionCoordinator actor(base, files.path() + "/normal");
            const auto prepared = actor.prepare(batch(actor.document(), commands));
            requestId = prepared["requestId"].toString();
            hash = prepared["payloadHash"].toString();
            const auto preview = actor.previewEdit(requestId, hash);
            const auto &candidate = preview->snapshot();
            check(actor.status(requestId, hash)["status"] == "pending" &&
                      encodeContainer(actor.document()) == original &&
                      actor.document().history().total == 0,
                  "Prepare must leave the wall graph, projection and undo history private");
            check(candidate.wallGraph()->walls.size() == 4 &&
                      candidate.wallGraph()->height == 3.5 && candidate.wallGraph()->elevation == .25 &&
                      candidate.wallGraph()->openings.at(fixture.window).station == 3.4 &&
                      candidate.wallGraph()->openings.at(fixture.door).width == 1.2 &&
                      candidate.instances().at(fixture.door)->overrides.contains("width") &&
                      candidate.instances().at(fixture.sibling)->overrides.empty() &&
                      std::get<WallPointNode>(candidate.wallGraph()->nodes.at(dividerStart)) ==
                          WallPointNode{3, .5} &&
                      candidate.nextWallNodeId() == base.nextWallNodeId() + 2 &&
                      candidate.worldTransform(fixture.window) != base.worldTransform(fixture.window),
                  "Preview must include the slide, detach, opening update and new wall");
            committed = actor.commit(requestId, hash);
            committedBytes = encodeContainer(actor.document());
            check(committed["status"] == "committed" && committedBytes == encodeContainer(candidate) &&
                      actor.document().revision() == base.revision() + 1 &&
                      actor.document().history().total == 1 && actor.commit(requestId, hash) == committed,
                  "Commit must publish exactly the prepared wall edit once");
            checkUndo(actor, base, committedBytes);
        }
        {
            const auto root = files.path() + "/crash-before-replace";
            crashDuringCommit(base, commands, root, OutcomeStore::Phase::AfterFileSync);
            TransactionCoordinator reopened(base, root);
            check(reopened.status(requestId, hash)["status"] == "aborted" &&
                      encodeContainer(reopened.document()) == original &&
                      reopened.document().history().total == 0,
                  "Restart before replacement must discard the entire prepared graph edit");
        }
        {
            const auto root = files.path() + "/crash-after-sync";
            crashDuringCommit(base, commands, root, OutcomeStore::Phase::AfterDirectorySync);
            TransactionCoordinator::Options options;
            options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
            TransactionCoordinator recovered(base, root, options);
            check(encodeContainer(recovered.document()) == committedBytes &&
                      recovered.document().history().total == 1 &&
                      recovered.document().history().entries.front().metadata.taskId ==
                          "wall-transaction" &&
                      recovered.status(requestId, hash)["result"] == committed["result"],
                  "Restart after durable commit must restore the graph, original receipt and undo");
            const auto recoveredReceipt = recovered.status(requestId, hash);
            check(recovered.commit(requestId, hash) == recoveredReceipt,
                  "A retry after restart must return the same durable receipt");
            checkUndo(recovered, base, committedBytes);
        }
        {
            bool failAppend = false;
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (failAppend && phase == OutcomeStore::Phase::AfterFileSync)
                    throw std::runtime_error("injected wall outcome write failure");
            };
            TransactionCoordinator actor(base, files.path() + "/failed-append", options);
            const auto prepared = actor.prepare(batch(actor.document(), commands));
            failAppend = true;
            bool failed = false;
            try {
                actor.commit(prepared["requestId"].toString(), prepared["payloadHash"].toString());
            } catch (const std::runtime_error &) {
                failed = true;
            }
            failAppend = false;
            check(failed && !actor.uncertain() && actor.status(requestId, hash)["status"] == "pending" &&
                      encodeContainer(actor.document()) == original &&
                      actor.document().history().total == 0,
                  "A failed checkpoint write must leave the entire graph edit unpublished and retryable");
            const auto retried = actor.commit(requestId, hash);
            check(retried["status"] == "committed" && retried["result"] == committed["result"] &&
                      actor.commit(requestId, hash) == retried &&
                      encodeContainer(actor.document()) == committedBytes,
                  "Retry must publish the same prepared wall edit exactly once");
        }
        {
            Document doc = base;
            auto invalid = opening;
            invalid["width"] = 100;
            bool failed = false;
            try {
                executeBatch(doc, batch(doc, QJsonArray{create, invalid}));
            } catch (const std::runtime_error &) {
                failed = true;
            }
            check(failed && encodeContainer(doc) == original && doc.history().total == 0,
                  "A later invalid wall command must roll back earlier commands in the batch");
        }
        {
            Document doc = base;
            const auto scoped = QJsonObject{
                {"command", "component.edit"},
                {"definition", QString::number(doc.instances().at(fixture.window)->definition)},
                {"commands", QJsonArray{create}}};
            bool failed = false;
            try {
                executeBatch(doc, batch(doc, QJsonArray{scoped}));
            } catch (const std::runtime_error &error) {
                failed = QString::fromUtf8(error.what()).contains("document root");
            }
            check(failed && encodeContainer(doc) == original,
                  "A wall command inside component.edit must be rejected before editing the draft");
        }
        std::cout << "Wall graph transaction prepare, commit, crash recovery, retry and undo passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
