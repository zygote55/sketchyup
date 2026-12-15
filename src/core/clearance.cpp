#include "core/clearance.hpp"
#include "geometry/solid.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <manifold/manifold.h>
#include <tuple>

namespace sketchy {
namespace {
constexpr size_t solidTriangleLimit = 256;
constexpr size_t solidCornerLimit = 1024;
constexpr size_t booleanOutputLimit = 8192;

double squared(Vec3 v) { return dot(v, v); }

Vec3 componentMin(Vec3 a, Vec3 b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}

Vec3 componentMax(Vec3 a, Vec3 b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

struct Bounds {
    Vec3 low, high;
    void include(Vec3 p) {
        low = componentMin(low, p);
        high = componentMax(high, p);
    }
    Vec3 midpoint() const { return (low + high) * .5; }
    Bounds overlap(const Bounds &other) const {
        return {componentMax(low, other.low), componentMin(high, other.high)};
    }
    double coordinateMagnitude() const {
        return std::max({std::abs(low.x), std::abs(low.y), std::abs(low.z),
                         std::abs(high.x), std::abs(high.y), std::abs(high.z)});
    }
    double distanceSquared(const Bounds &other) const {
        const auto gap = [](double a, double b, double c, double d) {
            return std::max({0., a - d, c - b});
        };
        return squared({gap(low.x, high.x, other.low.x, other.high.x),
                        gap(low.y, high.y, other.low.y, other.high.y),
                        gap(low.z, high.z, other.low.z, other.high.z)});
    }
    bool hasVolume() const { return low.x < high.x && low.y < high.y && low.z < high.z; }
    bool mayContain(const Bounds &other) const {
        // A flush transformed vertex can round just outside the other operand's bounds.
        const auto below = low - other.low, above = other.high - high;
        return std::max({below.x, below.y, below.z, above.x, above.y, above.z}) <=
               clearanceContactTolerance;
    }
};

struct Facet {
    std::array<Vec3, 3> points;
    Vec3 normal;
    Bounds bounds;
};

bool insideProjection(Vec3 offset, const Facet &facet, double margin = 0) {
    for (size_t i = 0; i < 3; ++i) {
        const auto start = facet.points[i], end = facet.points[(i + 1) % 3];
        const auto edge = end - start;
        const auto side = dot(facet.normal, cross(edge, offset - (start - facet.points[0])));
        if (side < (margin == 0 ? 0 : margin * length(edge)))
            return false;
    }
    return true;
}

double pointSegmentSquared(Vec3 point, Vec3 start, Vec3 edge) {
    const auto offset = point - start;
    const auto t = std::clamp(dot(offset, edge) / squared(edge), 0., 1.);
    return squared(offset - edge * t);
}

double pointFacetSquared(Vec3 point, const Facet &facet) {
    const auto offset = point - facet.points[0];
    const auto height = dot(offset, facet.normal);
    if (insideProjection(offset - facet.normal * height, facet))
        return height * height;
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < 3; ++i)
        best = std::min(best, pointSegmentSquared(point, facet.points[i],
                                                 facet.points[(i + 1) % 3] - facet.points[i]));
    return best;
}

bool crossesFacet(Vec3 start, Vec3 end, const Facet &facet, double margin = 0) {
    const auto offset = start - facet.points[0];
    const auto a = dot(offset, facet.normal);
    const auto b = dot(end - facet.points[0], facet.normal);
    if (std::min(a, b) >= -margin || std::max(a, b) <= margin)
        return false;
    return insideProjection(offset + (end - start) * (a / (a - b)), facet, margin);
}

double facetDistanceSquared(const Facet &a, const Facet &b) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < 3; ++i) {
        const auto p = a.points[i], q = b.points[i];
        const auto u = a.points[(i + 1) % 3] - p;
        if (crossesFacet(p, a.points[(i + 1) % 3], b) ||
            crossesFacet(q, b.points[(i + 1) % 3], a))
            return 0;
        best = std::min({best, pointFacetSquared(p, b), pointFacetSquared(q, a)});
        // Endpoint-to-edge candidates have already been covered by point-to-face
        // distances. Parallel edges attain their minimum at an endpoint.
        for (size_t j = 0; j < 3; ++j) {
            const auto r = b.points[j], edge = b.points[(j + 1) % 3] - r;
            const auto normal = cross(u, edge);
            const auto denominator = squared(normal);
            if (denominator == 0)
                continue;
            const auto offset = r - p;
            const auto s = dot(cross(offset, edge), normal) / denominator;
            const auto t = dot(cross(offset, u), normal) / denominator;
            if (s > 0 && s < 1 && t > 0 && t < 1)
                best = std::min(best, squared(u * s - offset - edge * t));
        }
    }
    return best;
}

