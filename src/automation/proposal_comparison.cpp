#include "automation/proposal_comparison.hpp"

#include "automation/inspection.hpp"
#include "core/entity_measure.hpp"
#include "io/preview_projection.hpp"

#include <QJsonDocument>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <ranges>
#include <stdexcept>
#include <string_view>

namespace sketchy {
namespace {
constexpr std::size_t measurementWorkLimit = 100000;
constexpr qsizetype comparisonByteLimit = 256 * 1024;

QString number(std::uint64_t value) { return QString::number(value); }
QJsonArray point(Vec3 p) { return {p.x, p.y, p.z}; }

QString modelText(std::string_view text) { return QString::fromStdString(boundedName(text)); }

void checkDocument(const Document &live, const Document &proposed) {
    if (live.identity() != proposed.identity() || !live.owns(proposed.saveStamp()))
        throw InspectionError("WRONG_DOCUMENT", "Use snapshots from the same document session.");
}

template <class Records> auto lookup(const Records &records, Id id) {
    const auto found = records.find(id);
    return found == records.end() ? nullptr : found->second.get();
}

template <class T> bool equal(const T *before, const T *after) {
    return before == after || (before && after && *before == *after);
}

template <class Records, class Visit>
void joined(const Records &before, const Records &after, Visit visit) {
    auto a = before.begin(), b = after.begin();
    while (a != before.end() || b != after.end()) {
        if (b == after.end() || (a != before.end() && a->first < b->first)) {
            visit(a->first, &a->second, nullptr);
            ++a;
        } else if (a == before.end() || b->first < a->first) {
            visit(b->first, nullptr, &b->second);
            ++b;
        } else {
            visit(a->first, &a->second, &b->second);
            ++a;
            ++b;
        }
    }
}

const std::string *textProperty(const Body &body, const char *key) {
    const auto found = body.properties.find(key);
    return found == body.properties.end() ? nullptr : std::get_if<std::string>(&found->second);
}

Id recipeId(const Body &body, const char *key) {
    const auto *value = textProperty(body, key);
    if (!value)
        return 0;
    const auto text = QString::fromStdString(*value);
    const auto id = text.toULongLong();
    return number(id) == text ? id : 0;
}

QString role(const Body &body) {
    for (const auto *key : {"role", "recipe.role", "recipe.kind"})
        if (const auto *value = textProperty(body, key); value && !value->empty())
            return modelText(*value);
    return {};
}

struct PhysicalState {
    Transform world;
    Id placement{};
    bool hidden{};
};

struct Snapshot {
    explicit Snapshot(const Document &document) : doc(document) {}

    const Document &doc;
    std::map<Id, std::vector<const Body *>> children;
    std::map<Id, PhysicalState> states;
    std::map<Id, int> definitionUses;

    void index() {
        for (const auto &[id, body] : doc.bodies())
            children[body->parent].push_back(body.get());
        for (const auto &[id, binding] : doc.instances())
            ++definitionUses[binding->definition];
    }

    const PhysicalState &state(Id id) {
        if (const auto found = states.find(id); found != states.end())
            return found->second;
        auto it = states.try_emplace(id).first;
        if (id) {
            const auto &body = *doc.bodies().at(id);
            const auto &parent = state(body.parent);
            it->second = {parent.world * body.transform,
                          doc.instances().contains(id) ? id : parent.placement,
                          parent.hidden || body.hidden || !tagVisible(doc.tags(), body.tag)};
        }
        return it->second;
    }
};

struct Bounds {
    std::optional<EntityBounds> bounds;
    void include(Vec3 p) {
        if (!bounds) {
            bounds = EntityBounds{p, p};
            return;
        }
        auto &[low, high] = *bounds;
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
};

struct Dimensions {
    Bounds world{}, local{};
    std::size_t remaining = measurementWorkLimit;
    bool limited{};
    bool unavailable{};

    bool consume(std::size_t cost) {
        if (cost > remaining) {
            limited = true;
            return false;
        }
        remaining -= cost;
        return true;
    }

