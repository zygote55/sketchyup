#include "automation/transactions.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/compact_preparation.hpp"
#include "automation/session.hpp"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
namespace sketchy {
namespace {
[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}
qsizetype bytes(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact).size();
}
QString digest(const QJsonObject &object) {
    return QString::fromLatin1(
        QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                 QCryptographicHash::Sha256)
            .toHex());
}
void rejectReadOnlyCommands(const QJsonArray &commands) {
    for (const auto &value : commands) {
        const auto command = value.toObject();
        const auto name = command["command"].toString();
        if (name == "terrain.inspect_source")
            fail("INVALID_OPERATION", "Call terrain.inspect_source as a read-only query");
        if (name == "document.purge_unused" && command["dryRun"] == true)
            fail("INVALID_OPERATION", "Call document.unused_records for read-only preflight");
        if (name == "component.edit" || name == "component.edit_instance")
            rejectReadOnlyCommands(command["commands"].toArray());
    }
}
} // namespace
TransactionDispatcher::TransactionDispatcher(TransactionCoordinator &actor)
    : TransactionDispatcher(actor, Limits{}) {}
TransactionDispatcher::TransactionDispatcher(TransactionCoordinator &actor, Limits limits,
                                             StagingSession::Now now)
    : actor_(actor), limits_(limits), now_(std::move(now)) {
    if (!limits.drafts || limits.drafts > 4 || !limits.retainedBytes ||
        limits.retainedBytes > 1024 * 1024 * 1024 || limits.maximumTtlSeconds < 1 ||
        limits.maximumTtlSeconds > maximumTrustedStagingTtlSeconds || !now_)
        fail("INVALID_REQUEST", "Invalid transaction draft limits");
}
void TransactionDispatcher::clear() {
    (void)actor_.document();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Cannot clear during transaction dispatch");
    struct Guard {
        bool &active;
        ~Guard() { active = false; }
    } guard{active_};
    active_ = true;
    while (!drafts_.empty())
        retire(drafts_.begin()->first);
}
size_t TransactionDispatcher::charge(const Draft &draft) const {
    size_t total = sizeof(Draft) + 2048;
    // Compact keeps a bounded symbolic transcript, target provenance (including
    // up to 128 ancestors per occurrence), and replay digests alongside this
    // engine draft. Reserve the whole allowance through seal and retire it
    // together with the engine stage. Input is capped at 64 KiB and 100 steps.
    if (draft.compact)
        total += 4 * 1024 * 1024;
    if (draft.stage)
        total += draft.stage->retainedBytes(actor_.document());
    total +=
        size_t(bytes(
            {{"commands", draft.commands}, {"history", draft.history}, {"sealed", draft.sealed}})) *
        2;
    for (const auto &[id, applied] : draft.applied)
        total += 512 + size_t(bytes(applied.reply)) * 2;
    return total;
}
size_t TransactionDispatcher::retainedBytes() const {
    size_t total = actor_.retainedStagingBytes();
    for (const auto &[id, draft] : drafts_)
        total += charge(draft);
    return total;
}
void TransactionDispatcher::retire(const QString &id) {
    const auto i = drafts_.find(id);
    if (i == drafts_.end())
        return;
    // Losing a compact handle (including EOF) is not a cancellation. Keep
    // the durable binding for identity-scoped commit/discard/reconciliation.
    // On restart the coordinator retires lost staging as STAGING_UNAVAILABLE.
    if (!i->second.compact && !i->second.sealed.isEmpty()) {
        const auto requestId = i->second.sealed["requestId"].toString();
        const auto hash = i->second.sealed["payloadHash"].toString();
        // Preserve the authoritative stale/expired reason before cleanup.
        if (actor_.status(requestId, hash)["status"] == "pending")
            actor_.cancel(requestId, hash);
    }
    drafts_.erase(i);
}
void TransactionDispatcher::prune(const QString &skip) {
    const auto &doc = actor_.document();
    const auto now = now_();
    std::vector<QString> retired;
    for (const auto &[id, draft] : drafts_)
        if (id != skip && (now >= draft.expires || doc.revision() != draft.revision ||
                           !doc.isCurrentSnapshot(draft.base)))
            retired.push_back(id);
    for (const auto &id : retired)
        retire(id);
}
TransactionDispatcher::Draft &TransactionDispatcher::get(const QString &id) {
    const auto i = drafts_.find(id);
    if (i == drafts_.end())
        fail("TRANSACTION_UNAVAILABLE", "Transaction draft is unknown or has been released");
    const auto &doc = actor_.document();
    if (doc.revision() != i->second.revision || !doc.isCurrentSnapshot(i->second.base)) {
        retire(id);
        fail("STALE_REVISION", "Document changed after the draft began; start a new transaction");
    }
    if (now_() >= i->second.expires) {
        retire(id);
        fail("TRANSACTION_EXPIRED", "Transaction draft lifetime expired");
    }
    return i->second;
}
int TransactionDispatcher::remainingSeconds(const Draft &draft) const {
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(draft.expires - now_()).count();
    if (seconds < 1)
        fail("TRANSACTION_EXPIRED", "Too little draft lifetime remains to seal a commit request");
    return int(std::min<int64_t>(limits_.maximumTtlSeconds, seconds));
}
QJsonObject TransactionDispatcher::describe(const QString &id, const Draft &draft) const {
    QJsonObject result;
    if (!draft.sealed.isEmpty()) {
        const auto requestId = draft.sealed["requestId"].toString();
        const auto hash = draft.sealed["payloadHash"].toString();
        result = draft.compact ? actor_.previewCompact(requestId, hash)
                               : actor_.preview(requestId, hash);
    } else if (draft.stage)
        result = draft.stage->describe(actor_.document(), draft.stageId);
    result.remove("stageId");
    result["transactionId"] = id;
    result["stageVersion"] = draft.version;
    result["currentVersion"] = draft.version;
    result["baseRevision"] = QString::number(draft.revision);
    result["status"] = draft.sealed.isEmpty() ? "draft" : "sealed";
    result["commandCount"] = draft.commands.size();
    result["expiresInMs"] = double(std::max<int64_t>(
        0, std::chrono::duration_cast<std::chrono::milliseconds>(draft.expires - now_()).count()));
    if (!draft.sealed.isEmpty()) {
        result["requestId"] = draft.sealed["requestId"];
        result["payloadHash"] = draft.sealed["payloadHash"];
    }
    return result;
}
void TransactionDispatcher::releaseCompact(const QString &requestId) {
    if (!requestId.isEmpty())
        std::erase_if(drafts_, [&](const auto &item) {
            return item.second.sealed["requestId"] == requestId;
        });
}
const Document &TransactionDispatcher::compactSnapshot(const QString &id, int expectedVersion) const {
    const auto &doc = actor_.document();
    if (actor_.uncertain())
        fail("OUTCOME_UNKNOWN", "Reconcile the uncertain publication before inspecting a draft");
    if (active_)
        fail("REENTRANT_TRANSACTION", "Transaction dispatch cannot reenter itself");
    const auto found = drafts_.find(id);
    if (found == drafts_.end())
        fail("TRANSACTION_UNAVAILABLE", "Transaction draft is unavailable");
    const auto &draft = found->second;
    if (now_() >= draft.expires)
        fail("TRANSACTION_EXPIRED", "Transaction draft lifetime expired");
    if (doc.revision() != draft.revision || !doc.isCurrentSnapshot(draft.base))
        fail("STALE_REVISION", "Document changed after the draft began");
    if (draft.version != expectedVersion)
        fail("STALE_STAGE_VERSION", "Use the current draft version");
    if (draft.version == 0)
        return doc;
    if (!draft.compact)
        fail("TRANSACTION_UNAVAILABLE", "Transaction draft is unavailable");
    if (!draft.sealed.isEmpty())
        return actor_.compactSnapshot(draft.sealed["requestId"].toString(),
                                      draft.sealed["payloadHash"].toString());
    return draft.stage->snapshot(doc, draft.stageId);
}
const Document &AutomationSession::compactSnapshot(const QString &id, int expectedVersion) const {
    (void)actor_->document();
    if (closed_)
        fail("SESSION_CLOSED", "Session has closed");
    if (active_)
        fail("REENTRANT_TRANSACTION", "Session cannot reenter itself");
    return transactions_->compactSnapshot(id, expectedVersion);
}
QJsonObject AutomationSession::applyCompact(const QJsonObject &request, const CompactStepBatch &steps,
                                            const CompactTargetResolver &resolve) {
    (void)actor_->document();
    if (closed_)
        fail("SESSION_CLOSED", "Session has closed");
    if (active_)
        fail("REENTRANT_TRANSACTION", "Session cannot reenter itself");
    if (saveUnknown_)
        fail("SAVE_OUTCOME_UNKNOWN", "Inspect the save destination before continuing");
    if (request["operation"] != "transaction.apply" || request.contains("commands") ||
        steps.incomingOffset < 0 || steps.incomingOffset >= steps.steps.size() || !resolve)
        fail("INVALID_REQUEST", "A compact append requires validated incoming steps");
    struct Guard {
        bool &active;
        ~Guard() { active = false; }
    } guard{active_};
    active_ = true;
    CompactPreparation compact{steps, resolve, {}};
    return transactions_->dispatch(request, InspectionSurface::External, &compact);
}
QJsonObject TransactionDispatcher::execute(const QJsonObject &request,
                                           InspectionSurface surface,
                                           InstanceEditPolicy instanceEdits) {
    return dispatch(request, surface, nullptr, instanceEdits);
}
QJsonObject TransactionDispatcher::dispatch(const QJsonObject &request,
                                            InspectionSurface surface, CompactPreparation *compact,
                                            InstanceEditPolicy instanceEdits) {
    // Validate owner before touching dispatcher state, even for malformed requests.
    (void)actor_.document();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Transaction dispatch cannot reenter itself");
    struct Guard {
        bool &active;
        ~Guard() { active = false; }
    } guard{active_};
    active_ = true;
    if (bytes(request) > transactionRequestBytes)
        fail("LIMIT_EXCEEDED", "Transaction request exceeds 64 KiB");
    if (request["apiVersion"] != 1)
        fail("UNSUPPORTED_VERSION", "Transactions require API version 1");
    QJsonObject spec;
    for (const auto &entry : transactionCatalog(limits_.maximumTtlSeconds, surface))
        if (entry.toObject()["name"] == request["operation"]) {
            spec = entry.toObject();
            break;
        }
    if (spec.isEmpty())
        fail("UNSUPPORTED_CAPABILITY", "Unknown transaction operation");
    const auto operation = request["operation"].toString();
    // Give read-only commands the same guidance whether or not the edit schema lists them.
    if (surface == InspectionSurface::External && operation == "transaction.apply")
        rejectReadOnlyCommands(request["commands"].toArray());
    auto parameters = spec["parameters"].toObject();
    if (compact) {
        // The typed adapter supplies a cumulative step batch out of band.
        // Keep the same transaction ID, operation ID, scope and version checks.
        QJsonArray required;
        for (const auto &key : parameters["required"].toArray())
            if (key != "commands")
                required.append(key);
        parameters["required"] = required;
    }
    inspection_detail::validateParameters(request, parameters);
    if (request["documentId"].toString().toStdString() != actor_.document().identity())
        fail("WRONG_DOCUMENT", "Transaction request targets another document");
    if (actor_.uncertain() && operation != "transaction.status" &&
        operation != "transaction.reconcile")
        fail("OUTCOME_UNKNOWN", "Reconcile uncertain publication before dependent operations");
    QJsonObject result;
    try {
        if (!actor_.uncertain())
            prune(request["transactionId"].toString());
        result = run(request, surface, compact, instanceEdits);
    } catch (const OutcomeStoreError &error) {
        throw InspectionError(error.code(), error.what());
    } catch (const InspectionError &) {
        throw;
    } catch (const std::runtime_error &error) {
        throw InspectionError("INVALID_OPERATION", error.what());
    } catch (const std::logic_error &error) {
        throw InspectionError("INVALID_OPERATION", error.what());
    }
    result["apiVersion"] = 1;
    result["documentId"] = request["documentId"];
    result["operation"] = operation;
    if (bytes(result) > transactionResponseBytes)
        fail("LIMIT_EXCEEDED", "Transaction response exceeds its bounded envelope");
    return result;
}
QJsonObject TransactionDispatcher::run(const QJsonObject &request, InspectionSurface surface,
                                       CompactPreparation *compact,
                                       InstanceEditPolicy instanceEdits) {
    const auto operation = request["operation"].toString();
    const auto &doc = actor_.document();
    if (operation == "transaction.begin") {
        bool ok = false;
        const auto revision = request["expectedRevision"].toString().toULongLong(&ok);
        if (!ok)
            fail("INVALID_REQUEST", "Expected canonical uint64 revision");
        if (revision != doc.revision())
            fail("STALE_REVISION", "Begin requires the current document revision");
        if (drafts_.size() >= limits_.drafts)
            fail("STAGE_LIMIT", "Too many active transaction drafts");
        QString id;
        do {
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        } while (drafts_.contains(id));
        Draft draft;
        draft.base = doc.saveStamp();
        draft.revision = doc.revision();
        draft.expires = now_() + std::chrono::seconds(request["ttlSeconds"].toInt(60));
        draft.history = request["history"].toObject();
        if (!draft.history.contains("label"))
            draft.history["label"] = "Modeling task";
        if (!draft.history.contains("taskId"))
            draft.history["taskId"] = id;
        if (draft.history.value("assistant") == true &&
            draft.history.value("request").toString().isEmpty())
            fail("INVALID_REQUEST", "Assistant task metadata requires the original request");
        if (retainedBytes() + charge(draft) > limits_.retainedBytes)
            fail("STAGE_LIMIT", "No capacity for another draft");
        auto reply = describe(id, draft);
        drafts_.emplace(id, std::move(draft));
        return reply;
    }
    if (operation == "transaction.commit" || operation == "transaction.cancel" ||
        operation == "transaction.status") {
        const auto id = request["requestId"].toString(), hash = request["payloadHash"].toString();
        auto outcome = operation == "transaction.commit"   ? actor_.commit(id, hash)
                       : operation == "transaction.cancel" ? actor_.cancel(id, hash)
                                                           : actor_.status(id, hash);
        if (outcome["status"] == "committed" || outcome["status"] == "aborted")
            std::erase_if(drafts_,
                          [&](const auto &pair) { return pair.second.sealed["requestId"] == id; });
        return outcome;
    }
    if (operation == "transaction.reconcile")
        return actor_.reconcile();
    const auto id = request["transactionId"].toString();
    auto &draft = get(id);
    if (operation == "transaction.describe")
        return describe(id, draft);
    if (operation == "transaction.abort") {
        QJsonObject result{{"transactionId", id}, {"status", "aborted"}};
        if (!draft.sealed.isEmpty())
            result = actor_.cancel(draft.sealed["requestId"].toString(),
                                   draft.sealed["payloadHash"].toString());
        drafts_.erase(id);
        return result;
    }
    if (operation == "transaction.apply") {
        if (draft.version && draft.instanceEdits != instanceEdits)
            fail("INVALID_REQUEST", "Cannot change the instance edit policy of a draft");
        const auto operationId = request["operationId"].toString();
        const auto hash = digest({{"expectedVersion", request["expectedVersion"]},
                                  {"commands", compact ? QJsonValue(compact->batch.steps)
                                                       : request.value("commands")}});
        if (draft.applied.contains(operationId)) {
            const auto &previous = draft.applied.at(operationId);
            if (previous.hash != hash)
                fail("REQUEST_CONFLICT", "Apply identity is bound to different commands/version");
            auto reply = previous.reply;
            reply["replayed"] = true;
            reply["currentVersion"] = draft.version;
            reply["expiresInMs"] = describe(id, draft).value("expiresInMs");
            return reply;
        }
        if (!draft.sealed.isEmpty())
            fail("SEALED_TRANSACTION", "Start a new draft to change a sealed payload");
        if (request["expectedVersion"].toInt() != draft.version)
            fail("STALE_STAGE_VERSION", "Inspect the latest draft version before appending");
        if (draft.version && draft.compact != bool(compact))
            fail("INVALID_REQUEST", "Cannot change draft bindings");
        auto commands = draft.commands;
        if (compact) {
            if (compact->batch.incomingOffset != commands.size())
                fail("STALE_STAGE_VERSION", "Accepted steps do not match this draft");
            commands = compact->batch.steps;
        } else {
            for (const auto &command : request["commands"].toArray())
                commands.append(command);
        }
        if (commands.size() > 100)
            fail("LIMIT_EXCEEDED", "A transaction accepts at most 100 cumulative commands");
        if (surface == InspectionSurface::External)
            rejectReadOnlyCommands(draft.commands);
        const QJsonObject batch{{"apiVersion", 1},
                                {"documentId", request["documentId"]},
                                {"expectedRevision", QString::number(draft.revision)},
                                {"commands", commands},
                                {"history", draft.history}};
        if (bytes(batch) > transactionRequestBytes)
            fail("LIMIT_EXCEEDED", "Cumulative transaction batch exceeds 64 KiB");
        const auto used = retainedBytes() - charge(draft);
        if (used >= limits_.retainedBytes)
            fail("STAGE_LIMIT", "No capacity for a replacement proposal");
        auto candidate = std::make_unique<StagingSession>(
            StagingSession::Limits{1, limits_.retainedBytes - used, limits_.maximumTtlSeconds},
            now_);
        const auto milliseconds =
            std::chrono::duration_cast<std::chrono::milliseconds>(draft.expires - now_()).count();
        const auto ttl =
            std::clamp<int64_t>((milliseconds + 999) / 1000, 1, limits_.maximumTtlSeconds);
        auto reply = candidate->prepare(doc, batch, int(ttl), surface, compact, instanceEdits);
        if (compact) {
            commands = compact->resolved;
            for (qsizetype i = 0; i < draft.commands.size(); ++i)
                if (commands.at(i) != draft.commands.at(i))
                    fail("INVALID_STEP_REFERENCE", "Retained command resolution changed");
        }
        Draft next;
        next.compact = compact != nullptr;
        next.instanceEdits = instanceEdits;
        next.base = draft.base;
        next.revision = draft.revision;
        next.version = draft.version + 1;
        next.expires = draft.expires;
        next.commands = commands;
        next.history = draft.history;
        next.applied = draft.applied;
        next.stageId = reply["stageId"].toString();
        next.stage = std::move(candidate);
        reply = describe(id, next);
        reply["operationId"] = operationId;
        reply["replayed"] = false;
        next.applied.emplace(operationId, Applied{hash, reply});
        if (used + charge(next) > limits_.retainedBytes)
            fail("STAGE_LIMIT", "Proposal and retry receipts exceed retained capacity");
        if (now_() >= draft.expires)
            fail("TRANSACTION_EXPIRED", "Draft expired during command preparation");
        if (doc.revision() != draft.revision || !doc.isCurrentSnapshot(draft.base))
            fail("STALE_REVISION", "Document changed during preparation");
        draft = std::move(next);
        return reply;
    }
    if (operation == "transaction.preview") {
        if (request["expectedVersion"].toInt() != draft.version)
            fail("STALE_STAGE_VERSION", "Preview must target the current draft version");
        if (!draft.sealed.isEmpty())
            return describe(id, draft);
        if (!draft.stage)
            fail("EMPTY_TRANSACTION", "Apply at least one command before preview");
        // A long modeling draft gets a fresh, bounded review window when sealed.
        // Durable outcomes retain their existing five-minute lease and file format.
        const auto reviewSeconds = std::min(300, remainingSeconds(draft));
        const auto reviewDeadline = now_() + std::chrono::seconds(reviewSeconds);
        auto prepared = draft.compact
                            ? actor_.sealCompact(*draft.stage, draft.stageId, reviewSeconds)
                            : actor_.prepare({{"apiVersion", 1},
                                              {"documentId", request["documentId"]},
                                              {"expectedRevision", QString::number(draft.revision)},
                                              {"commands", draft.commands},
                                              {"history", draft.history}},
                                             reviewSeconds);
        const auto requestId = prepared["requestId"].toString(),
                   hash = prepared["payloadHash"].toString();
        const auto oldCharge = draft.stage->retainedBytes(doc);
        const auto sealedCharge = size_t(bytes(prepared)) * 2;
        if (now_() >= draft.expires) {
            actor_.cancel(requestId, hash);
            fail("TRANSACTION_EXPIRED", "Draft expired while sealing its commit request");
        }
        if (retainedBytes() - oldCharge + sealedCharge > limits_.retainedBytes) {
            actor_.cancel(requestId, hash);
            fail("STAGE_LIMIT", "Sealed proposal exceeds retained capacity");
        }
        draft.sealed = std::move(prepared);
        draft.expires = std::min(draft.expires, reviewDeadline);
        draft.stage.reset();
        draft.stageId.clear();
        return describe(id, draft);
    }
    if (!draft.stage && draft.sealed.isEmpty())
        fail("EMPTY_TRANSACTION", "Apply commands before inspecting the proposed model");
    const auto cursorScope = id + ':' + QString::number(draft.version);
    QJsonObject result;
    if (!draft.sealed.isEmpty()) {
        const auto r = draft.sealed["requestId"].toString(),
                   h = draft.sealed["payloadHash"].toString();
        result = operation == "transaction.inspect"
                     ? actor_.inspect(r, h, request["request"].toObject(), surface, cursorScope)
                     : actor_.diff(r, h, size_t(request["offset"].toInt(0)),
                                   size_t(request["limit"].toInt(50)));
    } else
        result = operation == "transaction.inspect"
                     ? draft.stage->inspect(doc, draft.stageId, request["request"].toObject(),
                                            surface, cursorScope)
                     : draft.stage->changes(doc, draft.stageId, size_t(request["offset"].toInt(0)),
                                            size_t(request["limit"].toInt(50)));
    if (now_() >= draft.expires)
        fail("TRANSACTION_EXPIRED", "Draft expired during inspection");
    result.remove("stageId");
    result["transactionId"] = id;
    result["stageVersion"] = draft.version;
    return result;
}
} // namespace sketchy