struct Solid {
    std::string issue;
    Bounds bounds{};
    std::vector<Facet> facets;
    manifold::MeshGL64 mesh;
};

Solid unsupported(std::string reason) {
    Solid result;
    result.issue = std::move(reason);
    return result;
}

Solid prepare(const Document &doc, Id id) {
    const auto &body = *doc.bodies().at(id);
    if (body.kind != BodyKind::Geometry || body.terrainTile)
        return unsupported("unsupported_body_kind");
    const auto &source = body.surface;
    if (source.faces.size() > solidTriangleLimit || source.vertices.size() > solidTriangleLimit)
        return unsupported("geometry_limit");
    if (!source.wires.empty())
        return unsupported("loose_geometry");
    size_t corners = 0;
    for (const auto &[faceId, face] : source.faces)
        for (const auto &loop : face.loops) {
            corners += loop.size();
            if (corners > solidCornerLimit)
                return unsupported("geometry_limit");
        }
    const auto transform = doc.worldTransform(id);
    auto surface = source;
    try {
        Solid result;
        if (!source.vertices.empty()) {
            const auto first = transform.point(source.vertices.begin()->second);
            result.bounds = {first, first};
        }
        // Center before validation and tessellation to reduce cancellation in the
        // native planar and shell predicates at distant world coordinates.
        for (auto &[vertex, point] : surface.vertices) {
            point = transform.point(point);
            checkPoint(point);
            result.bounds.include(point);
            result.mesh.vertProperties.insert(result.mesh.vertProperties.end(),
                                              {point.x, point.y, point.z});
        }
        const auto origin = result.bounds.midpoint();
        for (auto &[vertex, point] : surface.vertices)
            point = point - origin;
        if (transform.determinant() < 0)
            for (auto &[faceId, face] : surface.faces)
                for (auto &loop : face.loops)
                    std::reverse(loop.begin(), loop.end());

        const auto analysis = analyzeSolidShells(surface, body.topology);
        if (analysis.report.status != "validated_shells")
            return unsupported(analysis.report.status);
        const auto root = std::find_if(analysis.shells.begin(), analysis.shells.end(),
                                       [](const auto &shell) { return !shell.parent; });
        if (std::count_if(analysis.shells.begin(), analysis.shells.end(),
                          [](const auto &shell) { return shell.depth % 2 == 0; }) != 1)
            return unsupported("multiple_shells");
        const bool inward = root->signedVolume < 0;

        std::map<std::tuple<double, double, double>, uint64_t> indices;
        for (const auto &[vertex, point] : surface.vertices) {
            if (!indices.try_emplace({point.x, point.y, point.z}, indices.size()).second)
                return unsupported("ambiguous_tessellation");
        }
        for (const auto &[faceId, face] : surface.faces)
            for (auto t : surface.triangulateExact(faceId)) {
                if (result.facets.size() == solidTriangleLimit)
                    return unsupported("geometry_limit");
                if (inward)
                    std::swap(t.b, t.c);
                std::array<Vec3, 3> points{t.a, t.b, t.c};
                for (auto &p : points) {
                    const auto found = indices.find({p.x, p.y, p.z});
                    if (found == indices.end())
                        return unsupported("ambiguous_tessellation");
                    const auto index = found->second;
                    result.mesh.triVerts.push_back(index);
                    const auto &xyz = result.mesh.vertProperties;
                    p = {xyz[3 * index], xyz[3 * index + 1], xyz[3 * index + 2]};
                }
                const auto normal = cross(t.b - t.a, t.c - t.a);
                Bounds bounds{points[0], points[0]};
                bounds.include(points[1]);
                bounds.include(points[2]);
                result.facets.push_back({points, normal * (1 / length(normal)), bounds});
            }
        std::map<std::pair<uint64_t, uint64_t>, std::pair<int, int>> edges;
        const auto &triangles = result.mesh.triVerts;
        for (size_t i = 0; i < triangles.size(); i += 3)
            for (size_t j = 0; j < 3; ++j) {
                const auto a = triangles[i + j], b = triangles[i + (j + 1) % 3];
                auto &[forward, reverse] = edges[std::minmax(a, b)];
                ++(a < b ? forward : reverse);
            }
        if (std::any_of(edges.begin(), edges.end(), [](const auto &edge) {
                return edge.second.first != 1 || edge.second.second != 1;
            }))
            return unsupported("ambiguous_tessellation");
        return result;
    } catch (const std::runtime_error &) {
        return unsupported("invalid_world_geometry");
    }
}