    bool include(const Body &body, const Transform &worldFrame, const Transform &localFrame) {
        if (!consume(1 + body.surface.vertices.size() + (body.referenceImage ? 4 : 0)))
            return false;
        auto add = [&](Vec3 p) {
            world.include(worldFrame.point(p));
            local.include(localFrame.point(p));
        };
        for (const auto &[id, p] : body.surface.vertices)
            add(p);
        if (body.referenceImage)
            for (const auto p : referenceImageCorners(*body.referenceImage, {}))
                add(p);
        return true;
    }
};

void warn(QJsonObject &side, const char *warning) {
    auto warnings = side.value("warnings").toArray();
    warnings.append(QString::fromLatin1(warning));
    side["warnings"] = warnings;
}

void addDimensions(QJsonObject &side, const Dimensions &dimensions, bool definition = false) {
    if (dimensions.limited) {
        warn(side, "measurement_limit");
    } else if (dimensions.unavailable) {
        warn(side, "measurement_unavailable");
    } else if (dimensions.local.bounds) {
        QJsonObject result{{"local", point(dimensions.local.bounds->dimensions())}};
        if (!definition)
            result["world"] = point(dimensions.world.bounds->dimensions());
        side["dimensions"] = result;
    } else {
        warn(side, "no_finite_geometry");
    }
}

Dimensions measureBody(Snapshot &snapshot, Id id) try {
    Dimensions result;
    const auto inverse = snapshot.state(id).world.inverse();
    const auto visit = [&](auto &self, const Body &body) -> void {
        const auto &world = snapshot.state(body.id).world;
        if (!result.include(body, world, inverse * world))
            return;
        if (const auto children = snapshot.children.find(body.id);
            children != snapshot.children.end())
            for (const auto *child : children->second) {
                if (result.limited)
                    break;
                self(self, *child);
            }
    };
    visit(visit, *snapshot.doc.bodies().at(id));
    return result;
} catch (const std::runtime_error &) {
    return {.unavailable = true};
}

Dimensions measureDefinition(const Document &doc, const ComponentDefinition &definition) try {
    Dimensions result;
    const auto expand = [&](auto &self, const ComponentDefinition &record,
                            const Transform &frame) -> void {
        if (record.members.size() > result.remaining) {
            result.limited = true;
            return;
        }
        std::map<Id, Transform> transforms{{record.root, frame}};
        const auto world = [&](auto &parent, Id id) -> const Transform & {
            if (const auto found = transforms.find(id); found != transforms.end())
                return found->second;
            const auto &member = *record.members.at(id);
            auto transform = parent(parent, member.parent) * member.transform;
            return transforms.emplace(id, transform).first->second;
        };
        for (const auto &[id, member] : record.members) {
            if (result.limited)
                break;
            const auto &transform = world(world, id);
            if (const auto reference = record.references.find(id);
                reference != record.references.end()) {
                if (result.consume(1))
                    self(self, *doc.definitions().at(reference->second), transform);
            } else {
                result.include(*member, transform, transform);
            }
        }
    };
    expand(expand, definition, {});
    return result;
} catch (const std::runtime_error &) {
    return {.unavailable = true};
}

QJsonObject bodySide(Snapshot &snapshot, Id id, bool measure) {
    const auto &body = *snapshot.doc.bodies().at(id);
    const auto &state = snapshot.state(id);
    QJsonObject side{{"name", modelText(body.name)}, {"parentId", number(body.parent)},
                     {"hidden", state.hidden}, {"explicitlyHidden", body.hidden}};
    if (const auto semanticRole = role(body); !semanticRole.isEmpty())
        side["role"] = semanticRole;
    if (state.placement) {
        const auto definition = snapshot.doc.instances().at(state.placement)->definition;
        side["instanceId"] = number(state.placement);
        side["definitionId"] = number(definition);
        side["definitionName"] = modelText(snapshot.doc.definitions().at(definition)->name);
    }
    if (state.hidden)
        warn(side, "hidden_geometry");
    if (measure)
        addDimensions(side, measureBody(snapshot, id));
    return side;
}

QJsonObject definitionSide(Snapshot &snapshot, const ComponentDefinition &definition) {
    const auto &root = *definition.members.at(definition.root);
    QJsonObject side{{"name", modelText(definition.name)}, {"hidden", root.hidden},
                     {"placementCount", snapshot.definitionUses[definition.id]}};
    if (const auto semanticRole = role(root); !semanticRole.isEmpty())
        side["role"] = semanticRole;
    if (root.hidden)
        warn(side, "hidden_geometry");
    addDimensions(side, measureDefinition(snapshot.doc, definition), true);
    return side;
}

struct Opening {
    Id host{}, face{};
    Transform axes;
    std::vector<Vec3> corners;
    bool operator==(const Opening &) const = default;
};

Opening bakedOpening(const Body &wall, const Body &window) {
    Opening opening{wall.id, 0, {}, {}};
    Vec3 anchor;
    try {
        anchor = (wall.transform.inverse() * window.transform).point({});
    } catch (const std::runtime_error &) {
        return opening;
    }
    // Authored rooms have two rectangular holes on the local y=0 face. Locate
    // the opening by the placement's centre and sill, then measure wall vertices.
    // This also covers authored rooms saved before the hosted records existed.
    std::size_t remaining = measurementWorkLimit;
    for (const auto &[id, face] : wall.surface.faces) {
        if (1 + face.loops.size() > remaining)
            return {wall.id, 0, {}, {}};
        remaining -= 1 + face.loops.size();
        for (const auto &loop : face.loops | std::views::drop(1)) {
            if (loop.size() != 4)
                continue;
            std::vector<Vec3> corners;
            Bounds bounds;
            for (auto vertex : loop) {
                const auto p = wall.surface.vertices.at(vertex);
                bounds.include(p);
                corners.push_back(p);
            }
            const auto &[low, high] = *bounds.bounds;
            if (std::abs(low.y - anchor.y) > tolerance ||
                std::abs(high.y - anchor.y) > tolerance ||
                std::abs((low.x + high.x) / 2 - anchor.x) > tolerance ||
                std::abs(low.z - anchor.z) > tolerance || high.z <= low.z || high.x <= low.x)
                continue;
            if (opening.face)
                return {wall.id, 0, {}, {}};
            opening.face = id;
            opening.corners = std::move(corners);
            opening.axes = Transform::rotation({1, 0, 0}, std::numbers::pi / 2);
        }
    }
    return opening;
}

std::map<Id, Opening> openings(const Document &doc) {
    std::map<Id, Opening> result;
    const auto &hosted = doc.hostedComponents();
    for (const auto &[id, host] : hosted.hosts) {
        for (const auto &[owner, record] : host->openings) {
            Opening opening{id, record.profile.face, hosted.attachments.at(owner)->frame, {}};
            for (const auto &corner : record.profile.corners)
                opening.corners.push_back(corner.point);
            result.emplace(owner, std::move(opening));
        }
    }
    for (const auto &[id, binding] : doc.instances()) {
        const auto &window = *doc.bodies().at(id);
        const auto *kind = textProperty(window, "recipe.kind");
        if (!kind || *kind != "window" || hosted.attachments.contains(id))
            continue;
        const auto *wall = lookup(doc.bodies(), recipeId(window, "recipe.wall"));
        const auto *room = lookup(doc.bodies(), recipeId(window, "recipe.room"));
        if (!wall || !room || window.parent != room->id || wall->parent != room->id ||
            recipeId(*room, "recipe.wall") != wall->id ||
            (recipeId(*wall, "recipe.window.0") != id &&
             recipeId(*wall, "recipe.window.1") != id))
            continue;
        result.emplace(id, bakedOpening(*wall, window));
    }
    return result;
}

QJsonObject openingSide(Snapshot &snapshot, Id id, const Opening &opening) {
    auto side = bodySide(snapshot, id, false);
    side["role"] = "opening";
    side["hostId"] = number(opening.host);
    const bool hostHidden = snapshot.state(opening.host).hidden;
    side["hostHidden"] = hostHidden;
    if (hostHidden)
        warn(side, "hidden_host");
    if (opening.corners.empty()) {
        warn(side, "opening_geometry_unavailable");
        return side;
    }
    side["faceId"] = number(opening.face);
    try {
        const auto &hostWorld = snapshot.state(opening.host).world;
        const auto axesWorld = hostWorld * opening.axes;
        const auto x = normalized(axesWorld.vector({1, 0, 0}));
        const auto y = normalized(axesWorld.vector({0, 1, 0}));
        Bounds world, plane;
        const auto origin = axesWorld.point({});
        for (const auto p : opening.corners) {
            const auto position = hostWorld.point(p);
            world.include(position);
            plane.include({dot(position - origin, x), dot(position - origin, y), 0});
        }
        const auto dimensions = plane.bounds->dimensions();
        if (std::abs(dot(x, y)) > tolerance)
            warn(side, "skewed_opening_axes");
        side["dimensions"] = QJsonObject{{"width", dimensions.x}, {"height", dimensions.y},
                                          {"world", point(world.bounds->dimensions())}};
    } catch (const std::runtime_error &) {
        warn(side, "opening_geometry_unavailable");
    }
    return side;
}

template <class Record> QJsonValue namedSide(const Record *record) {
    if (!record)
        return QJsonValue();
    QJsonObject side;
    if constexpr (requires { record->name; })
        side["name"] = modelText(record->name);
    return side;
}

struct Page {
    int offset, limit;
    int total{};
    QJsonArray rows;

