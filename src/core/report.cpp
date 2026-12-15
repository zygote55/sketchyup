#include "core/report.hpp"
#include "core/material_records.hpp"
#include "core/selection.hpp"
#include "core/tag_records.hpp"
#include "core/tags.hpp"
#include "core/wall_projection.hpp"
#include "core/wall_rooms.hpp"
#include "geometry/solid.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <type_traits>

namespace sketchy {
namespace {

// Groups sort "All" first, then by ID for tags, materials and definitions and by label for kinds
// (ADR 0175 §6.1). A label group ("untagged", "—", a kind, "All") carries ID zero; `key` is its
// label, or the decimal ID of an ID group, and `name` is what the CSV group column shows.
struct GroupKey {
    Id id{};
    std::string key, name;
    bool operator<(const GroupKey &other) const {
        return std::tie(id, key) < std::tie(other.id, other.key);
    }
};

const char *const noneLabel = "—";
const GroupKey allGroup{0, "All", "All"};
const GroupKey noneGroup{0, noneLabel, noneLabel};

GroupKey labelGroup(const std::string &label) { return {0, label, label}; }

GroupKey idGroup(Id id, const std::string &name) { return {id, std::to_string(id), name}; }

// The display name of a record, or an empty name when the record is absent (never expected: every
// ID here comes from the document).
template <typename Records> std::string nameOf(const Records &records, Id id) {
    const auto found = records.find(id);
    return found == records.end() ? std::string{} : found->second->name;
}

struct CountAccumulator {
    std::size_t contexts{}, instances{};
    std::set<Id> definitions;
};

struct VolumeAccumulator {
    double volume{};
    std::size_t unvalidated{};
};

// The tag and its folder ancestors (a folder aggregates its descendant tags, §1).
std::vector<Id> tagChain(const Document &doc, Id tag) {
    std::vector<Id> chain;
    for (auto current = tag; current;) {
        const auto found = doc.tags().find(current);
        if (found == doc.tags().end() || chain.size() > 32)
            break;
        chain.push_back(current);
        current = found->second->parent;
    }
    return chain;
}

// The body and its ancestors, nearest first. The hierarchy is validated acyclic on load; the bound
// only keeps a corrupt in-memory document from looping.
std::vector<Id> ancestorsOrSelf(const Document &doc, Id body) {
    std::vector<Id> chain;
    for (auto current = body; current;) {
        const auto found = doc.bodies().find(current);
        if (found == doc.bodies().end())
            break;
        if (chain.size() > 128)
            throw std::runtime_error("Report hierarchy is too deep");
        chain.push_back(current);
        current = found->second->parent;
    }
    return chain;
}

// The triangle rule of measureEntity and Document::worldArea (ADR 0175 §2.3): each world triangle
// contributes half the length of the cross product of its transformed edge vectors, so a mirror
// (negative determinant) changes nothing.
double worldTriangleArea(const Transform &world, const Triangle &triangle) {
    return length(cross(world.vector(triangle.b - triangle.a),
                        world.vector(triangle.c - triangle.a))) *
           .5;
}

std::string familyOf(const Body &body, bool placed) {
    if (body.referenceImage || body.kind == BodyKind::ReferenceImage)
        return "reference_image";
    if (placed)
        return "component";
    if (body.kind == BodyKind::Group)
        return "group";
    if (body.kind == BodyKind::Terrain || body.terrainTile)
        return "terrain";
    return "geometry";
}

// ADR 0175 §6.1: the statuses the invalid table lists, in the CSV's fixed order. Any other status
// (none is expected) follows in byte order rather than being dropped.
constexpr std::array<std::string_view, 10> invalidOrder{"empty",
                                                        "loose_geometry",
                                                        "open_boundary",
                                                        "non_manifold",
                                                        "inconsistent_winding",
                                                        "degenerate",
                                                        "self_intersection",
                                                        "ambiguous_containment",
                                                        "multiple_shells",
                                                        "analysis_limit"};

template <typename Row, typename Key>
void applyBindings(std::vector<Row> &rows, const std::optional<std::set<Key>> &bindings,
                   ReportBindingKind kind, std::vector<ReportBindingWarning> &warnings) {
    if (!bindings)
        return;
    auto missing = *bindings;
    std::erase_if(rows, [&](const Row &row) { return !missing.erase(row.id); });
    for (const auto &id : missing) {
        if constexpr (std::is_same_v<Key, std::string>)
            warnings.push_back({kind, id});
        else
            warnings.push_back({kind, std::to_string(id)});
    }
}

double footprintArea(const WallQuad &quad) {
    return (cross(quad[1] - quad[0], quad[2] - quad[0]).z +
            cross(quad[2] - quad[0], quad[3] - quad[0]).z) * .5;
}

ReportArchitecture reportArchitecture(const Document &doc,
                                      const ReportArchitectureRequest &request) {
    ReportArchitecture result;
    if (doc.wallGraph() && !doc.wallGraph()->walls.empty()) {
        const auto &graph = *doc.wallGraph();
        const auto plan = solveWallGraph(graph);
        const auto rooms = deriveWallRooms(graph);
        // A free end can be a valid branch. Warn when a boundary failure
        // actually prevents us from reporting part of the plan.
        for (const auto &diagnostic : rooms.diagnostics)
            if (diagnostic.kind != WallRoomDiagnosticKind::OpenBoundary)
                result.roomDiagnostics.push_back(diagnostic);
        std::map<Id, ReportWallRow> walls;
        for (const auto &[id, axis] : plan.axes)
            walls.emplace(id, ReportWallRow{id, nameOf(doc.bodies(), id), axis.length,
                                           footprintArea(plan.quads.at(id)) * plan.height, 0});
        for (const auto &[id, opening] : graph.openings) {
            auto &wall = walls.at(opening.wall);
            // Every validated cut is full-thickness, lies between the mitres and clears other cuts.
            const auto thickness = graph.walls.at(opening.wall).thickness;
            wall.netVolume -= opening.width * opening.height * thickness;
            ++wall.openingCount;
            result.openings.push_back({id, opening.wall, opening.kind, opening.side, opening.width,
                                       opening.height, opening.sill, opening.station, {}});
        }
        for (const auto &[id, wall] : walls)
            result.walls.push_back(wall);

        for (const auto &room : rooms.rooms) {
            ReportRoomRow row{room.id, room.name, room.level, room.signedNetArea, {}, {}};
            for (const auto &span : room.boundary)
                row.wallIds.insert(span.wall);
            for (auto &opening : result.openings) {
                if (!row.wallIds.contains(opening.wall))
                    continue;
                const auto &axis = plan.axes.at(opening.wall);
                const bool onBoundary = std::ranges::any_of(room.boundary, [&](const auto &span) {
                    if (span.wall != opening.wall)
                        return false;
                    const auto from = dot(span.from - axis.start, axis.dir);
                    const auto to = dot(span.to - axis.start, axis.dir);
                    const auto [low, high] = std::minmax(from, to);
                    return opening.station - opening.width / 2 >= low - tolerance &&
                           opening.station + opening.width / 2 <= high + tolerance;
                });
                // The cut connects both finished faces. Decide membership by which room spans
                // contain it, including when a carrier belongs to different rooms along its length.
                if (onBoundary) {
                    row.openingIds.insert(opening.id);
                    opening.roomIds.push_back(room.id);
                }
            }
            result.rooms.push_back(std::move(row));
        }
    }

    // Work out relationships before filtering, so they always describe the actual plan.
    applyBindings(result.rooms, request.rooms, ReportBindingKind::Room, result.warnings);
    applyBindings(result.walls, request.walls, ReportBindingKind::Wall, result.warnings);
    applyBindings(result.openings, request.openings, ReportBindingKind::Opening, result.warnings);
    return result;
}

} // namespace

ReportResult runReport(const Document &doc, const ReportRequest &request,
                       const std::set<Id> *selectedBodies, const ReportHooks &hooks) {
    if (!request.counts && !request.areas && !request.volumes && !request.architecture)
        throw std::invalid_argument("A report needs at least one metric");
    if (request.selection && !selectedBodies)
        throw std::invalid_argument("Report selection requires explicit editor state");

    // A tag is in scope when it is a requested tag or lies below one (a folder aggregates).
    const bool filterTags = !request.tags.empty();
    std::set<Id> tagScope;
    for (const auto &[tag, record] : doc.tags())
        for (const auto id : tagChain(doc, tag))
            if (request.tags.contains(id)) {
                tagScope.insert(tag);
                break;
            }

    const Selection persisted;
    // The All row exists even when nothing is in scope, so every report has its totals.
    std::map<GroupKey, CountAccumulator> counts{{allGroup, {}}};
    std::map<std::pair<GroupKey, Id>, double> areas;
    std::map<GroupKey, VolumeAccumulator> volumes;
    std::map<Id, ReportTerrainRow> terrain;
    std::map<std::string, ReportInvalidRow> invalidRows;

    // R101.e1: a set cancel flag stops the run before the next record, so the check runs once per
    // record (ADR 0175 §12). The flag is read with acquire, so a canceller's writes are seen too.
    const auto cancelled = [&] {
        return hooks.cancel && hooks.cancel->load(std::memory_order_acquire);
    };
    // One body record. Each early exit returns, so the progress count below counts every record.
    const auto visit = [&](Id id, const auto &record) {
        const auto &body = *record;
        const auto chain = ancestorsOrSelf(doc, id);

        // Scope (ADR 0175 §1, §2.2). Hidden content is in scope unless `visible` was asked for;
        // the persistent half of Selection::hidden is the whole rule (the session's temporary hide
        // set is not part of it).
        if (request.visibility == ReportVisibility::Visible &&
            persisted.hidden(doc, {id, SelectionKind::Body, 0}))
            return;
        // A record carries its own tag and every ancestor's (inheritedTags, ADR 0175 §1).
        const auto carried = inheritedTags(doc, id);
        if (filterTags && std::none_of(carried.begin(), carried.end(),
                                       [&](Id tag) { return tagScope.contains(tag); }))
            return;
        bool placed = false, matchesDefinition = request.definitions.empty();
        Id outerDefinition = 0;
        for (const auto ancestor : chain)
            if (const auto instance = doc.instances().find(ancestor);
                instance != doc.instances().end()) {
                placed = true;
                outerDefinition = instance->second->definition;
                matchesDefinition |= request.definitions.contains(outerDefinition);
            }
        if (!matchesDefinition)
            return;
        if (request.selection) {
            bool selected = false;
            for (const auto ancestor : chain)
                selected |= selectedBodies->contains(ancestor);
            if (!selected)
                return;
        }

        // The group memberships of this record (ADR 0175 §1 groupBy). A nested placement falls
        // under the outermost definition that owns it; a tag record also falls under each folder.
        const auto instance = doc.instances().find(id);
        const bool isPlacement = instance != doc.instances().end();
        const Id ownDefinition = isPlacement ? instance->second->definition : 0;
        std::vector<GroupKey> groups{allGroup};
        const auto faceMaterial = [&](Id face) { return faceMaterials(body, face).front; };
        switch (request.groupBy) {
        case ReportGroup::None:
            break;
        case ReportGroup::Kind:
            groups.push_back(labelGroup(familyOf(body, placed)));
            break;
        case ReportGroup::Tag: {
            // Each carried tag and each folder above it (a folder aggregates its descendants).
            if (carried.empty())
                groups.push_back(labelGroup("untagged"));
            std::set<Id> keys;
            for (const auto tag : carried)
                for (const auto key : tagChain(doc, tag))
                    keys.insert(key);
            for (const auto key : keys)
                groups.push_back(idGroup(key, nameOf(doc.tags(), key)));
            break;
        }
        case ReportGroup::Material: {
            // One material per record, the front material of its lowest face, so a record's
            // counts and volume are never split across groups (areas are split per face).
            const auto first = body.surface.faces.begin();
            const auto material =
                first == body.surface.faces.end() ? Id{} : faceMaterial(first->first);
            groups.push_back(material ? idGroup(material, nameOf(doc.materials(), material))
                                      : noneGroup);
            break;
        }
        case ReportGroup::Definition:
            groups.push_back(
                placed ? idGroup(outerDefinition, nameOf(doc.definitions(), outerDefinition))
                       : noneGroup);
            break;
        }

        for (const auto &group : groups) {
            auto &count = counts[group];
            ++count.contexts;
            if (isPlacement) {
                ++count.instances;
                count.definitions.insert(ownDefinition);
            }
        }
        if (body.kind == BodyKind::Terrain) {
            auto &row = terrain[id];
            row.terrain = id;
            row.name = body.name;
            ++row.contexts;
        }

        // Areas and terrain tiles (ADR 0175 §2.3, §2.5). Only geometry records have faces.
        if (!body.surface.faces.empty()) {
            const auto world = doc.worldTransform(id);
            double recordArea = 0;
            std::size_t recordTriangles = 0;
            for (const auto &[face, faceRecord] : body.surface.faces) {
                const auto material = faceMaterial(face);
                const auto triangles = body.surface.triangulate(face);
                double faceArea = 0;
                for (const auto &triangle : triangles)
                    faceArea += worldTriangleArea(world, triangle);
                recordArea += faceArea;
                recordTriangles += triangles.size();
                // The materials filter restricts the areas rows only (§1).
                if (!request.areas ||
                    (!request.materials.empty() && !request.materials.contains(material)))
                    continue;
                const auto areaGroups =
                    request.groupBy == ReportGroup::Material
                        ? std::vector<GroupKey>{allGroup,
                                                material ? idGroup(material, nameOf(doc.materials(),
                                                                                    material))
                                                         : noneGroup}
                        : groups;
                for (const auto &group : areaGroups)
                    areas[{group, material}] += faceArea;
            }
            if (body.terrainTile) {
                auto &row = terrain[body.parent];
                row.terrain = body.parent;
                row.name = nameOf(doc.bodies(), body.parent);
                ++row.contexts;
                row.triangles += recordTriangles;
                row.area += recordArea;
            }
        }
        if (body.terrainTile)
            return; // Terrain is not a solid (ADR 0175 §2.5).

        // Volumes and invalid solids (ADR 0175 §2.3, §2.4). Containers (groups, placement roots,
        // terrain containers, reference images) hold no solid of their own and are not listed.
        if (request.volumes && body.kind == BodyKind::Geometry) {
            const auto report = inspectSolid(body.surface, body.topology);
            if (report.status == "solid" && report.volume) {
                const auto known = *report.volume * std::abs(doc.worldTransform(id).determinant());
                for (const auto &group : groups)
                    volumes[group].volume += known;
            } else {
                auto &row = invalidRows[report.status];
                ++row.contexts;
                if (row.bodies.size() < reportInvalidBodyLimit)
                    row.bodies.push_back(id);
                for (const auto &group : groups)
                    ++volumes[group].unvalidated;
            }
        }
    };

    const auto total = doc.bodies().size();
    std::size_t done = 0;
    if (request.counts || request.areas || request.volumes)
        for (const auto &[id, record] : doc.bodies()) {
            if (cancelled())
                throw ReportCancelled();
            visit(id, record);
            if (hooks.progress)
                hooks.progress(++done, total);
        }
    if (cancelled())
        throw ReportCancelled();

    ReportResult result;
    result.documentId = doc.identity();
    result.revision = doc.revision();
    result.request = request;
    result.precision = request.precision.value_or(doc.displayPrecision());
    if (request.counts)
        for (const auto &[group, count] : counts)
            result.counts.push_back(
                {group.key, group.name, count.contexts, count.instances, count.definitions.size()});
    if (request.areas)
        for (const auto &[key, area] : areas)
            result.areas.push_back({key.first.key, key.first.name, key.second, area});
    if (request.volumes) {
        for (const auto &[group, count] : counts)
            volumes.try_emplace(group);
        for (const auto &[group, volume] : volumes)
            result.volumes.push_back({group.key, group.name, volume.volume, volume.unvalidated});
        const auto addInvalid = [&](const std::string &status, const ReportInvalidRow &row) {
            result.invalid.push_back(
                {status, row.contexts, row.bodies, row.contexts > row.bodies.size()});
        };
        for (const auto status : invalidOrder)
            if (const auto found = invalidRows.find(std::string(status));
                found != invalidRows.end())
                addInvalid(found->first, found->second);
        for (const auto &[status, row] : invalidRows)
            if (std::find(invalidOrder.begin(), invalidOrder.end(), status) == invalidOrder.end())
                addInvalid(status, row);
    }
    for (const auto &[id, row] : terrain)
        result.terrain.push_back(row);
    result.sheets = doc.drawingSheets().size();
    result.views = doc.drawingViews().size();
    result.items = doc.drawingItems().size();
    if (request.architecture) {
        result.architecture = reportArchitecture(doc, *request.architecture);
        if (cancelled())
            throw ReportCancelled();
    }
    return result;
}

} // namespace sketchy