manifold::Manifold manifoldAt(const Solid &solid, Vec3 origin) {
    auto mesh = solid.mesh;
    for (size_t i = 0; i < mesh.vertProperties.size(); i += 3) {
        mesh.vertProperties[i] -= origin.x;
        mesh.vertProperties[i + 1] -= origin.y;
        mesh.vertProperties[i + 2] -= origin.z;
    }
    return manifold::Manifold(mesh);
}

std::optional<double> volume(const manifold::Manifold &shape) {
    if (shape.Status() != manifold::Manifold::Error::NoError ||
        shape.NumTri() > booleanOutputLimit ||
        shape.GetTolerance() > clearanceContactTolerance / 4)
        return {};
    // CSG may retain a zero-volume double-sided sheet at exact face contact.
    const auto value = shape.Volume();
    if (value == 0)
        return 0;
    if (!std::isfinite(value) || value <= clearanceVolumeFloor)
        return {};
    const auto resolution = shape.GetTolerance() * shape.SurfaceArea();
    if (value <= resolution)
        return {};
    return value;
}

bool hasInteriorCrossing(const Solid &a, const Solid &b) {
    // Require both sides of the plane and clearance from the triangle edges.
    // Coordinate roundoff at a shared boundary must not look like penetration.
    const auto margin = 8 * std::numeric_limits<double>::epsilon() *
                        std::max(a.bounds.coordinateMagnitude(), b.bounds.coordinateMagnitude());
    for (const auto &left : a.facets)
        for (const auto &right : b.facets) {
            if (left.bounds.distanceSquared(right.bounds) > 0)
                continue;
            for (size_t i = 0; i < 3; ++i) {
                const auto next = (i + 1) % 3;
                if (crossesFacet(left.points[i], left.points[next], right, margin) ||
                    crossesFacet(right.points[i], right.points[next], left, margin))
                    return true;
            }
        }
    return false;
}

bool overlappingMaterial(const Solid &a, const Solid &b, Vec3 origin, ClearanceFinding &finding) {
    const auto left = manifoldAt(a, origin), right = manifoldAt(b, origin);
    const auto leftVolume = volume(left), rightVolume = volume(right);
    if (!leftVolume || !rightVolume || *leftVolume == 0 || *rightVolume == 0)
        return false;
    const auto intersection = volume(left ^ right);
    if (!intersection)
        return false;
    if (*intersection == 0)
        return !hasInteriorCrossing(a, b);

    const auto firstRemainder = b.bounds.mayContain(a.bounds) ? volume(left - right) : leftVolume;
    const auto secondRemainder = a.bounds.mayContain(b.bounds) ? volume(right - left) : rightVolume;
    if (!firstRemainder || !secondRemainder)
        return false;
    finding.firstContainsSecond = *secondRemainder == 0;
    finding.secondContainsFirst = *firstRemainder == 0;
    finding.classification = finding.firstContainsSecond || finding.secondContainsFirst
                                 ? ClearanceClass::Containment : ClearanceClass::Interference;
    finding.distance = 0;
    finding.intersectionVolume = *intersection;
    return true;
}

