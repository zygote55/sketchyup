#include "automation/transaction_coordinator.hpp"
#include "core/component_records.hpp"
#include <QJsonDocument>
#include <set>
#include <type_traits>
namespace sketchy {
namespace {
[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}
bool equal(const ComponentDefinition &a, const ComponentDefinition &b) {
    if (a.id != b.id || a.root != b.root || a.nextMemberId != b.nextMemberId || a.name != b.name ||
        a.references != b.references || a.glue != b.glue || a.members.size() != b.members.size())
        return false;
    for (const auto &[id, body] : a.members)
        if (!b.members.contains(id) || *body != *b.members.at(id))
            return false;
    return true;
}
bool equal(const AssetRecord &a, const AssetRecord &b) {
    return a.id == b.id && a.name == b.name && a.mediaType == b.mediaType &&
           bool(a.payload) == bool(b.payload) &&
           (!a.payload || a.payload->bytes() == b.payload->bytes());
}
template <class T> bool equal(const T &a, const T &b) { return a == b; }
Document recovered(const OutcomeStore &store) {
    const auto outcome = store.latestOutcome();
    if (outcome.isEmpty())
        fail("RECOVERY_UNAVAILABLE", "No committed transaction checkpoint exists");
    const auto result = outcome["result"].toObject();
    if (result["transactionApiVersion"] != 1 || !result["undo"].isObject())
        fail("RECOVERY_UNAVAILABLE", "Checkpoint has no supported transaction undo metadata");
    auto before = decodeContainer(store.latestBefore());
    const auto after = decodeContainer(store.latestAfter());
    const auto undo = result["undo"].toObject();
    if (undo.size() != 5 || !undo["label"].isString() || !undo["taskId"].isString() ||
        !undo["request"].isString() || !undo["assistant"].isBool() ||
        undo["commitRevision"] != QString::number(after.revision()) ||
        result["revision"] != QString::number(after.revision()))
        fail("CORRUPT_OUTCOMES", "Stored undo metadata does not match the committed revision");
    Edit edit{undo["label"].toString().toStdString(), {}};
    edit.metadata = {undo["taskId"].toString().toStdString(),
                     undo["request"].toString().toStdString(), undo["assistant"].toBool()};
    appendSceneMetadataChanges(edit, before, after);
    // Independently decoded checkpoints do not share pointers for unchanged records.
    auto prune = [](auto &changes) {
        std::erase_if(changes, [](const auto &change) {
            return change.before && change.after && equal(*change.before, *change.after);
        });
    };
    prune(edit.definitions);
    prune(edit.instances);
    prune(edit.tags);
    prune(edit.materials);
    prune(edit.assets);
    prune(edit.cameraPaths);
    prune(edit.renderPresets);
    std::set<Id> ids;
    for (const auto &[id, body] : before.bodies())
        ids.insert(id);
    for (const auto &[id, body] : after.bodies())
        ids.insert(id);
    for (const auto id : ids) {
        const auto a = before.bodies().contains(id) ? before.bodies().at(id) : nullptr;
        const auto b = after.bodies().contains(id) ? after.bodies().at(id) : nullptr;
        if (!a || !b || *a != *b)
            edit.changes.push_back({id, a, b, {}, {}, {}, true});
    }
    edit.nextIdFloor = after.nextId();
    // A recovered checkpoint is not an explicit save, including its undo baseline.
    before.markRecovered();
    before.apply(std::move(edit), before.revision());
    if (encodeContainer(before) != store.latestAfter())
        fail("CORRUPT_OUTCOMES", "Recovered delta does not reproduce the committed checkpoint");
    return before;
}
QJsonObject undoMetadata(const Document &candidate) {
    const auto history = candidate.history(candidate.history().position - 1, 1);
    const auto &entry = history.entries.front();
    return {{"label", QString::fromStdString(entry.label)},
            {"taskId", QString::fromStdString(entry.metadata.taskId)},
            {"request", QString::fromStdString(entry.metadata.request)},
            {"assistant", entry.metadata.assistant},
            {"commitRevision", QString::number(candidate.revision())}};
}
QJsonObject mappings(const ChangeReport &report) {
    size_t charge = 0;
    auto count = [&](const EntityChanges &values) {
        charge += 64 * (values.created.size() + values.deleted.size() + values.modified.size() + 1);
        for (const auto &[id, targets] : values.descendants)
            charge += 64 * (targets.size() + 1);
        if (charge > 256 * 1024)
            fail("LIMIT_EXCEEDED", "Commit mapping result exceeds its budget; split the task");
    };
    for (const auto &[body, changes] : report) {
        charge += 256;
        count(changes.vertices);
        count(changes.edges);
        count(changes.faces);
        count(changes.curves);
        count(changes.guides);
    }
    auto ids = [](const auto &values) {
        QJsonArray rows;
        for (const auto id : values)
            rows.append(QString::number(id));
        return rows;
    };
    auto entities = [&](const EntityChanges &values) {
        QJsonObject descendants;
        for (const auto &[id, targets] : values.descendants)
            descendants[QString::number(id)] = ids(targets);
        return QJsonObject{{"created", ids(values.created)},
                           {"deleted", ids(values.deleted)},
                           {"modified", ids(values.modified)},
                           {"descendants", descendants}};
    };
    QJsonObject result;
    for (const auto &[body, changes] : report)
        result[QString::number(body)] = QJsonObject{{"vertices", entities(changes.vertices)},
                                                    {"edges", entities(changes.edges)},
                                                    {"faces", entities(changes.faces)},
                                                    {"curves", entities(changes.curves)},
                                                    {"guides", entities(changes.guides)}};
    return result;
}
} // namespace
class TransactionCoordinator::Operation {
  public:
    explicit Operation(TransactionCoordinator &actor, bool allowUnknown = false) : actor_(actor) {
        actor_.owner();
        if (actor_.active_)
            fail("REENTRANT_TRANSACTION", "Document operations cannot reenter the actor");
        if (!allowUnknown)
            actor_.ready();
        actor_.active_ = true;
    }
    ~Operation() { actor_.active_ = false; }