    template <class Sides>
    void add(const char *kind, Id id, const char *change, const char *scope, Sides sides) {
        const int index = total++;
        if (index < offset || rows.size() >= limit)
            return;
        const auto [before, after] = sides();
        rows.append(QJsonObject{{"kind", QString::fromLatin1(kind)}, {"id", number(id)},
                                {"change", QString::fromLatin1(change)},
                                {"scope", QString::fromLatin1(scope)},
                                {"before", before}, {"after", after}});
    }

    template <class Records>
    void named(const char *kind, const Records &a, const Records &b, bool compareValues = false) {
        using Ptr = typename Records::mapped_type;
        joined(a, b, [&](Id id, const Ptr *before, const Ptr *after) {
            const auto *old = before ? before->get() : nullptr;
            const auto *next = after ? after->get() : nullptr;
            if (old == next || (compareValues && equal(old, next)))
                return;
            add(kind, id, action(old, next), "document",
                [&] { return std::pair{namedSide(old), namedSide(next)}; });
        });
    }

    template <class T> void setting(const char *kind, const T &before, const T &after) {
        if (before != after)
            add(kind, 0, "updated", "document",
                [] { return std::pair{QJsonObject{}, QJsonObject{}}; });
    }

    static const char *action(const void *a, const void *b) {
        return !a ? "created" : !b ? "removed" : "updated";
    }
};

template <class Render> QJsonValue sideIf(bool exists, Render render) {
    return exists ? QJsonValue(render()) : QJsonValue();
}

bool differentBody(Snapshot &before, Snapshot &after, Id id, const BodyPtr *a, const BodyPtr *b) {
    if (!a || !b || !equal(a->get(), b->get()))
        return true;
    const auto &old = before.state(id), &next = after.state(id);
    return old.world != next.world || old.hidden != next.hidden;
}

void markAffectedPlacements(Snapshot &snapshot, Id id, std::set<Id> &affected) {
    for (auto root = snapshot.state(id).placement; root;
         root = snapshot.state(snapshot.doc.bodies().at(root)->parent).placement)
        affected.insert(root);
}

std::set<Id> changedDefinitions(const ComponentDefinitions &before,
                                const ComponentDefinitions &after) {
    std::map<Id, std::vector<Id>> dependents;
    std::set<Id> changed;
    std::vector<Id> pending;
    joined(before, after, [&](Id id, const DefinitionPtr *a, const DefinitionPtr *b) {
        if (!a || !b || *a != *b) {
            changed.insert(id);
            pending.push_back(id);
        } else {
            // The shared record has the same reference edges in both snapshots.
            for (const auto &[member, target] : (*b)->references)
                dependents[target].push_back(id);
        }
    });

    // Follow each affected definition once, including in graphs with shared descendants.
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (const auto parents = dependents.find(id); parents != dependents.end())
            for (const auto parent : parents->second)
                if (changed.insert(parent).second)
                    pending.push_back(parent);
    }
    return changed;
}

bool validVector(const QJsonValue &value) {
    const auto array = value.toArray();
    return array.size() == 3 && std::all_of(array.begin(), array.end(), [](const auto &part) {
        return part.isDouble() && std::isfinite(part.toDouble());
    });
}

bool validSection(const QJsonValue &value) {
    const auto section = value.toObject();
    return !section.value("id").toString().isEmpty() &&
           !section.value("context").toString().isEmpty() &&
           validVector(section.value("normal")) && section.value("offset").isDouble() &&
           std::isfinite(section.value("offset").toDouble()) && section.value("fill").isBool() &&
           section.value("edges").isBool();
}

QJsonObject comparableView(const QJsonObject &metadata) {
    auto view = metadata.value("view").toObject();
    // Credits describe what each source shows on the shared camera.
    view.remove("sourceCredits");
    const auto projection = view.value("projection").toString();
    const auto width = view.value("width").toInt(), height = view.value("height").toInt();
    const auto scale = view.value("pixelsPerMetre").toDouble();
    const auto sections = view.value("sections").toArray();
    const bool valid = (projection == "plan" || projection == "front" || projection == "section") &&
                       view.value("cameraProjection") == "orthographic" &&
                       view.value("style") == "technical" &&
                       view.value("cameraDepthClipping") == false &&
                       view.value("retainedHalfSpace") == "dot(normal,point)+offset>=0" &&
                       width > 0 && width <= previewMaxDimension && height > 0 &&
                       height <= previewMaxDimension && scale >= .001 && scale <= 1000 &&
                       view.value("widthMetres").toDouble() == width / scale &&
                       view.value("heightMetres").toDouble() == height / scale &&
                       view.value("sections").isArray() &&
                       std::all_of(sections.begin(), sections.end(), validSection) &&
                       (projection != "section" || !view.value("section").toString().isEmpty()) &&
                       validVector(view.value("center")) && validVector(view.value("right")) &&
                       validVector(view.value("up")) && validVector(view.value("towardEye"));
    if (!valid || QJsonDocument(view).toJson(QJsonDocument::Compact).size() > 24 * 1024)
        throw InspectionError("INVALID_REQUEST", "Supply normalized view metadata from each render.",
                              {{"reason", "invalid_view_metadata"}});
    return view;
}
} // namespace

QJsonObject compareProposal(const Document &live, const Document &proposed, int offset, int limit) {
    checkDocument(live, proposed);
    if (offset < 0 || limit < 1 || limit > proposalComparisonPageLimit)
        throw InspectionError("INVALID_REQUEST", "Supply a valid comparison offset and page limit.");

    Snapshot before(live), after(proposed);
    before.index();
    after.index();
    const auto oldOpenings = openings(live), newOpenings = openings(proposed);
    std::set<Id> changedOpenings, affected;
    Page page{offset, limit, 0, {}};

    joined(oldOpenings, newOpenings, [&](Id id, const Opening *a, const Opening *b) {
        const bool changed =
            !equal(a, b) || before.state(a->host).world != after.state(b->host).world ||
            before.state(a->host).hidden != after.state(b->host).hidden ||
            before.state(id).hidden != after.state(id).hidden;
        if (!changed)
            return;
        changedOpenings.insert(id);
        if (a)
            markAffectedPlacements(before, id, affected);
        if (b)
            markAffectedPlacements(after, id, affected);
        page.add("opening", id, Page::action(a, b), "host", [&] {
            return std::pair{sideIf(a, [&] { return openingSide(before, id, *a); }),
                             sideIf(b, [&] { return openingSide(after, id, *b); })};
        });
    });

    std::set<Id> changedBodies;
    joined(live.bodies(), proposed.bodies(), [&](Id id, const BodyPtr *a, const BodyPtr *b) {
        if (!differentBody(before, after, id, a, b))
            return;
        changedBodies.insert(id);
        if (a)
            markAffectedPlacements(before, id, affected);
        if (b)
            markAffectedPlacements(after, id, affected);
    });

    std::map<Id, Id> uniqueFrom;
    std::set<std::pair<Id, Id>> siblingContexts;
    joined(live.instances(), proposed.instances(), [&](Id id, const InstancePtr *a,
                                                       const InstancePtr *b) {
        if (a && b && equal(a->get(), b->get()) && !affected.contains(id))
            return;
        if (a)
            siblingContexts.emplace(live.bodies().at(id)->parent, (*a)->definition);
        const bool rebind = a && b && (*a)->definition != (*b)->definition;
        const bool unique = rebind && !live.definitions().contains((*b)->definition) &&
                            after.definitionUses.at((*b)->definition) == 1;
        if (unique)
            uniqueFrom.emplace((*b)->definition, (*a)->definition);
        page.add("instance", id, Page::action(a, b), "instance", [&] {
            auto previous = sideIf(a, [&] { return bodySide(before, id, true); });
            auto next = sideIf(b, [&] {
                auto side = bodySide(after, id, true);
                if (unique)
                    side["uniqueDefinition"] = true;
                return side;
            });
            return std::pair{previous, next};
        });
    });

    const auto affectedDefinitions = changedDefinitions(live.definitions(), proposed.definitions());
    joined(live.definitions(), proposed.definitions(), [&](Id id, const DefinitionPtr *a,
                                                           const DefinitionPtr *b) {
        if (!affectedDefinitions.contains(id))
            return;
        page.add("definition", id, Page::action(a, b), "definition", [&] {
            return std::pair{sideIf(a, [&] { return definitionSide(before, **a); }),
                             sideIf(b, [&] {
                                 auto side = definitionSide(after, **b);
                                 if (const auto origin = uniqueFrom.find(id);
                                     origin != uniqueFrom.end())
                                     side["previousDefinitionId"] = number(origin->second);
                                 return side;
                             })};
        });
    });

    for (const auto id : changedBodies) {
        const auto *a = lookup(live.bodies(), id), *b = lookup(proposed.bodies(), id);
        const bool inPlacement = (a && before.state(id).placement) ||
                                 (b && after.state(id).placement);
        page.add("body", id, Page::action(a, b), inPlacement ? "instance" : "body", [&] {
            return std::pair{sideIf(a, [&] { return bodySide(before, id, true); }),
                             sideIf(b, [&] { return bodySide(after, id, true); })};
        });
    }

    page.named("tag", live.tags(), proposed.tags());
    page.named("material", live.materials(), proposed.materials());
    page.named("asset", live.assets(), proposed.assets());
    page.named("scene", live.scenes(), proposed.scenes());
    page.named("camera_path", live.cameraPaths(), proposed.cameraPaths());
    page.named("render_preset", live.renderPresets(), proposed.renderPresets());
    page.named("section", live.sections(), proposed.sections());
    page.named("annotation", live.annotations(), proposed.annotations());
    page.named("drawing_sheet", live.drawingSheets(), proposed.drawingSheets());
    page.named("drawing_view", live.drawingViews(), proposed.drawingViews());
    page.named("drawing_item", live.drawingItems(), proposed.drawingItems());
    page.named("host", live.hostedComponents().hosts, proposed.hostedComponents().hosts, true);
    page.named("attachment", live.hostedComponents().attachments,
               proposed.hostedComponents().attachments, true);
    page.setting("active_sections", live.activeSections(), proposed.activeSections());
    page.setting("displayUnits", live.displayUnits(), proposed.displayUnits());
    page.setting("displayPrecision", live.displayPrecision(), proposed.displayPrecision());
    page.setting("solar", live.solar(), proposed.solar());
    page.setting("site", live.site(), proposed.site());
    page.setting("style", live.style(), proposed.style());

    const int changedCount = page.total;
    for (const auto &[id, a] : live.instances()) {
        const auto *b = lookup(proposed.instances(), id);
        if (!equal(a.get(), b) || affected.contains(id) ||
            live.definitions().at(a->definition) != proposed.definitions().at(a->definition) ||
            !siblingContexts.contains({live.bodies().at(id)->parent, a->definition}))
            continue;
        page.add("instance", id, "unchanged", "instance", [&] {
            return std::pair{bodySide(before, id, true), bodySide(after, id, true)};
        });
        if (oldOpenings.contains(id) && newOpenings.contains(id) && !changedOpenings.contains(id))
            page.add("opening", id, "unchanged", "host", [&] {
                return std::pair{openingSide(before, id, oldOpenings.at(id)),
                                 openingSide(after, id, newOpenings.at(id))};
            });
    }

    if (offset > page.total)
        throw InspectionError("INVALID_REQUEST", "The comparison offset exceeds the record count.");
    const auto end = offset + int(page.rows.size());
    QJsonObject result{{"documentId", QString::fromStdString(live.identity())},
                       {"beforeRevision", number(live.revision())},
                       {"afterRevision", number(proposed.revision())},
                       {"offset", offset}, {"limit", limit}, {"total", page.total},
                       {"changedCount", changedCount}, {"changes", page.rows}};
    if (end < page.total)
        result["nextOffset"] = end;
    if (QJsonDocument(result).toJson(QJsonDocument::Compact).size() > comparisonByteLimit)
        throw InspectionError("LIMIT_EXCEEDED", "Use a smaller comparison page.",
                              {{"reason", "response_bytes"}});
    return result;
}

QJsonObject verifyProposalViews(const Document &live, const Document &proposed,
                               const QString &draftHandle, int stageVersion,
                               const QJsonObject &before, const QJsonObject &after) {
    checkDocument(live, proposed);
    const auto documentId = QString::fromStdString(live.identity());
    if (before.value("documentId") != documentId || after.value("documentId") != documentId ||
        before.value("revision") != number(live.revision()) ||
        after.value("revision") != number(proposed.revision()) || before.contains("draftHandle") ||
        before.contains("stageVersion") || draftHandle.isEmpty() || stageVersion < 0 ||
        after.value("draftHandle") != draftHandle || after.value("stageVersion") != stageVersion)
        throw InspectionError("STALE_SOURCE", "Render the current live model and proposal version.",
                              {{"reason", "source_invalidated"}});
    if (comparableView(before) != comparableView(after))
        throw InspectionError("VIEW_MISMATCH", "Use the same camera, scale, clipping and image dimensions.",
                              {{"reason", "view_mismatch"}});
    return {{"status", "matched"}};
}
} // namespace sketchy