void evaluate(const Solid &a, const Solid &b, ClearanceFinding &finding, size_t &work) {
    if (!a.issue.empty() || !b.issue.empty()) {
        finding.reason = "unsupported_operand";
        finding.firstIssue = a.issue;
        finding.secondIssue = b.issue;
        return;
    }
    // Reserve a conservative pair-wise cost for boundary search and up to
    // three CSG operations. The same budget applies before producing each page.
    const auto overlap = a.bounds.overlap(b.bounds);
    const bool candidate = overlap.hasVolume();
    const auto cost = a.facets.size() * b.facets.size() * (candidate ? 4 : 1);
    if (cost > work) {
        finding.reason = "triangle_budget";
        return;
    }
    work -= cost;
    if (candidate) {
        try {
            if (!overlappingMaterial(a, b, overlap.midpoint(), finding)) {
                finding.reason = "ambiguous_volume";
                return;
            }
        } catch (const std::runtime_error &) {
            finding.reason = "ambiguous_volume";
            return;
        }
        if (finding.intersectionVolume)
            return;
    }

    double best = std::numeric_limits<double>::infinity();
    for (const auto &left : a.facets)
        for (const auto &right : b.facets) {
            if (best == 0)
                break;
            if (left.bounds.distanceSquared(right.bounds) <= best)
                best = std::min(best, facetDistanceSquared(left, right));
        }
    finding.distance = std::sqrt(best);
    finding.intersectionVolume = 0;
    finding.classification = *finding.distance <= clearanceContactTolerance ? ClearanceClass::Contact
                                                                            : ClearanceClass::Separated;
}
} // namespace

ClearanceReport measureClearances(const Document &doc, std::span<const Id> bodies,
                                  ClearanceLimits limits) {
    if (bodies.size() < 2 || bodies.size() > clearanceBodyLimit ||
        limits.pairs > clearancePairLimit || limits.triangleWork > clearanceTriangleWorkLimit)
        throw std::invalid_argument("Clearance input exceeds supported limits");
    std::vector<Id> sorted(bodies.begin(), bodies.end());
    std::sort(sorted.begin(), sorted.end());
    if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        throw std::invalid_argument("Clearance body IDs must be distinct");
    for (const auto id : sorted)
        if (!doc.bodies().contains(id))
            throw std::invalid_argument("Clearance body ID does not exist");

    std::map<Id, Solid> solids;
    ClearanceReport report;
    auto work = limits.triangleWork;
    for (size_t i = 0; i < sorted.size(); ++i)
        for (size_t j = i + 1; j < sorted.size(); ++j) {
            auto &finding = report.findings.emplace_back();
            finding.first = sorted[i];
            finding.second = sorted[j];
            if (report.pairsExamined == limits.pairs) {
                finding.reason = "pair_budget";
                continue;
            }
            ++report.pairsExamined;
            for (auto id : {finding.first, finding.second})
                if (!solids.contains(id))
                    solids.emplace(id, prepare(doc, id));
            evaluate(solids.at(finding.first), solids.at(finding.second), finding, work);
        }
    report.triangleWorkUsed = limits.triangleWork - work;
    return report;
}

ClearanceValidation validateClearance(const ClearanceFinding &finding, double minimumDistance) {
    if (!std::isfinite(minimumDistance) || minimumDistance < 0)
        throw std::invalid_argument("Minimum clearance must be finite and nonnegative");
    if (finding.classification == ClearanceClass::Indeterminate || !finding.distance ||
        !std::isfinite(*finding.distance))
        return ClearanceValidation::Indeterminate;
    if (finding.classification == ClearanceClass::Separated && *finding.distance >= minimumDistance)
        return ClearanceValidation::Satisfied;
    return ClearanceValidation::Insufficient;
}

const char *clearanceClassName(ClearanceClass classification) {
    switch (classification) {
    case ClearanceClass::Separated: return "separated";
    case ClearanceClass::Contact: return "contact";
    case ClearanceClass::Interference: return "interference";
    case ClearanceClass::Containment: return "containment";
    case ClearanceClass::Indeterminate: return "indeterminate";
    }
    throw std::logic_error("Unknown clearance classification");
}
} // namespace sketchy
