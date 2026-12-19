#include "core/wall_openings.hpp"
#include "core/component_glue.hpp"
#include "core/component_regeneration.hpp"
#include "core/model.hpp"
#include <algorithm>
#include <cmath>

namespace sketchy {
namespace {
constexpr double profileTolerance = 4 * tolerance;

[[noreturn]] void refuse(const char *code, const char *message) {
    throw OpeningError(code, message);
}

const DefinitionPtr &openingDefinition(const Document &doc, Id root) {
    const auto body = doc.bodies().find(root);
    const auto instance = doc.instances().find(root);
    if (body == doc.bodies().end() || body->second->parent ||
        body->second->kind != BodyKind::Group || instance == doc.instances().end() ||
        doc.hostedComponents().attachments.contains(root))
        refuse("HOST_SCOPE", "Wall opening requires an independent, unattached root placement");
    const auto &definition = doc.definitions().at(instance->second->definition);
    if (!definition->glue || !definition->glue->cutsOpening)
        refuse("OPENING_PROFILE", "Wall opening requires a cutting glue profile");
    return definition;
}

// Bind length inputs when the assembly provides them. Fixed window profiles
// can still use in-plane scaling. A door needs at least a driven width.
ComponentOverrides openingOverrides(const Document &doc, Id root, const DefinitionPtr &definition,
                                    ComponentVariantEngine &engine, const WallOpening &opening) {
    ComponentOverrides values;
    const auto update = [&](const char *name, double metres, bool required) {
        if (definition->parameters) {
            const auto compiled = engine.compiled(definition->id);
            const auto entry = compiled->index.find(name);
            if (entry != compiled->index.end()) {
                const auto &param = definition->parameters->parameters.at(entry->second);
                if (param.type == ParameterType::Length && param.mode == ComponentParameterMode::Input) {
                    const auto &overrides = doc.instances().at(root)->overrides;
                    const auto &current = engine.evaluate(definition->id, overrides);
                    const auto desired = quantizeParameterLength(metres);
                    if (std::get<ParameterQuantity>(current.parameters.at(entry->second)).value != desired)
                        values.emplace(name, ParameterQuantity{desired, {1, 0}});
                    return;
                }
            }
        }
        if (required)
            refuse("OPENING_PROFILE", "A wall door requires a width input of type length");
    };
    update("width", opening.width, opening.kind == WallOpeningKind::Door);
    update("height", opening.height, false);
    return values;
}

struct RectangularGlue {
    DrawingPlane centered;
    double width{}, height{};
};

RectangularGlue rectangle(const ResolvedComponentGlue &glue) {
    if (glue.profile.size() != 4)
        refuse("OPENING_PROFILE", "Wall opening requires a four-corner rectangle");
    std::array<Vec3, 4> corners;
    std::ranges::transform(glue.profile, corners.begin(),
                           [&](Vec3 p) { return glue.frame.coordinates(p); });
    const auto [minX, maxX] = std::ranges::minmax_element(corners, {}, &Vec3::x);
    const auto [minY, maxY] = std::ranges::minmax_element(corners, {}, &Vec3::y);
    const double width = maxX->x - minX->x, height = maxY->y - minY->y;
    if (width <= profileTolerance || height <= profileTolerance)
        refuse("OPENING_PROFILE", "Wall opening rectangle must have positive width and height");

    const double midX = (minX->x + maxX->x) / 2, midY = (minY->y + maxY->y) / 2;
    unsigned seen = 0;
    for (const auto p : corners) {
        const bool right = p.x > midX, top = p.y > midY;
        const unsigned bit = 1u << (unsigned(right) + 2u * unsigned(top));
        if ((seen & bit) || std::abs(p.x - (right ? maxX->x : minX->x)) > tolerance ||
            std::abs(p.y - (top ? maxY->y : minY->y)) > tolerance || std::abs(p.z) > tolerance)
            refuse("OPENING_PROFILE", "Glue outline must be a rectangle aligned with its glue axes");
        seen |= bit;
    }
    auto centered = glue.frame;
    centered.origin = glue.frame.point(midX, midY);
    return {centered, width, height};
}

Transform placementPose(const Document &doc, Id root, const WallOpening &opening,
                        const WallPlan &plan, const DefinitionPtr &definition) {
    const auto variant = componentVariantDefinition(*definition, doc.componentVariant(root));
    const auto profile = rectangle(resolveComponentGlue(variant));
    const bool door = opening.kind == WallOpeningKind::Door;
    if (door && (std::abs(profile.width - opening.width) > profileTolerance ||
                 std::abs(profile.height - opening.height) > profileTolerance))
        refuse("OPENING_PROFILE", "The R093 door glue profile must match the opening dimensions");

    const auto &axis = plan.axes.at(opening.wall);
    const auto &quad = plan.quads.at(opening.wall);
    const bool right = opening.side == WallSide::Right;
    const double offset = right ? axis.right : axis.left;
    const auto onSide = [&](size_t corner) {
        return Vec3{dot(quad[corner] - axis.start, axis.dir), offset, 0};
    };
    const auto a = onSide(right ? 0 : 2), b = onSide(right ? 1 : 3);
    const Vec3 up{0, 0, plan.height};
    // The virtual uncut face supplies the finished plane and trimmed limits.
    Surface host;
    const Id face = host.addFace({{a, b, b + up, a + up}});
    Transform toWorld;
    toWorld.m = {axis.dir.x, axis.dir.y, 0, 0, -axis.dir.y, axis.dir.x, 0, 0,
                 0, 0, 1, 0, axis.start.x, axis.start.y, axis.start.z, 1};
    const Vec3 center{opening.station, offset, opening.sill + opening.height / 2};
    const Vec3 scale = door ? Vec3{1, 1, 1}
                            : Vec3{opening.width / profile.width, opening.height / profile.height, 1};
    return componentPlacementOnFace(host, face, toWorld, profile.centered,
                                    {center, {right ? 1. : -1., 0, 0}, 0, scale})
        .world;
}

bool matchesPose(const Transform &a, const Transform &b) {
    for (size_t i = 0; i < a.m.size(); ++i) {
        const double margin = i >= 12 ? profileTolerance
                                      : std::max(1e-10, std::abs(b.m[i]) * 1e-12);
        if (std::abs(a.m[i] - b.m[i]) > margin)
            return false;
    }
    return true;
}

void checkHostScope(const Document &doc, const WallGraph &graph) {
    for (const auto &[wall, record] : graph.walls)
        if (doc.hostedComponents().hosts.contains(wall))
            refuse("HOST_SCOPE", "Graph walls require native wall opening bindings");
}

} // namespace

void validateWallOpenings(const Document &doc, const WallGraph &graph, const WallPlan &plan) {
    checkHostScope(doc, graph);
    ComponentVariantEngine engine(doc.definitions(), &doc.componentVariants());
    for (const auto &[root, opening] : graph.openings) {
        const auto &definition = openingDefinition(doc, root);
        if (!openingOverrides(doc, root, definition, engine, opening).empty())
            refuse("OPENING_PROFILE", "Opening dimensions disagree with placement inputs");
        const auto expected = placementPose(doc, root, opening, plan, definition);
        if (!matchesPose(doc.bodies().at(root)->transform, expected))
            refuse("HOST_ALIGNMENT", "Wall opening placement disagrees with the graph pose");
    }
}

void appendWallOpeningChanges(const Document &doc, const WallGraph &candidate,
                              const WallPlan &plan, Edit &edit, std::optional<Id> deletePlacement) {
    checkHostScope(doc, candidate);
    const auto &before = doc.wallGraph();
    if (deletePlacement &&
        (!before || !before->openings.contains(*deletePlacement) ||
         candidate.openings.contains(*deletePlacement)))
        refuse("HOST_SCOPE", "Can only delete a placement whose wall opening is being removed");

    std::optional<Document> parameterDraft;
    ComponentVariantEngine engine(doc.definitions(), &doc.componentVariants());
    for (const auto &[root, opening] : candidate.openings) {
        const auto &definition = openingDefinition(doc, root);
        const auto overrides = openingOverrides(doc, root, definition, engine, opening);
        if (overrides.empty())
            continue;
        if (!parameterDraft) {
            parameterDraft.emplace(doc.readSnapshot());
            parameterDraft->wallGraph_.reset();
            parameterDraft->nextId_ = std::max(parameterDraft->nextId_, edit.nextIdFloor);
        }
        overrideComponentParameters(*parameterDraft, root, overrides);
    }

    const auto &staged = parameterDraft ? *parameterDraft : doc;
    std::map<Id, BodyPtr> poses;
    for (const auto &[root, opening] : candidate.openings) {
        const auto pose = placementPose(staged, root, opening, plan, openingDefinition(staged, root));
        // Avoid rewriting an unchanged placement for round-off admitted on load.
        // An explicit change to the binding still gets the exact new pose.
        const auto &stored = staged.bodies().at(root)->transform;
        if (pose == stored || (before && before->openings.contains(root) &&
                              before->openings.at(root) == opening && matchesPose(stored, pose)))
            continue;
        auto placed = std::make_shared<Body>(*staged.bodies().at(root));
        placed->transform = pose;
        poses.emplace(root, std::move(placed));
    }

    if (deletePlacement) {
        // Match Document::erase's subtree semantics. The final edit expands any
        // ordinary hosted cleanup against the complete candidate.
        for (const auto &[id, body] : doc.bodies())
            for (Id ancestor = id; ancestor; ancestor = doc.bodies().at(ancestor)->parent)
                if (ancestor == *deletePlacement) {
                    edit.changes.push_back({id, body, nullptr});
                    if (doc.instances().contains(id))
                        edit.instances.push_back({id, doc.instances().at(id), nullptr});
                    break;
                }
    }
    if (parameterDraft) {
        for (const auto &[id, body] : doc.bodies())
            if (!staged.bodies().contains(id))
                edit.changes.push_back({id, body, nullptr});
        for (const auto &[id, body] : staged.bodies()) {
            const auto prior = doc.bodies().find(id);
            const auto previous = prior == doc.bodies().end() ? nullptr : prior->second;
            const auto placed = poses.extract(id);
            const auto &after = placed ? placed.mapped() : body;
            if (previous != after)
                edit.changes.push_back({id, previous, after});
        }
        for (const auto &[id, binding] : doc.instances())
            if (!staged.instances().contains(id))
                edit.instances.push_back({id, binding, nullptr});
        for (const auto &[id, binding] : staged.instances()) {
            const auto prior = doc.instances().find(id);
            const auto previous = prior == doc.instances().end() ? nullptr : prior->second;
            if (previous != binding)
                edit.instances.push_back({id, previous, binding});
        }
        edit.nextIdFloor = std::max(edit.nextIdFloor, staged.nextId());
    }
    for (const auto &[id, body] : poses)
        edit.changes.push_back({id, doc.bodies().at(id), body});

    // Resolve annotation and drawing anchors against the combined wall and placement edit.
    edit.annotationsResolved = false;
    edit.drawingAnchorsResolved = false;
}
} // namespace sketchy