  private:
    TransactionCoordinator &actor_;
};
TransactionCoordinator::TransactionCoordinator(Document document, const QString &root)
    : TransactionCoordinator(std::move(document), root, Options{}) {}
TransactionCoordinator::TransactionCoordinator(Document document, const QString &root,
                                               Options options)
    : ownedDocument_(std::move(document)), document_(*ownedDocument_),
      staging_(options.staging, std::move(options.monotonic)) {
    initialize(root, std::move(options));
}
TransactionCoordinator::TransactionCoordinator(BorrowedDocument document, const QString &root)
    : TransactionCoordinator(document, root, Options{}) {}
TransactionCoordinator::TransactionCoordinator(BorrowedDocument document, const QString &root,
                                               Options options)
    : document_(document.document), staging_(options.staging, std::move(options.monotonic)) {
    if (options.mode != OpenMode::RequireCurrent)
        fail("INVALID_REQUEST", "Recover an independent document before binding the native editor");
    initialize(root, std::move(options));
}
void TransactionCoordinator::initialize(const QString &root, Options options) {
    store_ = std::make_unique<OutcomeStore>(root, QString::fromStdString(document_.identity()),
                                            options.outcomes, std::move(options.wallClock),
                                            std::move(options.fault));
    if (options.mode == OpenMode::RecoverLatest)
        document_ = recovered(*store_);
    else if (!store_->latestAfter().isEmpty()) {
        const auto last = decodeContainer(store_->latestAfter());
        if (document_.revision() < last.revision() ||
            (document_.revision() == last.revision() &&
             encodeContainer(document_) != store_->latestAfter()))
            fail("RECONCILIATION_REQUIRED", "Input model predates or diverges from the last "
                                            "durable transaction; explicitly recover it");
    }
    scope_ = document_.saveStamp();
    abortOrphans();
}
void TransactionCoordinator::owner() const {
    if (std::this_thread::get_id() != owner_)
        fail("WRONG_THREAD", "Document actor must run on its owning thread");
    if (!document_.owns(scope_))
        fail("SCOPE_CLOSED", "The bound document session has been replaced");
}
void TransactionCoordinator::ready() const {
    if (publication_ || store_->uncertain())
        fail("OUTCOME_UNKNOWN", "Reconcile the uncertain transaction before dependent operations");
}
const Document &TransactionCoordinator::document() const {
    owner();
    return document_;
}
bool TransactionCoordinator::uncertain() const {
    owner();
    return publication_.has_value() || store_->uncertain();
}
size_t TransactionCoordinator::retainedStagingBytes() const {
    owner();
    return staging_.retainedBytes(document_);
}
void TransactionCoordinator::edit(const std::function<void(Document &)> &operation) {
    Operation guard(*this);
    auto candidate = document_;
    const auto base = document_.saveStamp();
    const auto revision = document_.revision();
    operation(candidate);
    if (!candidate.owns(base) || candidate.identity() != document_.identity() ||
        candidate.revision() < revision)
        fail("INVALID_EDIT",
             "Manual operation must preserve document identity/session and revision ordering");
    static_assert(std::is_nothrow_move_assignable_v<Document>);
    document_ = std::move(candidate);
}
void TransactionCoordinator::release(const QString &id) {
    const auto i = bindings_.find(id);
    if (i == bindings_.end())
        return;
    staging_.release(i->second.stageId);
    bindings_.erase(i);
}
void TransactionCoordinator::abortOrphans() {
    for (const auto &record : store_->pendingRequests()) {
        const auto id = record["requestId"].toString();
        if (!bindings_.contains(id))
            store_->abort(id, record["payloadHash"].toString(), "STAGING_UNAVAILABLE");
    }
}
QJsonObject TransactionCoordinator::prepare(const QJsonObject &batch, int ttl) {
    Operation guard(*this);
    // Retire stale/expired bindings before staging admission; durable terminal
    // outcomes remain available independently of the volatile preview storage.
    const auto previous = bindings_;
    for (const auto &[id, binding] : previous)
        checkedStatus(id, binding.hash);
    abortOrphans();
    auto preview = staging_.prepare(document_, batch, ttl);
    return begin(std::move(preview), StagingSession::batchHash(batch), ttl);
}
QJsonObject TransactionCoordinator::sealCompact(const StagingSession &source,
                                                const QString &stageId, int ttl) {
    Operation guard(*this);
    auto [preview, hash] = staging_.admitPrepared(document_, source, stageId, ttl);
    return begin(std::move(preview), hash, ttl);
}
QJsonObject TransactionCoordinator::sealNative(const StagingSession &source,
                                               const QString &stageId, int ttl,
                                               const QString &legacyHash,
                                               const OutcomeStore::BeforeBeginWrite &beforeWrite) {
    Operation guard(*this);
    if (!beforeWrite)
        fail("INVALID_REQUEST", "Native sealing requires an intent callback");
    auto [preview, hash] = staging_.admitPrepared(document_, source, stageId, ttl, legacyHash);
    return begin(std::move(preview), hash, ttl, beforeWrite);
}
QJsonObject TransactionCoordinator::begin(QJsonObject preview, const QString &hash, int ttl,
                                           const OutcomeStore::BeforeBeginWrite &beforeWrite) {
    const auto stageId = preview["stageId"].toString();
    QString id;
    try {
        store_->begin(document_, hash, ttl, [&](const QString &requestId, const QString &) {
            id = requestId;
            preview["requestId"] = id;
            preview["payloadHash"] = hash;
            preview["outcome"] = "pending";
            bindings_.emplace(id, Binding{stageId, hash});
            if (beforeWrite)
                beforeWrite(id, hash);
        });
        return preview;
    } catch (...) {
        if (!beforeWrite || !store_->uncertain()) {
            bindings_.erase(id);
            staging_.release(stageId);
        }
        throw;
    }
}
QJsonObject TransactionCoordinator::checkedStatus(const QString &id, const QString &hash,
                                                  bool scoped) {
    auto outcome = store_->lookup(id, hash);
    if (outcome["status"] != "pending") {
        release(id);
        return outcome;
    }
    const auto i = bindings_.find(id);
    if (i == bindings_.end())
        return store_->abort(id, hash, "STAGING_UNAVAILABLE");
    try {
        if (scoped)
            staging_.checkProposal(document_, i->second.stageId);
        else
            staging_.proposal(document_, i->second.stageId);
    } catch (const InspectionError &e) {
        if (e.code() != "STALE_PROPOSAL" && e.code() != "STAGE_UNAVAILABLE")
            throw;
        outcome =
            store_->abort(id, hash, e.code() == "STALE_PROPOSAL" ? "STALE_REVISION" : "EXPIRED");
        release(id);
    }
    return outcome;
}
TransactionCoordinator::Binding &TransactionCoordinator::binding(const QString &id,
                                                                 const QString &hash,
                                                                 bool scoped) {
    const auto outcome = checkedStatus(id, hash, scoped);
    if (outcome["status"] != "pending")
        fail("TRANSACTION_NOT_PENDING", "Inspect the terminal transaction outcome");
    return bindings_.at(id);
}
QJsonObject TransactionCoordinator::preview(const QString &id, const QString &hash) {
    Operation guard(*this);
    const auto &b = binding(id, hash);
    return staging_.describe(document_, b.stageId);
}
QJsonObject TransactionCoordinator::previewCompact(const QString &id, const QString &hash) {
    Operation guard(*this);
    const auto &b = binding(id, hash, true);
    return staging_.describe(document_, b.stageId, false);
}
const Document &TransactionCoordinator::compactSnapshot(const QString &id,
                                                         const QString &hash) const {
    owner();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Document operations cannot reenter the actor");
    ready();
    // Use the retained binding only. Status and preview can retire expired
    // proposals and record durable outcomes as part of their lookup.
    const auto found = bindings_.find(id);
    if (found == bindings_.end() || found->second.hash != hash)
        fail("TRANSACTION_UNAVAILABLE", "Sealed proposal is unavailable");
    return staging_.snapshot(document_, found->second.stageId);
}
std::shared_ptr<const Document::PreparedEdit>
TransactionCoordinator::previewEdit(const QString &id, const QString &hash) {
    Operation guard(*this);
    const auto &b = binding(id, hash);
    return staging_.proposal(document_, b.stageId);
}
QJsonObject TransactionCoordinator::inspect(const QString &id, const QString &hash,
                                            const QJsonObject &query, InspectionSurface surface,
                                            const QString &cursorScope) {
    Operation guard(*this);
    const auto &b = binding(id, hash);
    return staging_.inspect(document_, b.stageId, query, surface, cursorScope);
}
QJsonObject TransactionCoordinator::diff(const QString &id, const QString &hash, size_t offset,
                                         size_t limit) {
    Operation guard(*this);
    const auto &b = binding(id, hash);
    return staging_.changes(document_, b.stageId, offset, limit);
}
void TransactionCoordinator::publish() {
    if (!publication_ || !document_.isCurrentSnapshot(publication_->base) ||
        document_.revision() != publication_->revision)
        fail("OUTCOME_UNKNOWN", "Live model no longer matches the pending publication baseline");
    static_assert(std::is_nothrow_move_assignable_v<Document>);
    document_ = std::move(*publication_->candidate);
    release(publication_->requestId);
    publication_.reset();
}
QJsonObject TransactionCoordinator::commit(const QString &id, const QString &hash) {
    Operation guard(*this);
    return commitPending(id, hash, false);
}
QJsonObject TransactionCoordinator::commitPending(const QString &id, const QString &hash,
                                                  bool scoped,
                                                  const std::function<bool()> &stillEligible,
                                                  const std::function<void()> &beforeExpiryAbort) {
    auto outcome = stillEligible ? store_->lookup(id, hash) : checkedStatus(id, hash, scoped);
    if (outcome["status"] != "pending")
        return outcome;
    const auto binding = bindings_.find(id);
    if (binding == bindings_.end())
        fail("TRANSACTION_UNAVAILABLE", "Sealed proposal is unavailable");
    const auto stageId = binding->second.stageId;
    const auto proposal = staging_.proposal(document_, stageId, !scoped);
    auto candidate = std::make_unique<Document>(document_);
    const auto report = candidate->applyPrepared(*proposal);
    auto result = staging_.describe(document_, stageId, !scoped)["createdIds"].toObject();
    result["transactionApiVersion"] = 1;
    result["revision"] = QString::number(candidate->revision());
    result["undo"] = undoMetadata(*candidate);
    result["mappings"] = mappings(report);
    QJsonArray changes;
    size_t offset = 0;
    do {
        const auto page = staging_.changes(document_, stageId, offset, 100, !scoped);
        for (const auto &row : page["changes"].toArray())
            changes.append(row);
        if (QJsonDocument(QJsonObject{{"changes", changes}}).toJson(QJsonDocument::Compact).size() >
            256 * 1024)
            fail("LIMIT_EXCEEDED", "Commit change result exceeds 256 KiB; split the task");
        if (page["nextOffset"].isNull())
            break;
        offset = size_t(page["nextOffset"].toDouble());
    } while (true);
    result["changes"] = changes;
    if (QJsonDocument(result).toJson(QJsonDocument::Compact).size() > 256 * 1024)
        fail("LIMIT_EXCEEDED", "Commit result exceeds 256 KiB; split the task");
    // Final expiry check immediately before accepting durable commit work.
    staging_.proposal(document_, stageId, !scoped);
    if (stillEligible && !stillEligible()) {
        beforeExpiryAbort();
        return cancelPending(id, hash, QStringLiteral("EXPIRED"));
    }
    publication_ =
        Publication{id, hash, document_.saveStamp(), document_.revision(), std::move(candidate)};
    try {
        outcome =
            store_->commit(id, hash, document_, *publication_->candidate, result, beforeExpiryAbort);
    } catch (...) {
        if (!store_->uncertain())
            publication_.reset();
        throw;
    }
    if (outcome["status"] == "committed")
        publish();
    else
        resolvePublication(outcome);
    return outcome;
}
QJsonObject TransactionCoordinator::cancel(const QString &id, const QString &hash) {
    Operation guard(*this);
    return cancelPending(id, hash);
}
QJsonObject TransactionCoordinator::cancelPending(const QString &id, const QString &hash,
                                                  const QString &reason) {
    auto result = store_->abort(id, hash, reason);
    if (result["status"] != "pending")
        release(id);
    return result;
}
QJsonObject TransactionCoordinator::status(const QString &id, const QString &hash) {
    Operation guard(*this, true);
    if (publication_ || store_->uncertain()) {
        if (publication_ && publication_->requestId == id && publication_->hash != hash)
            fail("REQUEST_CONFLICT", "Request identity is bound to another payload");
        return {{"apiVersion", 1},
                {"documentId", QString::fromStdString(document_.identity())},
                {"requestId", id},
                {"status", "unknown"},
                {"reconciliationRequired", true}};
    }
    return checkedStatus(id, hash);
}
QJsonObject TransactionCoordinator::reconcile() {
    Operation guard(*this, true);
    store_->reconcile();
    QJsonObject result{{"status", "ready"}};
    if (publication_) {
        result = store_->lookup(publication_->requestId, publication_->hash);
        if (result["status"] == "pending")
            result =
                store_->abort(publication_->requestId, publication_->hash, "VERIFIED_NO_COMMIT");
        resolvePublication(result);
    }
    abortOrphans();
    return result;
}
void TransactionCoordinator::resolvePublication(const QJsonObject &result) {
    if (result["status"] == "committed") {
        if (store_->latestOutcome()["requestId"] != publication_->requestId ||
            store_->latestAfter() != encodeContainer(*publication_->candidate))
            fail("OUTCOME_UNKNOWN", "Durable candidate differs from retained publication");
        publish();
    } else if (result["status"] == "aborted") {
        release(publication_->requestId);
        publication_.reset();
    } else
        fail("OUTCOME_UNKNOWN", "Pending publication has no reconcilable durable identity");
}
QJsonObject TransactionCoordinator::observedStatus(const QString &id, const QString &hash) const {
    auto result = store_->lookupScoped(id, hash);
    if (publication_ && result["status"] != "unknown")
        return {{"apiVersion", 1},
                {"documentId", result["documentId"]},
                {"epoch", result["epoch"]},
                {"requestId", id},
                {"status", "unknown"},
                {"reconciliationRequired", true}};
    return result;
}
QJsonObject TransactionCoordinator::statusCompact(const QString &id, const QString &hash) {
    Operation guard(*this, true);
    return observedStatus(id, hash);
}
QJsonObject TransactionCoordinator::commitCompact(const QString &id, const QString &hash) {
    Operation guard(*this, true);
    (void)store_->lookupScoped(id, hash);
    ready();
    return commitPending(id, hash, true);
}
QJsonObject TransactionCoordinator::cancelCompact(const QString &id, const QString &hash) {
    Operation guard(*this, true);
    (void)store_->lookupScoped(id, hash);
    ready();
    return cancelPending(id, hash);
}
QJsonObject TransactionCoordinator::reconcileCompact(const QString &id, const QString &hash) {
    Operation guard(*this, true);
    if (publication_ && publication_->requestId != id)
        return observedStatus(id, hash);
    if (!publication_ && !store_->uncertain())
        return checkedStatus(id, hash, true);
    auto result = store_->reconcileScoped(id, hash);
    if (publication_) {
        if (result["status"] == "committed" || result["status"] == "aborted")
            resolvePublication(result);
        else if (result["status"] == "pending")
            return observedStatus(id, hash);
    } else if (result["status"] == "aborted")
        release(id);
    return result;
}
QJsonObject TransactionCoordinator::commitNative(const QString &id, const QString &hash,
                                                  const std::function<bool()> &stillEligible,
                                                  const std::function<void()> &beforeExpiryAbort) {
    Operation guard(*this);
    if (!stillEligible || !beforeExpiryAbort)
        fail("INVALID_REQUEST", "Native publication requires eligibility and expiry callbacks");
    try {
        return commitPending(id, hash, true, stillEligible, beforeExpiryAbort);
    } catch (const InspectionError &error) {
        if (error.code() != "STAGE_UNAVAILABLE")
            throw;
        beforeExpiryAbort();
        return cancelPending(id, hash, QStringLiteral("EXPIRED"));
    }
}
QJsonObject TransactionCoordinator::cancelNative(const QString &id, const QString &hash,
                                                  const QString &reason) {
    Operation guard(*this);
    return cancelPending(id, hash, reason);
}
QJsonObject TransactionCoordinator::reconcileNative(const QString &id, const QString &hash,
                                                    const QString &abortReason, bool allowAbsent) {
    Operation guard(*this, true);
    if (publication_ && publication_->requestId != id)
        return observedStatus(id, hash);
    auto result = store_->reconcileNative(id, hash, abortReason, allowAbsent);
    if (publication_) {
        if (result["status"] == "committed" || result["status"] == "aborted")
            resolvePublication(result);
        else if (result["status"] != "unknown")
            fail("OUTCOME_UNKNOWN", "Checkpoint does not verify the retained publication");
    } else if (result["status"] == "aborted" || result["status"] == "absent")
        release(id);
    return result;
}
} // namespace sketchy
