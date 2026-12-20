#include "automation/staging.hpp"
#include "automation/commands.hpp"
#include "automation/compact_preparation.hpp"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
namespace sketchy {
namespace {
constexpr qsizetype requestLimit = 64 * 1024;
constexpr qsizetype responseLimit = 256 * 1024;
[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}
} // namespace
StagingSession::StagingSession() : StagingSession(Limits{}) {}
StagingSession::StagingSession(Limits limits, Now now) : limits_(limits), now_(std::move(now)) {
    if (!limits.proposals || limits.proposals > 4 || !limits.retainedBytes ||
        limits.retainedBytes > 1024 * 1024 * 1024 || limits.maximumTtlSeconds < 1 ||
        limits.maximumTtlSeconds > maximumTrustedStagingTtlSeconds || !now_)
        throw std::runtime_error("Invalid staging limits");
}
void StagingSession::prune() {
    const auto now = now_();
    for (auto i = stages_.begin(); i != stages_.end();) {
        if (now >= i->second.expires)
            i = stages_.erase(i);
        else
            ++i;
    }
}
size_t StagingSession::charge(const Stage &stage, const Document &live) const {
    return stage.prepared->retainedBytes(live) + stage.fixedBytes;
}
size_t StagingSession::retainedBytes(const Document &live) const {
    size_t total = 0;
    for (const auto &[id, entry] : stages_)
        total += charge(*entry.stage, live);
    return total;
}
void StagingSession::checkProposal(const Document &live, const QString &stageId) const {
    validateStage(live, stageId, true);
}
const Document &StagingSession::snapshot(const Document &live, const QString &stageId) const {
    checkProposal(live, stageId);
    return stages_.at(stageId).stage->prepared->snapshot();
}
void StagingSession::validateStage(const Document &live, const QString &stageId, bool checkExpiry) const {
    const auto i = stages_.find(stageId);
    if (i == stages_.end() || (checkExpiry && now_() >= i->second.expires))
        fail("STAGE_UNAVAILABLE", "Proposal was released, expired or is unknown");
    if (!live.canApply(*i->second.stage->prepared))
        fail("STALE_PROPOSAL", "Live document changed; prepare a new proposal");
}
const StagingSession::Entry &StagingSession::get(const Document &live, const QString &stageId,
                                               bool pruneExpired) {
    if (pruneExpired)
        prune();
    validateStage(live, stageId, !pruneExpired);
    return stages_.at(stageId);
}
QJsonObject StagingSession::envelope(const Document &live, const QString &stageId,
                                     const Entry &entry) const {
    const auto &stage = *entry.stage;
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(live.identity())},
            {"stageId", stageId},
            {"status", "staged"},
            {"baseRevision", QString::number(stage.prepared->baseRevision())},
            {"proposedRevision", QString::number(stage.prepared->snapshot().revision())},
            {"provisionalIds", true},
            {"changeCount", int(stage.changes.size())},
            {"expiresInMs",
             double(std::max<int64_t>(
                 0, std::chrono::duration_cast<std::chrono::milliseconds>(entry.expires - now_())
                        .count()))}};
}
QJsonObject StagingSession::prepare(const Document &live, const QJsonObject &batch,
                                    int ttlSeconds, InspectionSurface surface,
                                    CompactPreparation *compact, InstanceEditPolicy instanceEdits) {
    prune();
    if (ttlSeconds < 1 || ttlSeconds > limits_.maximumTtlSeconds)
        fail("INVALID_REQUEST", "Staging TTL exceeds the host's configured lifetime");
    if (QJsonDocument(batch).toJson(QJsonDocument::Compact).size() > requestLimit)
        fail("LIMIT_EXCEEDED", "Staging request exceeds 64 KiB");
    if (batch["apiVersion"] != 1)
        fail("UNSUPPORTED_VERSION", "Staging requires API version 1");
    if (batch["documentId"].toString().toStdString() != live.identity())
        fail("WRONG_DOCUMENT", "Batch does not target this document");
    if (batch["expectedRevision"] != QString::number(live.revision()))
        fail("STALE_REVISION", "Batch does not target the current revision");
    if (stages_.size() >= limits_.proposals)
        fail("STAGE_LIMIT", "No capacity to prepare another private proposal");
    const auto expires = now_() + std::chrono::seconds(ttlSeconds);
    Stage stage;
    stage.prepared =
        std::make_shared<const Document::PreparedEdit>(live.prepareEdit([&](Document &draft) {
            stage.result = compact ? executeCompactBatch(draft, batch, compact->batch,
                                                         compact->resolve, compact->resolved,
                                                         compact->checkScope, instanceEdits)
                                   : executeBatch(draft, batch, BatchResponse::CreatedIds, nullptr,
                                                  {}, instanceEdits);
            if (surface == InspectionSurface::External && draft.revision() == live.revision()) {
                const auto commands = batch["commands"].toArray();
                if (std::any_of(commands.begin(), commands.end(), [](const auto &value) {
                        return value.toObject()["command"] == "document.purge_unused";
                    }))
                    fail("INVALID_OPERATION", "Purge produced no edit; use document.unused_records "
                                              "for read-only preflight");
            }
        }));
    if (compact) {
        if (compact->resolved.size() != compact->batch.steps.size())
            fail("INVALID_OPERATION", "Incomplete compact command resolution");
        // The executor validated this resolved v1 batch, including its byte limit.
        auto resolvedBatch = batch;
        resolvedBatch["commands"] = compact->resolved;
        stage.compactPayloadHash = batchHash(resolvedBatch);
    }
    stage.result.remove("status");
    stage.result.remove("revision");
    const auto &snapshot = stage.prepared->snapshot();
    auto diff = [&](QString kind, const auto &before, const auto &after, auto equal) {
        auto a = before.begin();
        auto b = after.begin();
        while (a != before.end() || b != after.end()) {
            if (b == after.end() || (a != before.end() && a->first < b->first)) {
                stage.changes.push_back({kind, "removed", a->first});
                ++a;
            } else if (a == before.end() || b->first < a->first) {
                stage.changes.push_back({kind, "created", b->first});
                ++b;
            } else {
                if (!equal(a->second, b->second))
                    stage.changes.push_back({kind, "updated", a->first});
                ++a;
                ++b;
            }
        }
    };
    diff("body", live.bodies(), snapshot.bodies(), std::equal_to<>{});
    diff("definition", live.definitions(), snapshot.definitions(), std::equal_to<>{});
    diff("instance", live.instances(), snapshot.instances(), std::equal_to<>{});
    diff("tag", live.tags(), snapshot.tags(), std::equal_to<>{});
    diff("material", live.materials(), snapshot.materials(), std::equal_to<>{});
    diff("asset", live.assets(), snapshot.assets(), std::equal_to<>{});
    diff("scene", live.scenes(), snapshot.scenes(), std::equal_to<>{});
    diff("camera_path", live.cameraPaths(), snapshot.cameraPaths(), std::equal_to<>{});
    diff("render_preset", live.renderPresets(), snapshot.renderPresets(), std::equal_to<>{});
    diff("annotation", live.annotations(), snapshot.annotations(), std::equal_to<>{});
    diff("section", live.sections(), snapshot.sections(), std::equal_to<>{});
    diff("active_section", live.activeSections(), snapshot.activeSections(), std::equal_to<>{});
    diff("drawing_sheet", live.drawingSheets(), snapshot.drawingSheets(), std::equal_to<>{});
    diff("drawing_view", live.drawingViews(), snapshot.drawingViews(), std::equal_to<>{});
    diff("drawing_item", live.drawingItems(), snapshot.drawingItems(), std::equal_to<>{});
    // Hosted aggregates freeze their inner records together; fresh pointers do
    // not imply that an unrelated host or attachment changed.
    const auto sameRecord = [](const auto &a, const auto &b) { return a == b || *a == *b; };
    diff("host", live.hostedComponents().hosts, snapshot.hostedComponents().hosts, sameRecord);
    diff("attachment", live.hostedComponents().attachments, snapshot.hostedComponents().attachments,
         sameRecord);
    if (live.displayUnits() != snapshot.displayUnits())
        stage.changes.push_back({"displayUnits", "updated", 0});
    if (live.displayPrecision() != snapshot.displayPrecision())
        stage.changes.push_back({"displayPrecision", "updated", 0});
    if (live.solar() != snapshot.solar())
        stage.changes.push_back({"solar", "updated", 0});
    if (live.site() != snapshot.site())
        stage.changes.push_back({"site", "updated", 0});
    if (live.style() != snapshot.style())
        stage.changes.push_back({"style", "updated", 0});
    const auto resultBytes = QJsonDocument(stage.result).toJson(QJsonDocument::Compact).size();
    if (resultBytes > responseLimit - 4096)
        fail("LIMIT_EXCEEDED", "Proposed created-ID result exceeds 256 KiB; split the task");
    stage.fixedBytes = size_t(resultBytes) * 2 + stage.changes.capacity() * 256 + sizeof(Stage) +
                       sizeof(Entry) + size_t(stage.compactPayloadHash.size()) * sizeof(QChar) + 1024;
    return retain(live, {std::make_shared<const Stage>(std::move(stage)), expires});
}
QString StagingSession::batchHash(const QJsonObject &batch) {
    return QString::fromLatin1(
        QCryptographicHash::hash(QJsonDocument(batch).toJson(QJsonDocument::Compact),
                                 QCryptographicHash::Sha256)
            .toHex());
}
std::pair<QJsonObject, QString>
StagingSession::admitPrepared(const Document &live, const StagingSession &source, const QString &id,
                              int ttlSeconds, const QString &legacyHash) {
    // Other durable bindings retain their slots until their own outcome is resolved.
    if (ttlSeconds < 1 || ttlSeconds > limits_.maximumTtlSeconds)
        fail("INVALID_REQUEST", "Staging TTL exceeds the host's configured lifetime");
    if (stages_.size() >= limits_.proposals)
        fail("STAGE_LIMIT", "No capacity to prepare another private proposal");
    source.checkProposal(live, id);
    const auto &stage = source.stages_.at(id).stage;
    const auto &hash = legacyHash.isEmpty() ? stage->compactPayloadHash : legacyHash;
    if (hash.isEmpty())
        fail("INVALID_OPERATION", "Proposal was not prepared by the compact executor");
    // Keep the source entry valid until durable begin and dispatcher admission succeed.
    return {retain(live, {stage, now_() + std::chrono::seconds(ttlSeconds)}), hash};
}
QJsonObject StagingSession::retain(const Document &live, Entry entry) {
    if (retainedBytes(live) + charge(*entry.stage, live) > limits_.retainedBytes)
        fail("STAGE_LIMIT", "Proposal exceeds the retained staging budget");
    if (now_() >= entry.expires)
        fail("STAGE_UNAVAILABLE", "Proposal expired during preparation");
    QString id;
    do {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    } while (stages_.contains(id));
    auto result = envelope(live, id, entry);
    result["createdIds"] = entry.stage->result;
    stages_.emplace(id, std::move(entry));
    return result;
}
QJsonObject StagingSession::describe(const Document &live, const QString &id, bool pruneExpired) {
    const auto &entry = get(live, id, pruneExpired);
    auto result = envelope(live, id, entry);
    result["createdIds"] = entry.stage->result;
    return result;
}
QJsonObject StagingSession::changes(const Document &live, const QString &id, size_t offset,
                                    size_t limit, bool pruneExpired) {
    const auto &entry = get(live, id, pruneExpired);
    const auto &stage = *entry.stage;
    if (!limit || limit > 100 || offset > stage.changes.size())
        fail("INVALID_REQUEST", "Change page is outside supported bounds");
    auto result = envelope(live, id, entry);
    QJsonArray rows;
    const auto end = offset + std::min(limit, stage.changes.size() - offset);
    for (auto i = offset; i < end; ++i) {
        const auto &row = stage.changes[i];
        rows.append(QJsonObject{
            {"kind", row.kind}, {"id", QString::number(row.id)}, {"action", row.action}});
    }
    result["changes"] = rows;
    result["offset"] = double(offset);
    result["nextOffset"] = end < stage.changes.size() ? QJsonValue(double(end)) : QJsonValue();
    return result;
}
QJsonObject StagingSession::inspect(const Document &live, const QString &id,
                                    const QJsonObject &request, InspectionSurface surface,
                                    const QString &cursorScope) {
    const auto prepared = proposal(live, id);
    auto result = inspectDocument(prepared->snapshot(), request, nullptr, surface,
                                  cursorScope.isEmpty() ? id : cursorScope);
    // A query completing after the TTL must not return an apparently current preview.
    get(live, id);
    result["stageId"] = id;
    result["status"] = "staged";
    result["provisionalIds"] = true;
    result["baseRevision"] = QString::number(prepared->baseRevision());
    if (QJsonDocument(result).toJson(QJsonDocument::Compact).size() > responseLimit)
        fail("LIMIT_EXCEEDED", "Staged inspection exceeds response budget");
    return result;
}
std::shared_ptr<const Document::PreparedEdit> StagingSession::proposal(const Document &live,
                                                                       const QString &id,
                                                                       bool pruneExpired) {
    return get(live, id, pruneExpired).stage->prepared;
}
void StagingSession::release(const QString &id) { stages_.erase(id); }
void StagingSession::clear() { stages_.clear(); }
} // namespace sketchy
