#include "automation/compact_targets.hpp"
#include "automation/compact_steps.hpp"
#include "automation/entity_search_text.hpp"
#include "core/reference_image.hpp"
#include "core/selection.hpp"
#include "core/terrain_records.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <map>
#include <optional>

namespace sketchy {
namespace {
using Time = CompactTargets::Clock::time_point;
constexpr auto lifetime = std::chrono::seconds(60);
constexpr std::size_t handleLimit = 256;
constexpr int spatialBodyLimit = 32000;
constexpr int geometryLimit = 500000;
constexpr int replyBytes = 128 * 1024;
// Allow a fully escaped 128-byte JSON-RPC ID, tool envelopes and the LF.
constexpr int framingBytes = 1024;
constexpr auto handlePlaceholder = "t_00000000-0000-0000-0000-000000000000";
constexpr auto cursorPlaceholder = "f_00000000-0000-0000-0000-000000000000";

QString token(const char *prefix) { return prefix + QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString displayName(const std::string &name) {
    auto text = QString::fromStdString(name).left(256);
    if (!text.isEmpty() && text.back().isHighSurrogate())
        text.chop(1);
    return text;
}

enum class Kind { Geometry, Group, Component, ReferenceImage, Terrain };

Kind bodyKind(const Document &doc, const Body &body) {
    if (doc.instances().contains(body.id))
        return Kind::Component;
    switch (body.kind) {
    case BodyKind::Group: return Kind::Group;
    case BodyKind::ReferenceImage: return Kind::ReferenceImage;
    case BodyKind::Terrain: return Kind::Terrain;
    case BodyKind::Geometry: return Kind::Geometry;
    }
    return Kind::Geometry;
}

QString kindName(Kind value) {
    switch (value) {
    case Kind::Geometry: return "geometry";
    case Kind::Group: return "group";
    case Kind::Component: return "component";
    case Kind::ReferenceImage: return "reference_image";
    case Kind::Terrain: return "terrain";
    }
    return {};
}

Id definitionId(const Document &doc, Id body) {
    const auto instance = doc.instances().find(body);
    return instance == doc.instances().end() ? 0 : instance->second->definition;
}

struct Provenance {
    Kind kind;
    // Leaf to root, including each concrete placement and its definition.
    std::vector<std::pair<Id, Id>> path;

    Id body() const { return path.front().first; }

    bool resolves(const Document &doc) const {
        auto id = body();
        for (auto [bodyId, definition] : path) {
            const auto entry = doc.bodies().find(id);
            if (id != bodyId || entry == doc.bodies().end() || definitionId(doc, id) != definition)
                return false;
            id = entry->second->parent;
        }
        return !id && bodyKind(doc, *doc.bodies().at(body())) == kind;
    }
};

Provenance provenance(const Document &doc, Id body) {
    Provenance result{bodyKind(doc, *doc.bodies().at(body)), {}};
    for (auto id = body; id; id = doc.bodies().at(id)->parent)
        result.path.emplace_back(id, definitionId(doc, id));
    return result;
}

struct Handle {
    QString token;
    Provenance target;
    Time deadline;
};

struct Cursor {
    QString token;
    QJsonObject scope;
    std::size_t offset;
    Time deadline;
};

struct Bounds {
    Vec3 minimum, maximum;

    void include(Vec3 point) {
        minimum = {std::min(minimum.x, point.x), std::min(minimum.y, point.y),
                   std::min(minimum.z, point.z)};
        maximum = {std::max(maximum.x, point.x), std::max(maximum.y, point.y),
                   std::max(maximum.z, point.z)};
    }

    bool contains(Vec3 p) const {
        return p.x >= minimum.x - tolerance && p.x <= maximum.x + tolerance &&
               p.y >= minimum.y - tolerance && p.y <= maximum.y + tolerance &&
               p.z >= minimum.z - tolerance && p.z <= maximum.z + tolerance;
    }

    bool matches(const Bounds &target, const QString &relation) const {
        if (relation == "contained")
            return contains(target.minimum) && contains(target.maximum);
        if (relation == "center")
            return contains((target.minimum + target.maximum) * .5);
        return target.minimum.x <= maximum.x + tolerance && target.maximum.x >= minimum.x - tolerance &&
               target.minimum.y <= maximum.y + tolerance && target.maximum.y >= minimum.y - tolerance &&
               target.minimum.z <= maximum.z + tolerance && target.maximum.z >= minimum.z - tolerance;
    }
};

Vec3 point(const QJsonValue &value) {
    const auto a = value.toArray();
    return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
}

QJsonArray point(Vec3 value) { return {value.x, value.y, value.z}; }

struct Row {
    const Body *body;
    std::size_t parent;
    bool hidden;
    std::optional<Bounds> bounds{};
};

constexpr auto noParent = std::size_t(-1);

void charge(int &remaining, std::size_t count, const char *path) {
    if (count > std::size_t(remaining))
        throw CompactTargetError("LIMIT_EXCEEDED", "Narrow the search to a smaller subtree.",
                                 path, {{"maximumRecords", geometryLimit}});
    remaining -= int(count);
}

std::vector<Row> hierarchy(const Document &doc, Id subtree, bool visibility, bool spatial) {
    // The scene map is bounded by the core materialized body limit. Each parent
    // list inherits its order from the map; preorder is lexicographic by ID path.
    std::map<Id, std::vector<const Body *>> children;
    for (const auto &[id, body] : doc.bodies())
        children[body->parent].push_back(body.get());

    std::vector<Row> rows;
    auto append = [&](auto &self, const Body *body, std::size_t parent, bool hidden) -> void {
        if (spatial && rows.size() == spatialBodyLimit)
            throw CompactTargetError("LIMIT_EXCEEDED", "Narrow the search to a smaller subtree.",
                                     "/subtreeHandle", {{"maximumBodies", spatialBodyLimit}});
        if (visibility && !hidden)
            hidden = body->hidden || !tagVisible(doc.tags(), body->tag);
        const auto index = rows.size();
        rows.push_back({body, parent, hidden});
        if (const auto found = children.find(body->id); found != children.end())
            for (auto *child : found->second)
                self(self, child, index, hidden);
    };
    if (subtree) {
        const auto *root = doc.bodies().at(subtree).get();
        const bool ancestorHidden =
            visibility && root->parent && Selection{}.hidden(doc, {root->parent, SelectionKind::Body, 0});
        append(append, root, noParent, ancestorHidden);
    } else if (const auto roots = children.find(0); roots != children.end()) {
        for (auto *root : roots->second)
            append(append, root, noParent, false);
    }
    return rows;
}

void findBounds(const Document &doc, std::vector<Row> &rows, const Transform &frame) {
    int remaining = geometryLimit;
    for (auto &row : rows) {
        const auto &body = *row.body;
        const auto count = body.surface.vertices.size() + (body.referenceImage ? 4 : 0);
        if (!count)
            continue;
        charge(remaining, count, "/bounds");
        // Transform the actual vertices into the requested frame before
        // enclosing them, so rotation does not inflate descendant bounds.
        Transform world;
        try {
            world = doc.worldTransform(body.id);
        } catch (const std::runtime_error &) {
            throw CompactTargetError("UNAVAILABLE_CONTEXT", "A target has an unusable world transform.",
                                     "/bounds");
        }
        auto include = [&](Vec3 p) {
            const auto q = frame.point(world.point(p));
            if (row.bounds)
                row.bounds->include(q);
            else
                row.bounds = Bounds{q, q};
        };
        for (const auto &[id, p] : body.surface.vertices)
            include(p);
        if (body.referenceImage)
            for (auto p : referenceImageCorners(*body.referenceImage, {}))
                include(p);
    }
    for (std::size_t i = rows.size(); i-- > 0;) {
        const auto &row = rows[i];
        if (row.parent == noParent || !row.bounds)
            continue;
        auto &parent = rows[row.parent].bounds;
        if (parent) {
            parent->include(row.bounds->minimum);
            parent->include(row.bounds->maximum);
        } else {
            parent = row.bounds;
        }
    }
}

bool equalText(const QString &query, const std::string &name) {
    return QString::fromStdString(name).compare(query, Qt::CaseInsensitive) == 0;
}

bool hasRole(const Body &body, const QString &role) {
    for (const auto *key : {"role", "recipe.role", "recipe.kind"}) {
        const auto found = body.properties.find(key);
        if (found != body.properties.end())
            if (const auto *value = std::get_if<std::string>(&found->second); value && equalText(role, *value))
                return true;
    }
    return false;
}

bool hasMaterial(const Document &doc, const Body &body, const QString &name, int &remaining) {
    auto matches = [&](Id id) { return id && equalText(name, doc.materials().at(id)->name); };
    if (matches(body.materials.front) || matches(body.materials.back))
        return true;
    for (const auto &[face, sides] : body.faceMaterials) {
        charge(remaining, 1, "/filters/material");
        if (matches(sides.front) || matches(sides.back))
            return true;
    }
    if (body.terrain) {
        for (const auto &edit : body.terrain->edits) {
            charge(remaining, 1, "/filters/material");
            if (!edit->data)
                continue;
            const auto materials = edit->data->materials();
            charge(remaining, materials.size(), "/filters/material");
            if (std::ranges::any_of(materials, matches))
                return true;
        }
    }
    return false;
}

struct Query {
    QString text, role, kind, tag, material, definition, visibility, relation;
    std::optional<Bounds> bounds;
};

struct Match {
    std::size_t index;
    EntityNameMatch nameMatch;
};

std::vector<Match> rank(const Document &doc, const std::vector<Row> &rows, const Query &q) {
    std::vector<Match> matches;
    int remainingMaterial = geometryLimit;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto &row = rows[i];
        const auto &body = *row.body;
        const auto name = matchEntityName(QString::fromStdString(body.name), q.text);
        if (name == EntityNameMatch::None ||
            (q.visibility == "visible" && row.hidden) || (q.visibility == "hidden" && !row.hidden) ||
            (!q.kind.isEmpty() && q.kind != kindName(bodyKind(doc, body))) ||
            (!q.role.isEmpty() && !hasRole(body, q.role)) ||
            (!q.tag.isEmpty() && !(body.tag ? equalText(q.tag, doc.tags().at(body.tag)->name)
                                           : q.tag == "untagged")) ||
            (q.bounds && (!row.bounds || !q.bounds->matches(*row.bounds, q.relation))))
            continue;
        if (!q.definition.isEmpty()) {
            const auto id = definitionId(doc, body.id);
            if (!id || !equalText(q.definition, doc.definitions().at(id)->name))
                continue;
        }
        if (!q.material.isEmpty() && !hasMaterial(doc, body, q.material, remainingMaterial))
            continue;
        matches.push_back({i, name});
    }
    std::ranges::sort(matches, [](const Match &a, const Match &b) {
        if (a.nameMatch != b.nameMatch)
            return a.nameMatch > b.nameMatch;
        return a.index < b.index;
    });
    return matches;
}

QJsonArray reasons(const Query &q, EntityNameMatch name, bool subtree) {
    QJsonArray reasons;
    switch (name) {
    case EntityNameMatch::Exact: reasons.append("name_exact"); break;
    case EntityNameMatch::Prefix: reasons.append("name_prefix"); break;
    case EntityNameMatch::Contains: reasons.append("name_contains"); break;
    default: break;
    }
    if (subtree)
        reasons.append("subtree");
    if (!q.role.isEmpty())
        reasons.append("role");
    if (!q.kind.isEmpty())
        reasons.append("kind");
    if (!q.tag.isEmpty())
        reasons.append("tag");
    if (!q.material.isEmpty())
        reasons.append("material");
    if (!q.definition.isEmpty())
        reasons.append("definition");
    if (q.visibility != "all")
        reasons.append("visibility");
    if (q.bounds)
        reasons.append("bounds");
    if (reasons.isEmpty())
        reasons.append("browse");
    return reasons;
}

QJsonObject normalized(QJsonObject request) {
    request.remove("cursor");
    request.remove("documentId");
    request.remove("expectedRevision");
    request["limit"] = request["limit"].toInt(compactFindDefaultLimit);
    const auto text = request["text"].toString().trimmed().toCaseFolded();
    if (text.isEmpty())
        request.remove("text");
    else
        request["text"] = text;
    auto filters = request["filters"].toObject();
    for (const auto *key : {"role", "tag", "material", "definition"}) {
        if (!filters.contains(key))
            continue;
        const auto value = filters[key].toString().trimmed().toCaseFolded();
        if (value.isEmpty())
            throw CompactTargetError("INVALID_REQUEST", "Supply a nonblank filter value.",
                                     QString("/filters/") + key);
        filters[key] = value;
    }
    if (filters["visibility"] == "all")
        filters.remove("visibility");
    if (filters.isEmpty())
        request.remove("filters");
    else
        request["filters"] = filters;
    if (request.contains("bounds")) {
        auto bounds = request["bounds"].toObject();
        if (!bounds.contains("relation"))
            bounds["relation"] = "intersects";
        request["bounds"] = bounds;
    }
    return request;
}

bool fits(const QJsonObject &result) {
    const auto structured = QJsonDocument(result).toJson(QJsonDocument::Compact);
    const auto escaped = QJsonDocument(QJsonObject{{"text", QString::fromUtf8(structured)}})
                             .toJson(QJsonDocument::Compact);
    return structured.size() + escaped.size() <= replyBytes - framingBytes;
}

[[noreturn]] void badCursor() {
    throw CompactTargetError("INVALID_CURSOR", "Restart model.find by omitting the cursor.", "/cursor");
}

[[noreturn]] void badHandle(const QString &path) {
    throw CompactTargetError("INVALID_HANDLE", "Select a current target returned by model.find.", path);
}
} // namespace

struct CompactTargets::State {
    const Document &doc;
    Now now;
    const Document::SaveStamp binding{doc.saveStamp()};
    Document::SaveStamp snapshot{binding};
    std::uint64_t revision{doc.revision()};
    bool closed{};
    std::vector<Handle> handles;
    std::vector<Cursor> cursors;

