#include "core/component_records.hpp"
#include "core/component_glue.hpp"
#include "core/component_regeneration.hpp"
#include "core/component_validation.hpp"
#include "core/document_limits.hpp"
#include "core/model.hpp"
#include "core/record_overlay.hpp"
#include <algorithm>
#include <set>
#include <vector>
namespace sketchy {
void appendSceneMetadataChanges(Edit &edit, const Document &before, const Document &after) {
    auto difference = [](const auto &old, const auto &next, auto &changes) {
        std::set<Id> ids;
        for (const auto &[id, record] : old)
            ids.insert(id);
        for (const auto &[id, record] : next)
            ids.insert(id);
        for (auto id : ids) {
            const auto a = old.contains(id) ? old.at(id) : nullptr;
            const auto b = next.contains(id) ? next.at(id) : nullptr;
            if (a != b)
                changes.push_back({id, a, b});
        }
    };
    difference(before.definitions(), after.definitions(), edit.definitions);
    difference(before.instances(), after.instances(), edit.instances);
    difference(before.tags(), after.tags(), edit.tags);
    edit.nextDefinitionFloor = after.nextDefinitionId();
    edit.nextTagFloor = after.nextTagId();
    difference(before.materials(), after.materials(), edit.materials);
    edit.nextMaterialFloor = after.nextMaterialId();
    difference(before.assets(), after.assets(), edit.assets);
    edit.nextAssetFloor = after.nextAssetId();
    difference(before.scenes(), after.scenes(), edit.scenes);
    std::erase_if(edit.scenes, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextSceneFloor = after.nextSceneId();
    // Camera paths and render presets are ordinary model records (ADR 0173 §2, §3, decision 15).
    difference(before.cameraPaths(), after.cameraPaths(), edit.cameraPaths);
    edit.nextCameraPathFloor = after.nextCameraPathId();
    difference(before.renderPresets(), after.renderPresets(), edit.renderPresets);
    edit.nextRenderPresetFloor = after.nextRenderPresetId();
    difference(before.annotations(), after.annotations(), edit.annotations);
    std::erase_if(edit.annotations, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextAnnotationFloor = after.nextAnnotationId();
    edit.annotationsResolved = true;
    difference(before.sections(), after.sections(), edit.sections);
    std::erase_if(edit.sections, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextSectionFloor = after.nextSectionId();
    difference(before.drawingSheets(), after.drawingSheets(), edit.drawingSheets);
    std::erase_if(edit.drawingSheets, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextDrawingSheetFloor = after.nextDrawingSheetId();
    difference(before.drawingViews(), after.drawingViews(), edit.drawingViews);
    std::erase_if(edit.drawingViews, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextDrawingViewFloor = after.nextDrawingViewId();
    difference(before.drawingItems(), after.drawingItems(), edit.drawingItems);
    // The staged edits already rewrote paper anchors through their own lineage.
    edit.drawingAnchorsResolved = true;
    std::erase_if(edit.drawingItems, [](const auto &change) {
        return change.before && change.after && *change.before == *change.after;
    });
    edit.nextDrawingItemFloor = after.nextDrawingItemId();
    edit.nextComponentDriverFloor = after.nextComponentDriverId();
    if (before.activeSections() != after.activeSections())
        edit.activeSections = std::pair{before.activeSections(), after.activeSections()};
    if (before.hostedComponents() != after.hostedComponents())
        edit.hosted = HostedChange{before.hostedRecords(), after.hostedRecords()};
    edit.hostedResolved = true;
    if (before.displayUnits() != after.displayUnits())
        edit.displayUnits = std::pair{before.displayUnits(), after.displayUnits()};
    if (before.displayPrecision() != after.displayPrecision())
        edit.displayPrecision = std::pair{before.displayPrecision(), after.displayPrecision()};
    if (before.solar() != after.solar())
        edit.solar = std::pair{before.solar(), after.solar()};
    if (before.site() != after.site())
        edit.site = std::pair{before.site(), after.site()};
    if (before.wallGraph() != after.wallGraph())
        edit.wallGraph = std::pair{before.wallGraph(), after.wallGraph()};
    edit.nextWallNodeFloor = after.nextWallNodeId();
    if (before.style() != after.style())
        edit.style = std::pair{before.style(), after.style()};
}
namespace {
void add(ComponentSize &a, const ComponentSize &b) {
    // Callers bound every running sum before the next addition, so sums of
    // bounded record counts cannot overflow size_t.
    a.records += b.records;
    a.vertices += b.vertices;
    a.faces += b.faces;
    a.wires += b.wires;
    a.edges += b.edges;
    a.curves += b.curves;
    a.guides += b.guides;
    a.placements += b.placements;
    a.depth = std::max(a.depth, b.depth);
}
void boundedDepth(const ComponentSize &size, const ComponentDefinition &definition) {
    if (size.depth > 128)
        throw std::runtime_error("Component nesting exceeds 128 levels (" +
                                 definitionLimitContext(definition.name, definition.id) + ")");
}
ComponentSize sizeOf(const Body &body) {
    return {1,
            body.surface.vertices.size(),
            body.surface.faces.size(),
            body.surface.wires.size(),
            body.topology.edges.size(),
            body.curves.size(),
            body.guides.size(),
            1,
            0};
}
void rootState(Body &body, const Body &placement) {
    body.id = placement.id;
    body.parent = placement.parent;
    body.transform = placement.transform;
    body.name = placement.name;
    body.properties = placement.properties;
    body.hidden = placement.hidden;
    body.locked = placement.locked;
    body.tag = placement.tag;
}
} // namespace
LimitCounts limitCounts(const ComponentSize &size) {
    return {size.placements, size.records, size.vertices, size.faces,
            size.wires,      size.edges,   size.curves,   size.guides};
}
ComponentGeometry componentGeometry(const ComponentDefinitions &definitions) {
    ComponentGeometry result;
    for (const auto &[id, definition] : definitions) {
        auto &direct = result.direct[id];
        direct.placements = 1;
        for (const auto &[member, body] : definition->members) {
            const auto size = sizeOf(*body);
            add(result.stored, size);
            if (!definition->references.contains(member))
                add(direct, size);
        }
    }
    return result;
}
bool matchesComponentProjection(const Body &expected, const Body &actual) {
    // Scene allocator floors can exceed the canonical floor after undo. They
    // never license a geometry identity mismatch or a lower allocator floor.
    if (actual.surface.nextId < expected.surface.nextId ||
        actual.topology.nextId < expected.topology.nextId)
        return false;
    auto comparable = actual;
    comparable.surface.nextId = expected.surface.nextId;
    comparable.topology.nextId = expected.topology.nextId;
    return comparable == expected;
}
namespace {
void checkDefinitionLimits(const ComponentSize &size, LimitClass limit, std::string_view operation,
                           const ComponentDefinition &definition, Id id) {
    const auto counts = limitCounts(size);
    if (!exceededLimit(counts, limit).empty())
        checkLimits(counts, limit, operation,
                    definitionLimitContext(definition.name, id));
}
// The checks one definition needs. `geometry` is false for a definition the edit does not change:
// it was validated when it was stored, so only its cheap checks run (identity, sizes, and nested
// references, which may name a definition the edit erased).
void checkDefinitionRecords(const ComponentDefinitions &definitions, const std::set<Id> *changed,
                            Id nextDefinitionId, const TagRecords &tags, Id nextTagId,
                            const MaterialRecords &materials, Id nextMaterialId,
                            const AssetRecords &assets, Id nextAssetId) {
    if (!nextDefinitionId || definitions.size() > componentDefinitionCountLimit)
        throw std::runtime_error("Invalid component definition allocator or count");
    ComponentSize stored;
    for (const auto &[id, definition] : definitions) {
        if (!definition || id != definition->id || !id || id >= nextDefinitionId ||
            definition->name.size() > 1024 || !definition->members.contains(definition->root))
            throw std::runtime_error("Invalid component definition identity or root");
        const auto &root = definition->members.at(definition->root);
        if (!root || root->kind != BodyKind::Group || root->parent ||
            root->transform != Transform{} || root->hidden || root->locked || root->tag ||
            definition->references.contains(definition->root))
            throw std::runtime_error("Component definition root must be an unplaced group");
        if (!root->surface.vertices.empty() || !root->surface.faces.empty() ||
            !root->surface.wires.empty() || !root->curves.empty() || !root->guides.empty())
            throw std::runtime_error(
                "Component root is a placement frame; geometry belongs to members");
        // The definition's own members, against the component definition limits (R110, 1.7.0).
        // An edit replaces the whole record, so this bounds the undo charge of any edit to it.
        // Checked before restoring the members, so the definition is named. Every path that
        // stores a definition reaches this check: apply, restore, load, and the component
        // publish, which create, edit, make unique, replace and explode use.
        ComponentSize own;
        for (const auto &[member, body] : definition->members)
            add(own, sizeOf(*body));
        checkDefinitionLimits(own, LimitClass::ComponentDefinition, "Component definition",
                              *definition, id);
        // Definition members count once toward the unique geometry limits.
        add(stored, own);
        checkDefinitionLimits(stored, LimitClass::UniqueGeometry, "Component definition",
                              *definition, id);
        if (!changed || changed->contains(id)) {
            // Reuse authoritative geometry, topology, curve, guide, hierarchy and
            // world-bound validation instead of accepting a looser prototype format.
            Document canonical;
            canonical.restore("00000000000000000000000000000000", definition->nextMemberId,
                              definition->members, 0, {}, {}, 1, tags, nextTagId, materials,
                              nextMaterialId, assets, nextAssetId);
            if (definition->glue)
                (void)resolveComponentGlue(*definition);
            for (const auto &[member, body] : definition->members) {
                if (canonical.bodies().at(member)->topology != body->topology)
                    throw std::runtime_error(
                        "Component prototype requires explicit valid topology");
                auto ancestor = member;
                size_t depth = 1;
                while (ancestor != definition->root) {
                    ancestor = definition->members.at(ancestor)->parent;
                    if (!ancestor || ++depth > 128)
                        throw std::runtime_error("Component members must descend from one root");
                }
                if (definition->references.contains(body->parent))
                    throw std::runtime_error("Nested component reference must be a leaf node");
            }
        }
        for (const auto &[member, target] : definition->references) {
            if (!definition->members.contains(member) || !definitions.contains(target))
                throw std::runtime_error("Dangling nested component reference");
            const auto &body = *definition->members.at(member);
            if (body.kind != BodyKind::Group || !body.surface.vertices.empty() ||
                !body.guides.empty() || !body.curves.empty())
                throw std::runtime_error(
                    "Nested component reference cannot own independent geometry");
        }
    }
}

// The changed definitions and every definition that reaches one through placements.
std::set<Id> placersOf(const ComponentDefinitions &definitions, const std::set<Id> &changed) {
    std::map<Id, std::vector<Id>> placedBy;
    for (const auto &[id, definition] : definitions)
        for (const auto &[member, target] : definition->references)
            placedBy[target].push_back(id);
    std::set<Id> affected(changed.begin(), changed.end());
    std::vector<Id> pending(changed.begin(), changed.end());
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        const auto found = placedBy.find(id);
        if (found == placedBy.end())
            continue;
        for (auto parent : found->second)
            if (affected.insert(parent).second)
                pending.push_back(parent);
    }
    return affected;
}
} // namespace

std::map<Id, ComponentSize> componentExpansionSizes(const ComponentDefinitions &definitions,
                                                    const std::set<Id> &roots) {
    std::map<Id, ComponentSize> sizes;
    std::set<Id> visiting;
    auto visit = [&](auto &&self, Id id) -> ComponentSize {
        if (sizes.contains(id))
            return sizes.at(id);
        if (visiting.size() >= 128 || !visiting.insert(id).second)
            throw std::runtime_error("Cyclic or excessively deep component reference graph");
        ComponentSize total;
        const auto &definition = *definitions.at(id);
        for (const auto &[member, body] : definition.members) {
            size_t depth = 1;
            for (auto parent = body->parent; parent; parent = definition.members.at(parent)->parent)
                ++depth;
            auto size = sizeOf(*body);
            if (definition.references.contains(member)) {
                size = self(self, definition.references.at(member));
                size.depth += depth - 1;
            } else
                size.depth = depth;
            add(total, size);
            boundedDepth(total, definition);
            checkDefinitionLimits(total, LimitClass::Placement, "Component expansion", definition,
                                  id);
        }
        total.placements += 1;
        checkDefinitionLimits(total, LimitClass::Placement, "Component expansion", definition, id);
        visiting.erase(id);
        sizes[id] = total;
        return total;
    };
    for (auto id : roots)
        if (definitions.contains(id))
            visit(visit, id);
    return sizes;
}

std::map<Id, ComponentSize>
validateComponentDefinitions(const ComponentDefinitions &definitions, Id nextDefinitionId,
                             const TagRecords &tags, Id nextTagId, const MaterialRecords &materials,
                             Id nextMaterialId, const AssetRecords &assets, Id nextAssetId) {
    checkDefinitionRecords(definitions, nullptr, nextDefinitionId, tags, nextTagId, materials,
                           nextMaterialId, assets, nextAssetId);
    std::set<Id> all;
    for (const auto &[id, definition] : definitions)
        all.insert(id);
    return componentExpansionSizes(definitions, all);
}

void validateComponentDefinitionChanges(const ComponentDefinitions &definitions,
                                        const std::set<Id> &changed, Id nextDefinitionId,
                                        const TagRecords &tags, Id nextTagId,
                                        const MaterialRecords &materials, Id nextMaterialId,
                                        const AssetRecords &assets, Id nextAssetId) {
    checkDefinitionRecords(definitions, &changed, nextDefinitionId, tags, nextTagId, materials,
                           nextMaterialId, assets, nextAssetId);
    (void)componentExpansionSizes(definitions, placersOf(definitions, changed));
}

namespace {
// Validate one binding against its definition. Scene and Instances need only
// contains/at, so the same checks serve whole-map and overlay candidates.
// A parametric placement projects its variant (ADR 0165 §1): the binding names the
// variant's members and every resolved record matches the variant's member.
template <class Scene, class Instances>
void validateInstance(const ComponentDefinitions &definitions, const Instances &instances,
                      const Scene &scene, const Document *baseline, Id root,
                      const InstancePtr &instance, std::set<Id> &owned,
                      const ComponentVariantIndex &variants) {
    if (!instance || !definitions.contains(instance->definition) || !scene.contains(root))
        throw std::runtime_error("Dangling component instance");
    const auto &definition = *definitions.at(instance->definition);
    const auto shown = variants.placements.find(root);
    const VariantPtr variant = shown == variants.placements.end() ? nullptr : shown->second;
    if (variant && variant->definition != instance->definition)
        throw std::runtime_error("Component variant names another definition");
    const auto &members = variant ? variant->members : definition.members;
    const auto &references = variant ? variant->references : definition.references;
    if (instance->members.size() != members.size() ||
        !instance->members.contains(definition.root) ||
        instance->members.at(definition.root) != root || scene.at(root)->kind != BodyKind::Group)
        throw std::runtime_error("Invalid component instance root or member map");
    const bool unchangedLeaf = baseline && references.empty() &&
                               baseline->instances().contains(root) &&
                               baseline->instances().at(root) == instance &&
                               baseline->definitions().contains(instance->definition) &&
                               baseline->definitions().at(instance->definition) ==
                                   definitions.at(instance->definition) &&
                               baseline->componentVariant(root) == variant;
    std::set<Id> unique;
    for (const auto &[member, target] : instance->members) {
        if (!members.contains(member) || !scene.contains(target) ||
            !unique.insert(target).second)
            throw std::runtime_error("Invalid or duplicated component member binding");
        if (member != definition.root) {
            if (!owned.insert(target).second)
                throw std::runtime_error("Scene record belongs to multiple component members");
            if (references.contains(member)) {
                const auto nested = references.at(member);
                if (!instances.contains(target) || instances.at(target)->definition != nested)
                    throw std::runtime_error("Missing nested component instance binding");
            } else if (instances.contains(target))
                throw std::runtime_error("Unreferenced nested component instance");
        }
        // Ownership/binding checks still run across the entire candidate.
        // Only the expensive canonical-body comparison can be reused.
        if (unchangedLeaf && baseline->bodies().contains(target) &&
            baseline->bodies().at(target) == scene.at(target))
            continue;
        auto expected = *members.at(member);
        const auto &actual = *scene.at(target);
        if (member == definition.root)
            rootState(expected, actual);
        else {
            expected.id = target;
            expected.parent = instance->members.at(expected.parent);
            if (references.contains(member)) {
                const auto nested = references.at(member);
                auto geometry = *definitions.at(nested)->members.at(definitions.at(nested)->root);
                rootState(geometry, expected);
                expected = std::move(geometry);
            }
        }
        if (!matchesComponentProjection(expected, actual))
            throw std::runtime_error("Resolved component member disagrees with its definition");
    }
}
void validateInstances(const ComponentDefinitions &definitions, const ComponentInstances &instances,
                       const std::map<Id, BodyPtr> &scene, const Document *baseline,
                       const ComponentVariantIndex &variants) {
    // Defensive bound; Document reports the D06 placement diagnostic first.
    if (instances.size() > DocumentLimits::materialized.placements)
        throw std::runtime_error("Too many component instances");
    std::set<Id> owned;
    for (const auto &[root, instance] : instances)
        validateInstance(definitions, instances, scene, baseline, root, instance, owned, variants);
    for (const auto &[id, body] : scene)
        if ((owned.contains(body->parent) || instances.contains(body->parent)) &&
            !owned.contains(id))
            throw std::runtime_error("Unbound geometry inside a component instance");
}
} // namespace
bool componentBound(const Document &doc, Id id) {
    if (!id || !doc.bodies().contains(id))
        return false;
    return doc.instances().contains(id) || componentMemberBound(doc, id);
}
bool componentMemberBound(const Document &doc, Id id) {
    if (!id || !doc.bodies().contains(id))
        return false;
    // Every member target descends from its owning instance root, so only the
    // bounded ancestor chain can own this record.
    size_t depth = 0;
    for (Id ancestor = doc.bodies().at(id)->parent; ancestor && ++depth <= 128;) {
        const auto found = doc.bodies().find(ancestor);
        if (found == doc.bodies().end())
            return false;
        if (const auto instance = doc.instances().find(ancestor);
            instance != doc.instances().end())
            for (const auto &[member, target] : instance->second->members)
                if (target == id)
                    return true;
        ancestor = found->second->parent;
    }
    return false;
}
void collectPlacementDescendants(const ComponentInstances &instances, Id root,
                                 std::set<Id> &descendants) {
    // Only reference members target nested placement roots, and their bindings
    // own the rest of the nested placement.
    for (const auto &[member, target] : instances.at(root)->members)
        if (target != root && descendants.insert(target).second && instances.contains(target))
            collectPlacementDescendants(instances, target, descendants);
}
void validateComponentInstanceInsertions(const ComponentDefinitions &definitions,
                                         const ComponentInstances &added,
                                         const std::set<Id> &changedRoots,
                                         const std::map<Id, BodyPtr> &changedBodies,
                                         const Document &baseline,
                                         const ComponentVariantIndex &variants) {
    if (baseline.instances().size() + added.size() > DocumentLimits::materialized.placements)
        throw std::runtime_error("Too many component instances");
    const RecordOverlay<BodyPtr> scene{baseline.bodies(), changedBodies};
    const RecordOverlay<InstancePtr> instances{baseline.instances(), added};
    // Unchanged bindings over unchanged records stay valid. A changed root keeps
    // its binding, so only its own instance can fail; check in root ID order.
    std::map<Id, InstancePtr> checked(added.begin(), added.end());
    for (auto root : changedRoots)
        checked.emplace(root, baseline.instances().at(root));
    std::set<Id> owned, roots;
    for (const auto &[root, instance] : checked) {
        validateInstance(definitions, instances, scene, &baseline, root, instance, owned,
                         variants);
        roots.insert(root);
    }
    // Unchanged records keep their parent and ownership. Inserted bindings own
    // only inserted records, so only changed records can become unbound children.
    for (const auto &[id, body] : changedBodies) {
        if (!body)
            continue;
        const auto parent = body->parent;
        const bool boundParent =
            owned.contains(parent) || roots.contains(parent) || componentBound(baseline, parent);
        if (boundParent && !owned.contains(id))
            throw std::runtime_error("Unbound geometry inside a component instance");
    }
}
void validateComponentInstances(const ComponentDefinitions &definitions,
                                const ComponentInstances &instances,
                                const std::map<Id, BodyPtr> &scene) {
    validateInstances(definitions, instances, scene, nullptr,
                      *computeComponentVariants(definitions, instances));
}
void validateComponentInstances(const ComponentDefinitions &definitions,
                                const ComponentInstances &instances,
                                const std::map<Id, BodyPtr> &scene,
                                const ComponentVariantIndex &variants) {
    validateInstances(definitions, instances, scene, nullptr, variants);
}
void validateComponentInstanceEdits(const ComponentDefinitions &definitions,
                                    const ComponentInstances &instances,
                                    const std::map<Id, BodyPtr> &scene, const Document &baseline,
                                    const ComponentVariantIndex &variants) {
    validateInstances(definitions, instances, scene, &baseline, variants);
}
} // namespace sketchy
