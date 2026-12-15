#include "automation/commands.hpp"
#include "automation/compact_preparation.hpp"
#include "automation/session.hpp"
#include "automation/transaction_coordinator.hpp"
#include "core/components.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <csignal>
#include <future>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
template <class F> void rejects(const char *code, F operation) {
    try {
        operation();
    } catch (const InspectionError &e) {
        check(e.code() == code, e.what());
        return;
    } catch (const OutcomeStoreError &e) {
        check(e.code() == code, e.what());
        return;
    }
    throw std::runtime_error(std::string("Expected ") + code);
}
QJsonObject batch(const Document &doc, QJsonArray commands = {}) {
    if (commands.empty())
        commands = QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                          {"body", "7"},
                                          {"delta", QJsonArray{.5, 0, 0}}},
                              QJsonObject{{"command", "document.units"}, {"units", "m"}}};
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())},
            {"commands", commands},
            {"history", QJsonObject{{"label", "Adjust selected window"},
                                    {"taskId", "original-task"},
                                    {"request", "Move Window A and display meters"},
                                    {"assistant", true}}}};
}
QJsonObject query(const Document &doc, QString name, QJsonObject fields = {}) {
    fields["apiVersion"] = 1;
    fields["documentId"] = QString::fromStdString(doc.identity());
    fields["expectedRevision"] = QString::number(doc.revision());
    fields["query"] = name;
    return fields;
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir files;
        check(files.isValid(), "Transaction test directory");
        auto room = loadDocument(QStringLiteral(SOURCE_DIR "/examples/m4-room-study.sketchyup"));
        const auto original = encodeContainer(room);
        const auto baseRevision = room.revision();
        QString id, hash;
        QJsonObject committed;
        QByteArray committedBytes;
        const auto root = files.path() + "/basic";
        {
            TransactionCoordinator actor(room, root);
            const auto prepared = actor.prepare(batch(actor.document()));
            id = prepared["requestId"].toString();
            hash = prepared["payloadHash"].toString();
            check(actor.status(id, hash)["status"] == "pending" &&
                      encodeContainer(actor.document()) == original,
                  "Durable prepare must leave live model unchanged");
            const auto preview = actor.preview(id, hash);
            auto measurement =
                query(room, "measure.entity",
                      {{"target", inspectionReference(room, 7)}, {"space", "local"}});
            measurement["expectedRevision"] = preview["proposedRevision"];
            check(actor.inspect(id, hash, measurement)["status"] == "staged" &&
                      actor.diff(id, hash)["changes"].toArray().size() == 2,
                  "Prepared model must support bounded measurement and diff");
            committed = actor.commit(id, hash);
            committedBytes = encodeContainer(actor.document());
            check(committed["status"] == "committed" &&
                      actor.document().revision() == baseRevision + 1 &&
                      actor.document().history().total == 1 &&
                      actor.document().history().entries[0].metadata.taskId == "original-task" &&
                      actor.document().displayUnits() == DisplayUnit::Meters && !actor.uncertain(),
                  "Confirmed commit must publish once with original undo metadata");
            check(actor.commit(id, hash) == committed && actor.cancel(id, hash) == committed &&
                      actor.document().revision() == baseRevision + 1 &&
                      actor.document().history().total == 1,
                  "Lost response retry and late cancel cannot duplicate or undo the commit");
            rejects("REQUEST_CONFLICT", [&] { actor.commit(id, QString(64, 'a')); });
            const auto undo = committed["result"].toObject()["undo"].toObject();
            check(undo["taskId"] == "original-task" &&
                      undo["commitRevision"] == QString::number(baseRevision + 1) &&
                      !committed["result"].toObject()["mappings"].toObject().isEmpty(),
                  "Receipt must retain original undo identity and change mappings");
            actor.edit([](Document &doc) { doc.undo(); });
            check(!actor.document().dirty() &&
                      actor.document().displayUnits() == DisplayUnit::Millimeters &&
                      actor.status(id, hash) == committed,
                  "User undo is a new revision, not erasure of the original outcome");
            actor.edit([](Document &doc) { doc.redo(); });
            rejects("REENTRANT_TRANSACTION",
                    [&] { actor.edit([&](Document &) { actor.cancel(id, hash); }); });
            const auto revision = actor.document().revision();
            auto thread = std::async(std::launch::async, [&] {
                rejects("WRONG_THREAD", [&] { actor.edit([](Document &d) { d.undo(); }); });
            });
            thread.get();
            check(actor.document().revision() == revision,
                  "Wrong-thread/reentrant calls cannot mutate the model");
        }
        rejects("RECONCILIATION_REQUIRED", [&] { TransactionCoordinator old(room, root); });
        {
            TransactionCoordinator::Options options;
            options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
            TransactionCoordinator recovered(room, root, options);
            check(encodeContainer(recovered.document()) == committedBytes &&
                      recovered.document().dirty() && recovered.document().history().total == 1 &&
                      recovered.document().history().entries[0].metadata.taskId ==
                          "original-task" &&
                      recovered.statusCompact(id, hash) == committed &&
                      recovered.reconcileCompact(id, hash) == committed &&
                      recovered.commit(id, hash) == committed,
                  "Explicit recovery must restore candidate, outcome and original undo entry "
                  "without replay");
            recovered.edit([](Document &doc) { doc.undo(); });
            check(recovered.document().dirty() &&
                      recovered.document().displayUnits() == DisplayUnit::Millimeters,
                  "Recovered undo baseline must not pretend to be an explicit save");
        }
        {
            const auto presentation = loadDocument(
                QStringLiteral(SOURCE_DIR "/tests/fixtures/presentation-v30.sketchyup"));
            const auto presentationRoot = files.filePath("presentation");
            const QJsonArray commands{
                QJsonObject{{"command", "camera_path.update"}, {"path", "1"}, {"name", "New Tour"}},
                QJsonObject{{"command", "render_preset.update"},
                            {"preset", "1"},
                            {"name", "New Final"}}};
            QJsonObject prepared, receipt;
            QByteArray checkpoint;
            {
                TransactionCoordinator actor(presentation, presentationRoot);
                prepared = actor.prepare(batch(actor.document(), commands));
                receipt = actor.commit(prepared["requestId"].toString(),
                                       prepared["payloadHash"].toString());
                check(receipt["status"] == "committed", "Presentation updates must commit");
                checkpoint = encodeContainer(actor.document());
            }
            TransactionCoordinator::Options options;
            options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
            TransactionCoordinator recovered(presentation, presentationRoot, options);
            check(encodeContainer(recovered.document()) == checkpoint &&
                      recovered.document().history().total == 1 &&
                      recovered.commit(prepared["requestId"].toString(),
                                       prepared["payloadHash"].toString()) == receipt,
                  "Restart restores the presentation checkpoint, undo entry and commit receipt");
            recovered.edit([](Document &doc) { doc.undo(); });
            for (const auto &[id, path] : presentation.cameraPaths())
                check(*recovered.document().cameraPaths().at(id) == *path,
                      "Recovered undo restores original camera paths");
            for (const auto &[id, preset] : presentation.renderPresets())
                check(*recovered.document().renderPresets().at(id) == *preset,
                      "Recovered undo restores original render presets");
        }
        {
            TransactionCoordinator actor(room, files.path() + "/stale");
            auto p = actor.prepare(batch(actor.document()));
            const auto r = p["requestId"].toString(), h = p["payloadHash"].toString();
            actor.edit([](Document &doc) { doc.move(8, {0, .25, 0}); });
            const auto changed = encodeContainer(actor.document());
            const auto stale = actor.commit(r, h);
            check(stale["status"] == "aborted" &&
                      stale["result"].toObject()["reason"] == "STALE_REVISION" &&
                      encodeContainer(actor.document()) == changed,
                  "Intervening manual edit must reject the stale commit without overwriting it");
            p = actor.prepare(batch(actor.document()));
            actor.edit([](Document &doc) {
                doc.move(8, {0, .25, 0});
                doc.undo();
            });
            check(actor.commit(p["requestId"].toString(), p["payloadHash"].toString())["status"] ==
                      "aborted",
                  "Edit followed by undo still invalidates a prepared request");
            p = actor.prepare(batch(actor.document()));
            const auto cancelled =
                actor.cancel(p["requestId"].toString(), p["payloadHash"].toString());
            check(cancelled["status"] == "aborted" &&
                      actor.commit(p["requestId"].toString(), p["payloadHash"].toString()) ==
                          cancelled,
                  "Cancelled task cannot later publish");
            check(actor.commit("999999", QString(64, 'b'))["status"] == "unknown",
                  "Unknown identity must never create work");
        }
        {
            StagingSession::Clock::time_point monotonic{};
            auto wall = QDateTime::currentDateTimeUtc();
            TransactionCoordinator::Options options;
            options.monotonic = [&] { return monotonic; };
            options.wallClock = [&] { return wall; };
            TransactionCoordinator actor(room, files.path() + "/expiry", options);
            const auto p = actor.prepare(batch(actor.document()), 1);
            monotonic += std::chrono::seconds(1);
            check(actor.commit(p["requestId"].toString(), p["payloadHash"].toString())["status"] ==
                          "aborted" &&
                      encodeContainer(actor.document()) == original,
                  "Monotonic expiry cannot be extended by a stationary wall clock");
        }
        {
            auto shared = room;
            const auto definition = shared.instances().at(8)->definition;
            placeComponent(shared, definition, Transform::translation({0, 2, 0}));
            shared.markSaved();
            Id member = 0;
            for (const auto &[id, body] : shared.definitions().at(definition)->members)
                if (!body->surface.vertices.empty()) {
                    member = id;
                    break;
                }
            check(member != 0, "Shared component fixture needs geometry");
            const auto commands = QJsonArray{QJsonObject{
                {"command", "component.edit"},
                {"definition", QString::number(definition)},
                {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                    {"body", QString::number(member)},
                                                    {"delta", QJsonArray{0, 0, .05}}}}}}};
            const auto sharedRoot = files.path() + "/shared";
            QByteArray edited;
            {
                TransactionCoordinator actor(shared, sharedRoot);
                const auto p = actor.prepare(batch(actor.document(), commands));
                check(actor.commit(p["requestId"].toString(),
                                   p["payloadHash"].toString())["status"] == "committed",
                      "Shared definition proposal must commit");
                edited = encodeContainer(actor.document());
            }
            TransactionCoordinator::Options options;
            options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
            TransactionCoordinator recovered(shared, sharedRoot, options);
            check(encodeContainer(recovered.document()) == edited &&
                      recovered.document().history().total == 1,
                  "Recovery must restore changed shared definitions/bindings and preserve owned "
                  "assets exactly");
            recovered.edit([](Document &doc) { doc.undo(); });
            check(*recovered.document().definitions().at(definition)->members.at(member) ==
                      *shared.definitions().at(definition)->members.at(member),
                  "Recovered shared definition must undo to its original geometry");
        }
        {
            Document empty;
            TransactionCoordinator actor(empty, files.path() + "/mapping-budget");
            QJsonArray face;
            for (const auto point : std::vector<Vec3>{{5, 0, 0},
                                                      {5, 2, 0},
                                                      {4, 4, 0},
                                                      {2, 5, 0},
                                                      {0, 5, 0},
                                                      {-2, 5, 0},
                                                      {-4, 4, 0},
                                                      {-5, 2, 0},
                                                      {-5, 0, 0},
                                                      {-5, -2, 0},
                                                      {-4, -4, 0},
                                                      {-2, -5, 0},
                                                      {0, -5, 0},
                                                      {2, -5, 0},
                                                      {4, -4, 0},
                                                      {5, -2, 0}})
                face.append(QJsonArray{point.x, point.y, point.z});
            QJsonArray commands;
            for (int i = 0; i < 100; ++i)
                commands.append(
                    QJsonObject{{"command", "geometry.face"}, {"loops", QJsonArray{face}}});
            const auto p = actor.prepare(batch(actor.document(), commands));
            const auto r = p["requestId"].toString(), h = p["payloadHash"].toString();
            rejects("LIMIT_EXCEEDED", [&] { actor.commit(r, h); });
            check(actor.document().bodies().empty() && !actor.document().canUndo() &&
                      actor.cancel(r, h)["status"] == "aborted",
                  "Oversized mapping receipt must fail before publication and remain cancellable");
        }
        QString orphanId, orphanHash;
        const auto orphanRoot = files.path() + "/orphan";
        {
            TransactionCoordinator actor(room, orphanRoot);
            const auto p = actor.prepare(batch(actor.document()));
            orphanId = p["requestId"].toString();
            orphanHash = p["payloadHash"].toString();
        }
        {
            TransactionCoordinator reopened(room, orphanRoot);
            check(reopened.status(orphanId, orphanHash)["status"] == "aborted" &&
                      encodeContainer(reopened.document()) == original,
                  "Restart without private staging must durably abort its uncommitted identity");
        }
        for (const auto phase :
             {OutcomeStore::Phase::AfterFileSync, OutcomeStore::Phase::AfterRename,
              OutcomeStore::Phase::AfterDirectorySync}) {
            bool armed = false;
            TransactionCoordinator::Options options;
            options.fault = [&](auto value) {
                if (armed && value == phase)
                    throw std::runtime_error("injected disk failure");
            };
            TransactionCoordinator actor(
                room, files.path() + "/fault-" + QString::number(int(phase)), options);
            const auto p = actor.prepare(batch(actor.document()));
            const auto r = p["requestId"].toString(), h = p["payloadHash"].toString();
            const auto other = actor.prepare(batch(actor.document()));
            const auto otherId = other["requestId"].toString();
            armed = true;
            bool failed = false;
            try {
                actor.commitCompact(r, h);
            } catch (const std::runtime_error &) {
                failed = true;
            }
            armed = false;
            check(failed && encodeContainer(actor.document()) == original,
                  "Unconfirmed commit cannot publish a live edit");
            if (phase == OutcomeStore::Phase::AfterFileSync) {
                check(!actor.uncertain() && actor.status(r, h)["status"] == "pending",
                      "Pre-rename failure preserves retryable pending state");
                check(actor.reconcileCompact(otherId, h)["status"] == "pending" &&
                          actor.statusCompact(r, h)["status"] == "pending",
                      "Unrelated reconciliation leaves both proposals pending before replacement");
                check(actor.commit(r, h)["status"] == "committed",
                      "Safe retry after confirmed nonreplacement commits once");
            } else {
                check(actor.uncertain() && actor.status(r, h)["status"] == "unknown",
                      "Possible replacement must report unknown");
                rejects("OUTCOME_UNKNOWN",
                        [&] { actor.edit([](Document &doc) { doc.move(8, {1, 0, 0}); }); });
                rejects("OUTCOME_UNKNOWN", [&] { actor.cancel(r, h); });
                const auto alternateHash = QString(64, h[0] == '0' ? '1' : '0');
                rejects("REQUEST_CONFLICT", [&] { actor.reconcileCompact(r, alternateHash); });
                check(actor.statusCompact(r, h)["status"] == "unknown" &&
                          actor.reconcileCompact(otherId, h)["status"] == "unknown" &&
                          actor.uncertain() && encodeContainer(actor.document()) == original,
                      "Unrelated pair cannot verify or publish an uncertain commit");
                const auto resolved = phase == OutcomeStore::Phase::AfterDirectorySync
                                          ? actor.reconcile()
                                          : actor.reconcileCompact(r, h);
                check(resolved["status"] == "committed" &&
                          actor.document().revision() == baseRevision + 1 &&
                          actor.document().history().total == 1 && !actor.uncertain(),
                      "Reconciliation must publish the verified candidate exactly once");
                check(actor.reconcileCompact(r, h) == resolved &&
                          actor.commit(r, h) == resolved &&
                          actor.statusCompact(otherId, h)["status"] == "pending" &&
                          actor.document().history().total == 1,
                      "Reconciled retry returns original receipt");
            }
        }
        {
            bool armed = false;
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (armed && phase == OutcomeStore::Phase::AfterRename)
                    throw std::runtime_error("lost begin response");
            };
            TransactionCoordinator actor(room, files.path() + "/uncertain-begin", options);
            armed = true;
            rejects("OUTCOME_UNKNOWN", [&] { actor.prepare(batch(actor.document())); });
            armed = false;
            check(actor.uncertain() && encodeContainer(actor.document()) == original,
                  "Uncertain identity issuance cannot mutate the model");
            const auto unissuedHash = QString(64, '0');
            check(actor.reconcileCompact("1", unissuedHash)["status"] == "unknown" &&
                      actor.uncertain(),
                  "Scoped reconciliation cannot resolve uncertain identity issuance");
            actor.reconcile();
            const auto p = actor.prepare(batch(actor.document()));
            check(p["requestId"] == "2" && !actor.uncertain(),
                  "Reconciliation must retire orphaned staging without recycling accepted "
                  "identities");
        }
        {
            const auto conflictRoot = files.path() + "/rename-failure";
            const auto path =
                QDir(conflictRoot)
                    .filePath(QString::fromStdString(room.identity()) + "-1/OUTCOMES");
            bool armed = false, loseAbortReply = false;
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (armed && phase == OutcomeStore::Phase::AfterFileSync) {
                    check(QFile::rename(path, path + ".old") && QDir().mkdir(path),
                          "Inject rename target conflict");
                    QFile blocker(path + "/blocker");
                    check(blocker.open(QIODevice::WriteOnly),
                          "Make conflicting directory nonempty");
                    blocker.write("conflict");
                }
                if (loseAbortReply && phase == OutcomeStore::Phase::AfterRename)
                    throw std::runtime_error("lost abort response");
            };
            TransactionCoordinator actor(room, conflictRoot, options);
            const auto p = actor.prepare(batch(actor.document()));
            const auto r = p["requestId"].toString(), h = p["payloadHash"].toString();
            const auto otherId = actor.prepare(batch(actor.document()))["requestId"].toString();
            armed = true;
            rejects("OUTCOME_UNKNOWN", [&] { actor.commit(r, h); });
            armed = false;
            check(QDir(path).removeRecursively() && QFile::rename(path + ".old", path),
                  "Restore original pending checkpoint for reconciliation");
            loseAbortReply = true;
            rejects("OUTCOME_UNKNOWN", [&] { actor.reconcileCompact(r, h); });
            loseAbortReply = false;
            check(actor.reconcileCompact(otherId, h)["status"] == "unknown" &&
                      actor.uncertain() && encodeContainer(actor.document()) == original,
                  "An uncertain reconciliation abort keeps the original candidate fenced");
            const auto outcome = actor.reconcileCompact(r, h);
            check(outcome["status"] == "aborted" &&
                      outcome["result"].toObject()["reason"] == "VERIFIED_NO_COMMIT" &&
                      encodeContainer(actor.document()) == original && !actor.uncertain() &&
                      actor.statusCompact(otherId, h)["status"] == "pending",
                  "Verified failed replacement must abort without publishing a candidate");
        }
        {
            using Phase = OutcomeStore::Phase;
            const auto abortRoot = files.path() + "/uncertain-discard";
            const auto path = QDir(abortRoot)
                                  .filePath(QString::fromStdString(room.identity()) + "-1/OUTCOMES");
            bool loseReply = false;
            TransactionCoordinator::Options options;
            options.fault = [&](Phase phase) {
                if (loseReply && phase == Phase::AfterRename)
                    throw std::runtime_error("lost discard response");
            };
            TransactionCoordinator actor(room, abortRoot, options);
            const auto p = actor.prepare(batch(actor.document()));
            const auto r = p["requestId"].toString(), h = p["payloadHash"].toString();
            check(QFile::copy(path, path + ".divergent"), "Preserve a divergent checkpoint");
            const auto otherId = actor.prepare(batch(actor.document()))["requestId"].toString();
            check(QFile::copy(path, path + ".old"), "Preserve checkpoint before discard");
            loseReply = true;
            rejects("OUTCOME_UNKNOWN", [&] { actor.cancelCompact(r, h); });
            check(QFile::remove(path) && QFile::rename(path + ".divergent", path),
                  "Replace the checkpoint with a valid divergent version");
            rejects("OUTCOME_UNKNOWN", [&] { actor.reconcileCompact(r, h); });
            check(actor.uncertain(), "Divergent evidence keeps the binding blocked");
            check(QFile::remove(path) && QFile::rename(path + ".old", path),
                  "Restore the checkpoint from before the discard");
            check(actor.reconcileCompact(otherId, h)["status"] == "unknown" && actor.uncertain(),
                  "Unrelated reconciliation cannot retry the discard");
            // The scoped retry itself may lose its reply. Resolve the verified abort on retry.
            rejects("OUTCOME_UNKNOWN", [&] { actor.reconcileCompact(r, h); });
            loseReply = false;
            const auto outcome = actor.reconcileCompact(r, h);
            check(outcome["status"] == "aborted" &&
                      outcome["result"].toObject()["reason"] == "CANCELLED" &&
                      actor.statusCompact(otherId, h)["status"] == "pending" &&
                      encodeContainer(actor.document()) == original && !actor.uncertain(),
                  "Scoped discard preserves its reason and never publishes a candidate");
        }
        {
            auto now = StagingSession::Clock::now();
            TransactionCoordinator::Options options;
            options.monotonic = [&] { return now; };
            TransactionCoordinator actor(room, files.path() + "/scoped-expiry", options);
            const auto first = actor.prepare(batch(actor.document()), 1);
            const auto second = actor.prepare(batch(actor.document()), 1);
            const auto r = first["requestId"].toString(), h = first["payloadHash"].toString();
            const auto otherId = second["requestId"].toString();
            now += std::chrono::seconds(1);
            const auto retained = actor.retainedStagingBytes();
            check(actor.statusCompact(r, h)["status"] == "pending" &&
                      actor.retainedStagingBytes() == retained,
                  "Scoped status observes expired pending work without retiring staging");
            const auto outcome = actor.reconcileCompact(r, h);
            check(outcome["status"] == "aborted" &&
                      outcome["result"].toObject()["reason"] == "EXPIRED" &&
                      actor.statusCompact(otherId, h)["status"] == "pending" &&
                      actor.retainedStagingBytes() > 0 &&
                      actor.retainedStagingBytes() < retained,
                  "Scoped reconciliation retires only the requested expired staging");
        }
        {
            using Phase = OutcomeStore::Phase;
            const auto nativeRoot = files.path() + "/native-begin";
            const auto path = QDir(nativeRoot)
                                  .filePath(QString::fromStdString(room.identity()) + "-1/OUTCOMES");
            QString requestId, payloadHash;
            const auto hash = QString(64, 'a');
            bool blockRename = false, loseReply = false;
            TransactionCoordinator::Options options;
            options.fault = [&](Phase phase) {
                if (blockRename && phase == Phase::AfterFileSync) {
                    check(requestId == "1" && payloadHash == hash,
                          "Native seal reports the allocated pair before writing");
                    check(QFile::rename(path, path + ".old") && QDir().mkdir(path),
                          "Block checkpoint replacement for the uncertain seal");
                }
                if (loseReply && phase == Phase::AfterRename)
                    throw std::runtime_error("lost native checkpoint response");
            };
            TransactionCoordinator actor(room, nativeRoot, options);
            StagingSession source;
            const auto staged = source.prepare(actor.document(), batch(actor.document()));
            const auto stageId = staged["stageId"].toString();
            const auto seal = [&] {
                return actor.sealNative(source, stageId, 60, hash,
                                        [&](const QString &id, const QString &hash) {
                                            requestId = id;
                                            payloadHash = hash;
                                        });
            };
            blockRename = true;
            rejects("OUTCOME_UNKNOWN", seal);
            blockRename = false;
            check(QDir().rmdir(path) && QFile::rename(path + ".old", path),
                  "Restore the verified pre-seal checkpoint");
            const auto otherHash = QString(64, 'b');
            check(actor.reconcileNative(requestId, otherHash, "SEAL_FAILED", true)["status"] ==
                          "unknown" &&
                      actor.uncertain(),
                  "A mismatched prospective pair cannot reconcile a native seal");
            rejects("OUTCOME_UNKNOWN",
                    [&] { actor.reconcileNative(requestId, payloadHash, "SEAL_FAILED", false); });
            check(actor.uncertain() &&
                      actor.reconcileNative(requestId, payloadHash, "SEAL_FAILED", true)["status"] ==
                          "absent" &&
                      !actor.uncertain() && actor.retainedStagingBytes() == 0,
                  "Only uncertain seal recovery can verify prospective identity absence");

            loseReply = true;
            rejects("OUTCOME_UNKNOWN", seal);
            check(actor.uncertain() && actor.retainedStagingBytes() > 0,
                  "An uncertain native begin retains the exact staging binding");
            rejects("OUTCOME_UNKNOWN",
                    [&] { actor.reconcileNative(requestId, payloadHash, "SEAL_FAILED", true); });
            loseReply = false;
            const auto retired = actor.reconcileNative(requestId, payloadHash, "SEAL_FAILED", true);
            check(retired["status"] == "aborted" &&
                      retired["result"].toObject()["reason"] == "SEAL_FAILED" &&
                      !actor.uncertain() && actor.retainedStagingBytes() == 0 &&
                      encodeContainer(actor.document()) == original,
                  "An accepted uncertain seal is retired with its original reason");
            const auto next = seal();
            check(next["requestId"] == requestId && next["payloadHash"] == payloadHash &&
                      requestId == "2" &&
                      actor.cancelNative(requestId, payloadHash, "DISCARDED")["result"]
                              .toObject()["reason"] == "DISCARDED",
                  "Native seal and cancellation preserve the allocated pair and caller reason");
        }
        for (const bool wallExpiry : {false, true}) {
            using Phase = OutcomeStore::Phase;
            bool armed = false, expiryNoted = false;
            auto wall = QDateTime::currentDateTimeUtc();
            TransactionCoordinator::Options options;
            options.wallClock = [&] { return wall; };
            options.fault = [&](Phase phase) {
                if (armed && phase == Phase::BeforeWrite)
                    check(expiryNoted, "Native expiry intent precedes abort checkpoint work");
                if (armed && phase == Phase::AfterRename)
                    throw std::runtime_error("lost native expiry abort response");
            };
            TransactionCoordinator actor(
                room, files.path() + (wallExpiry ? "/native-wall-expiry" : "/native-lease-expiry"),
                options);
            StagingSession source;
            const auto staged = source.prepare(actor.document(), batch(actor.document()));
            const auto prepared = actor.sealNative(
                source, staged["stageId"].toString(), 60, QString(64, 'a'),
                [](const QString &, const QString &) {});
            const auto id = prepared["requestId"].toString(),
                       hash = prepared["payloadHash"].toString();
            const auto other = actor.prepare(batch(actor.document()));
            if (wallExpiry)
                wall = wall.addSecs(60);
            armed = true;
            rejects("OUTCOME_UNKNOWN", [&] {
                actor.commitNative(id, hash, [wallExpiry] { return wallExpiry; },
                                   [&] { expiryNoted = true; });
            });
            armed = false;
            check(expiryNoted && actor.uncertain() && encodeContainer(actor.document()) == original,
                  "Uncertain native expiry retains the fence and never publishes");
            const auto retired = actor.reconcileNative(id, hash, "EXPIRED", false);
            check(retired["status"] == "aborted" &&
                      retired["result"].toObject()["reason"] ==
                          (wallExpiry ? "expired_before_commit" : "EXPIRED") &&
                      actor.statusCompact(other["requestId"].toString(),
                                          other["payloadHash"].toString())["status"] == "pending" &&
                      !actor.uncertain() && actor.document().history().total == 0,
                  "Native expiry reconciliation verifies only its own abort");
        }
        {
            AutomationSession session({.input = {},
                                       .output = files.filePath("compact.sketchyup"),
                                       .outcomes = files.filePath("compact-seal"),
                                       .create = true});
            const auto &doc = session.document();
            const auto documentId = QString::fromStdString(doc.identity());
            const auto revision = QString::number(doc.revision());
            const QJsonObject history{{"label", "Create and measure panel"},
                                      {"taskId", "compact-task"},
                                      {"request", "Make a one-square-meter panel"},
                                      {"assistant", true}};
            const auto request = [&](const QString &operation, QJsonObject fields) {
                fields["apiVersion"] = 1;
                fields["documentId"] = documentId;
                fields["operation"] = "transaction." + operation;
                return fields;
            };
            const auto opened = session.execute(
                request("begin", {{"expectedRevision", revision}, {"history", history}}));
            const auto draftId = opened["transactionId"].toString();
            const auto face = compactCommandDescription("geometry.face")["example"].toObject();
            const auto measurement =
                compactCommandDescription("assert.measurement")["example"].toObject();
            const auto steps = compileCompactSteps(
                {}, {QJsonObject{{"stepId", "panel"}, {"input", face}},
                     QJsonObject{{"stepId", "area"}, {"input", measurement}}},
                CompactStepClass::Create);
            const CompactTargetResolver resolve =
                [](const QString &, CompactTargetKind, const Document &, qsizetype) -> Id {
                throw std::runtime_error("Step output should resolve within the candidate");
            };
            {
                StagingSession scoped;
                CompactPreparation preparation{
                    steps, resolve, {}, [](const Document &candidate, Id id, qsizetype index) {
                        if (index == 1) {
                            check(id && candidate.bodies().contains(id),
                                  "Scope checks receive the resolved target in the private candidate");
                            throw InspectionError("PERMISSION_DENIED", "Target is outside scope");
                        }
                    }};
                auto input = batch(doc, steps.steps);
                input["history"] = history;
                bool rejected = false;
                try {
                    scoped.prepare(doc, input, 60, InspectionSurface::External, &preparation);
                } catch (const CompactStepError &error) {
                    rejected = error.code() == "INVALID_STEP_REFERENCE";
                }
                check(rejected && scoped.retainedCount() == 0 && doc.bodies().empty(),
                      "Denied dependent scope leaves staging and the live document unchanged");
            }
            const auto validationsBeforeApply = Document::incrementalValidationCount();
            const auto staged = session.applyCompact(
                request("apply", {{"transactionId", draftId}, {"expectedVersion", 0},
                                  {"operationId", "panel"}}),
                steps, resolve);
            const auto validationsAfterApply = Document::incrementalValidationCount();
            check(validationsAfterApply > validationsBeforeApply,
                  "The fixture detects execution of the face edit");
            const auto outputs = staged["createdIds"].toObject();
            const auto created = outputs["created"].toArray();
            check(created.size() == 1 && outputs["assertions"].toArray().size() == 1,
                  "Original compact preparation produced the body and final assertion");
            auto resolved = measurement;
            resolved["body"] = created.at(0);
            const QJsonArray commands{steps.steps.at(0).toObject().value("input"), resolved};
            auto expectedBatch = batch(doc, commands);
            expectedBatch["history"] = history;
            const auto expectedHash = QString::fromLatin1(
                QCryptographicHash::hash(QJsonDocument(expectedBatch).toJson(QJsonDocument::Compact),
                                         QCryptographicHash::Sha256)
                    .toHex());

            const auto preview =
                request("preview", {{"transactionId", draftId}, {"expectedVersion", 1}});
            const auto sealed = session.execute(preview);
            const auto r = sealed["requestId"].toString(), h = sealed["payloadHash"].toString();
            const auto repeated = session.execute(preview);
            check(r == "1" && h == expectedHash && repeated["requestId"] == r &&
                      repeated["payloadHash"] == h && sealed["createdIds"] == outputs &&
                      doc.bodies().empty() && session.statusCompact(r, h)["status"] == "pending" &&
                      Document::incrementalValidationCount() == validationsAfterApply,
                  "Compact seal durably binds resolved v1 inputs and outputs without replay");
            const auto receipt = session.commitCompact(r, h);
            const auto result = receipt["result"].toObject();
            check(receipt["status"] == "committed" && result["created"] == created &&
                      result["assertions"] == outputs["assertions"] &&
                      result["undo"].toObject()["taskId"] == "compact-task" &&
                      doc.history().total == 1 && session.commitCompact(r, h) == receipt,
                  "Compact commit publishes the staged result and retains its terminal receipt");
        }
        {
            const auto killedRoot = files.path() + "/killed-coordinator";
            const auto child = ::fork();
            check(child >= 0, "Fork transaction actor");
            if (child == 0) {
                bool armed = false;
                try {
                    TransactionCoordinator::Options options;
                    options.fault = [&](auto phase) {
                        if (armed && phase == OutcomeStore::Phase::AfterDirectorySync)
                            ::kill(::getpid(), SIGKILL);
                    };
                    TransactionCoordinator actor(room, killedRoot, options);
                    const auto p = actor.prepare(batch(actor.document()));
                    armed = true;
                    actor.commit(p["requestId"].toString(), p["payloadHash"].toString());
                } catch (...) {
                    ::_exit(2);
                }
                ::_exit(3);
            }
            int status = 0;
            check(::waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
                      WTERMSIG(status) == SIGKILL,
                  "Actor must die after durable commit before live publication");
            TransactionCoordinator::Options options;
            options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
            TransactionCoordinator recovered(room, killedRoot, options);
            check(encodeContainer(recovered.document()) == committedBytes &&
                      recovered.document().history().total == 1 &&
                      recovered.document().history().entries[0].metadata.taskId == "original-task",
                  "Restart after prepublication kill restores exactly one original task and its "
                  "undo");
        }
        std::cout << "Durable publication, original undo, stale guards, retry, expiry and "
                     "reconciliation passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
