#include "core/unused.hpp"
#include "core/components.hpp"
#include "core/material_records.hpp"
#include "core/reference_image.hpp"
#include <set>
#include <stdexcept>
namespace sketchy {
namespace {
// Each of these names an asset that validation refuses to drop, so the purge keeps it.
void addAssetReference(std::set<Id> &assets, const Body &body) {
    if (body.referenceImage && body.referenceImage->asset)
        assets.insert(body.referenceImage->asset);
}
void addEdgeStrokeReference(std::set<Id> &assets, const ModelStyle &style) {
    if (style.edgeStroke && style.edgeStroke->texture)
        assets.insert(style.edgeStroke->texture);
}
} // namespace
PurgeReport findUnusedRecords(const Document &doc, const PurgeOptions &options) {
    PurgeReport report;
    // Definitions. unreferencedDefinitions is the rule that group.explode and make-unique apply,
    // here to every definition: a placed, library-assembly or still-nested definition stays.
    const auto &definitions = doc.definitions();
    std::set<Id> dropped;
    if (options.definitions) {
        std::set<Id> placed, candidates;
        for (const auto &[root, instance] : doc.instances())
            placed.insert(instance->definition);
        for (const auto &[id, definition] : definitions)
            candidates.insert(id);
        dropped = unreferencedDefinitions(definitions, placed, candidates);
    }
    for (const auto id : dropped) {
        const auto definition = definitions.at(id);
        PurgedDefinition item{id, definition->name, 0};
        for (const auto &[member, body] : definition->members)
            item.uniqueVertices += body->surface.vertices.size();
        report.uniqueVerticesFreed += item.uniqueVertices;
        report.definitions.push_back(item);
    }
    // Materials. A body names a material through its sides, its face overrides or its terrain paint
    // (addMaterialReferences), so a material no remaining body or definition member names is unused.
    std::set<Id> removedMaterials;
    if (options.materials) {
        std::set<Id> inUse;
        for (const auto &[root, body] : doc.bodies())
            addMaterialReferences(*body, inUse);
        for (const auto &[id, definition] : definitions)
            if (!dropped.contains(id))
                for (const auto &[member, body] : definition->members)
                    addMaterialReferences(*body, inUse);
        for (const auto &[id, material] : doc.materials())
            if (!inUse.contains(id)) {
                report.materials.push_back({id, material->name});
                removedMaterials.insert(id);
            }
    }
    if (!options.assets)
        return report;
    // Assets. The Clean files rule keeps an asset that a remaining material names. A reference
    // image and an edge stroke texture also name assets, and validation refuses to drop those, so
    // the purge keeps them too.
    std::set<Id> kept;
    for (const auto &[id, material] : doc.materials())
        if (!removedMaterials.contains(id) && material->asset)
            kept.insert(material->asset);
    for (const auto &[root, body] : doc.bodies())
        addAssetReference(kept, *body);
    for (const auto &[id, definition] : definitions)
        if (!dropped.contains(id))
            for (const auto &[member, body] : definition->members)
                addAssetReference(kept, *body);
    addEdgeStrokeReference(kept, doc.style());
    for (const auto &[id, scene] : doc.scenes())
        if (scene->snapshot.style)
            addEdgeStrokeReference(kept, *scene->snapshot.style);
    for (const auto &[id, asset] : doc.assets())
        if (!kept.contains(id))
            report.assets.push_back({id, asset->name});
    return report;
}
PurgeReport purgeUnused(Document &doc, const PurgeOptions &options) {
    if (doc.componentDraft())
        throw std::runtime_error("Remove unused records in the document, not in a component edit");
    auto report = findUnusedRecords(doc, options);
    if (options.dryRun ||
        (report.definitions.empty() && report.materials.empty() && report.assets.empty()))
        return report;
    Edit edit{"Remove unused definitions, materials and assets", {}};
    for (const auto &item : report.definitions)
        edit.definitions.push_back({item.id, doc.definitions().at(item.id), nullptr});
    for (const auto &item : report.materials)
        edit.materials.push_back({item.id, doc.materials().at(item.id), nullptr});
    for (const auto &item : report.assets)
        edit.assets.push_back({item.id, doc.assets().at(item.id), nullptr});
    report.changes = doc.apply(std::move(edit), doc.revision());
    return report;
}
} // namespace sketchy