    State(const Document &document, Now clock) : doc(document), now(std::move(clock)) {
        handles.reserve(handleLimit);
        cursors.reserve(compactCursorLimit);
    }

    Time refresh() {
        if (closed || !doc.owns(binding))
            throw CompactTargetError("WRONG_DOCUMENT", "Open a new connection to the bound model.");
        if (doc.revision() != revision || !doc.isCurrentSnapshot(snapshot)) {
            handles.clear();
            cursors.clear();
            revision = doc.revision();
            snapshot = doc.saveStamp();
        }
        const auto time = now();
        std::erase_if(handles, [time](const auto &entry) { return time >= entry.deadline; });
        std::erase_if(cursors, [time](const auto &entry) { return time >= entry.deadline; });
        return time;
    }

    const Handle &resolve(const QString &token, const QString &path) const {
        const auto found = std::ranges::find(handles, token, &Handle::token);
        if (found == handles.end() || !found->target.resolves(doc))
            badHandle(path);
        return *found;
    }
};

CompactTargetError::CompactTargetError(const char *errorCode, const char *message, QString at,
                                       QJsonObject extra)
    : std::runtime_error(message), code(errorCode), path(std::move(at)), details(std::move(extra)) {}

CompactTargets::CompactTargets(const Document &document, Now now)
    : state_(std::make_unique<State>(document, std::move(now))) {}

CompactTargets::~CompactTargets() = default;

void CompactTargets::close() {
    state_->handles.clear();
    state_->cursors.clear();
    state_->closed = true;
}

CompactTargets::Target CompactTargets::lookup(const QString &handle, CompactTargetKind kind,
                                               QString path) {
    state_->refresh();
    const auto &record = state_->resolve(handle, path);
    if (!matchesCompactTargetKind(state_->doc, record.target.body(), kind))
        throw CompactTargetError("CONTEXT_MISMATCH",
                                 kind == CompactTargetKind::Instance
                                     ? "Select a component placement."
                                     : "Select a target of the required kind.",
                                 path);
    return [target = record.target, binding = state_->binding, kind, path = std::move(path)](
               const Document &candidate) {
        if (!candidate.owns(binding) || !target.resolves(candidate) ||
            !matchesCompactTargetKind(candidate, target.body(), kind))
            badHandle(path);
        return target.body();
    };
}

CompactTargets::Target CompactTargets::lookup(const QString &handle, bool requireInstance, QString path) {
    return lookup(handle, requireInstance ? CompactTargetKind::Instance : CompactTargetKind::Body,
                  std::move(path));
}

std::size_t CompactTargets::activeCursors() {
    state_->refresh();
    return state_->cursors.size();
}

QJsonObject CompactTargets::find(const QJsonObject &request, std::size_t otherActiveCursors) {
    auto &state = *state_;
    const auto now = state.refresh();
    const auto scope = normalized(request);
    auto deadline = now + lifetime;
    const bool continuing = request.contains("cursor");
    std::size_t offset{};
    if (continuing) {
        const auto found = std::ranges::find(state.cursors, request["cursor"].toString(), &Cursor::token);
        if (found == state.cursors.end() || found->scope != scope)
            badCursor();
        deadline = found->deadline;
        offset = found->offset;
    }
    Id subtree{};
    if (scope.contains("subtreeHandle")) {
        const auto &root = state.resolve(scope["subtreeHandle"].toString(), "/subtreeHandle");
        subtree = root.target.body();
        deadline = std::min(deadline, root.deadline);
    }
    const auto filters = scope["filters"].toObject();
    Query query{scope["text"].toString(), filters["role"].toString(), filters["kind"].toString(),
                filters["tag"].toString(), filters["material"].toString(),
                filters["definition"].toString(), filters["visibility"].toString("all"), {}, {}};
    const auto frame = scope["frame"].toObject();
    const auto bounds = scope["bounds"].toObject();
    if (frame.isEmpty() != bounds.isEmpty())
        throw CompactTargetError("INVALID_REQUEST",
                                 frame.isEmpty() ? "Choose world coordinates or select an exact frame target."
                                                 : "Supply bounds in the selected coordinate frame.",
                                 frame.isEmpty() ? "/frame" : "/bounds");
    Transform coordinates;
    if (!bounds.isEmpty()) {
        const bool local = frame["space"] == "local";
        if (local != frame.contains("targetHandle"))
            throw CompactTargetError("INVALID_REQUEST", local ? "Select an exact frame target."
                                                               : "World coordinates take no frame target.",
                                     "/frame/targetHandle");
        if (local) {
            const auto &target = state.resolve(frame["targetHandle"].toString(), "/frame/targetHandle");
            deadline = std::min(deadline, target.deadline);
            try {
                coordinates = state.doc.worldTransform(target.target.body()).inverse();
            } catch (const std::runtime_error &) {
                throw CompactTargetError("UNAVAILABLE_CONTEXT", "Choose a frame with a usable transform.",
                                         "/frame/targetHandle");
            }
        }
        query.bounds = Bounds{point(bounds["minimum"]), point(bounds["maximum"])};
        const auto &[min, max] = *query.bounds;
        if (min.x > max.x || min.y > max.y || min.z > max.z)
            throw CompactTargetError("INVALID_REQUEST", "Each maximum must be at least its minimum.",
                                     "/bounds/maximum");
        query.relation = bounds["relation"].toString();
    }

    auto rows = hierarchy(state.doc, subtree, query.visibility != "all", query.bounds.has_value());
    if (query.bounds)
        findBounds(state.doc, rows, coordinates);
    const auto matches = rank(state.doc, rows, query);
    QJsonObject reply{{"documentId", QString::fromStdString(state.doc.identity())},
                      {"revision", QString::number(state.revision)},
                      {"matchStatus", matches.empty() ? "none" : matches.size() == 1 ? "unique" : "multiple"},
                      {"total", int(matches.size())}};
    QJsonArray items;
    auto next = offset;
    const auto limit = scope["limit"].toInt();
    for (; next < matches.size() && items.size() < limit; ++next) {
        const auto match = matches[next];
        const auto &row = rows[match.index];
        const auto &body = *row.body;
        QJsonObject item{{"targetHandle", handlePlaceholder},
                         {"kind", kindName(bodyKind(state.doc, body))},
                         {"name", displayName(body.name)},
                         {"reasons", reasons(query, match.nameMatch, subtree != 0)}};
        if (body.parent)
            item["parentName"] = displayName(state.doc.bodies().at(body.parent)->name);
        try {
            item["worldOrigin"] = point(state.doc.worldTransform(body.id).point({}));
        } catch (const std::runtime_error &) {
            // Nonspatial discovery can still name a body without a usable world transform.
        }
        if (row.bounds)
            item["bounds"] = QJsonObject{{"minimum", point(row.bounds->minimum)},
                                         {"maximum", point(row.bounds->maximum)}};
        items.append(item);
        reply["items"] = items;
        if (next + 1 < matches.size())
            reply["nextCursor"] = cursorPlaceholder;
        else
            reply.remove("nextCursor");
        if (!fits(reply)) {
            items.removeLast();
            break;
        }
    }
    const bool more = next < matches.size();
    if (more && items.isEmpty())
        throw CompactTargetError("LIMIT_EXCEEDED", "A target exceeds the response byte limit.");

    // Plan the page before publishing any references. A failed capacity check
    // leaves existing tokens usable and consumes no slots.
    const bool pinToCursor = continuing;
    std::vector<Handle> newHandles;
    for (qsizetype i = 0; i < items.size(); ++i) {
        const auto id = rows[matches[offset + std::size_t(i)].index].body->id;
        const auto existing = std::ranges::find_if(state.handles, [&](const Handle &entry) {
            return entry.target.body() == id && (!pinToCursor || entry.deadline >= deadline);
        });
        auto item = items[i].toObject();
        if (existing != state.handles.end()) {
            item["targetHandle"] = existing->token;
        } else {
            newHandles.push_back({token("t_"), provenance(state.doc, id), deadline});
            item["targetHandle"] = newHandles.back().token;
        }
        items[i] = item;
    }
    if (state.handles.size() + newHandles.size() > handleLimit)
        throw CompactTargetError("LIMIT_EXCEEDED", "Wait for existing target handles to expire.",
                                 "/limit", {{"maximumHandles", int(handleLimit)}, {"ttlSeconds", 60}});
    reply["items"] = items;
    if (more) {
        const auto existing = std::ranges::find_if(state.cursors, [&](const Cursor &entry) {
            return entry.scope == scope && entry.offset == next && entry.deadline == deadline;
        });
        if (existing != state.cursors.end()) {
            reply["nextCursor"] = existing->token;
        } else {
            if (state.cursors.size() + otherActiveCursors >= compactCursorLimit)
                throw CompactTargetError("LIMIT_EXCEEDED", "Wait for existing cursors to expire.",
                                         "/cursor", {{"maximumCursors", int(compactCursorLimit)},
                                                     {"ttlSeconds", 60}});
            state.cursors.push_back({token("f_"), scope, next, deadline});
            reply["nextCursor"] = state.cursors.back().token;
        }
    } else {
        reply.remove("nextCursor");
    }
    state.handles.insert(state.handles.end(), std::make_move_iterator(newHandles.begin()),
                         std::make_move_iterator(newHandles.end()));
    return reply;
}

} // namespace sketchy
