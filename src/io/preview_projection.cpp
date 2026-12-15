#include "io/preview_projection.hpp"

#include "core/materials.hpp"
#include "core/edge_appearance.hpp"
#include "core/section_records.hpp"
#include "core/selection.hpp"
#include "core/source_credits.hpp"
#include "geometry/measured_view.hpp"
#include <QColorSpace>
#include <QCryptographicHash>
#include <QImage>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace sketchy {
PreviewError::PreviewError(QString code, QString reason, const char *message)
    : std::runtime_error(message), code(std::move(code)), reason(std::move(reason)) {}

namespace {
constexpr int jobVersion = 1;
constexpr double defaultScale = 32, minScale = .001, maxScale = 1000;
constexpr size_t maxBodies = 10000, maxEdges = 20000, maxTriangles = 20000, maxLines = 100000;
constexpr int maxRasterTriangles = 100000;
constexpr size_t maxRasterCoverage = 32 * 1024 * 1024;
constexpr qsizetype maxMetadataBytes = 24 * 1024;
const QString technical = QStringLiteral("technical");

[[noreturn]] void argument(const char *reason, const char *message) {
    throw PreviewError("INVALID_ARGUMENT", QString::fromLatin1(reason), message);
}
[[noreturn]] void invalidJob() {
    throw PreviewError("RENDER_FAILED", "invalid_helper_reply", "Invalid preview raster job");
}
void geometryBudget(bool withinBudget) {
    if (!withinBudget)
        throw PreviewError("LIMIT_EXCEEDED", "preview_geometry", "Preview exceeds geometry budget");
}
void imageBudget(bool withinBudget, const char *reason, const char *message) {
    if (!withinBudget)
        throw PreviewError("LIMIT_EXCEEDED", QString::fromLatin1(reason), message);
}
void checkCanceled(const std::function<bool()> &canceled) {
    if (canceled && canceled())
        throw PreviewError("RENDER_CANCELED", "canceled", "Preview was canceled");
}
bool number(const QJsonValue &v, double low, double high) {
    return v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble() >= low &&
           v.toDouble() <= high;
}
bool dimension(const QJsonValue &v) {
    return number(v, 1, previewMaxDimension) && v.toDouble() == v.toInt();
}
QJsonArray point(Vec3 v) { return {v.x, v.y, v.z}; }
Vec3 center(const QJsonValue &v) {
    if (v.isUndefined())
        return {};
    const auto xyz = v.toArray();
    if (xyz.size() != 3 ||
        !std::all_of(xyz.begin(), xyz.end(), [](const QJsonValue &n) {
            return number(n, -coordinateLimit, coordinateLimit);
        }))
        argument("preview_camera", "Preview center requires three bounded world coordinates");
    return {xyz.at(0).toDouble(), xyz.at(1).toDouble(), xyz.at(2).toDouble()};
}
struct View {
    int width{}, height{};
    QString projection;
    Id section{};
    double scale{};
    MeasuredPage page;
    // Measured pages have a minimum physical size of 10. Crop the excess symmetrically
    // after projection for a canvas narrower than 10 pixels, at the same scale.
    Vec3 canvasOffset;
};

SectionPlane worldPlane(const Document &doc, const SectionRecord &section) {
    try {
        return section.context ? section.plane.transformed(doc.worldTransform(section.context))
                               : section.plane;
    } catch (const std::runtime_error &) {
        argument("preview_section", "Section context cannot be transformed");
    }
}

View readView(const Document &doc, const QJsonObject &request) {
    for (auto it = request.begin(); it != request.end(); ++it)
        if (it.key() != "projection" && it.key() != "width" && it.key() != "height" &&
            it.key() != "style" && it.key() != "center" && it.key() != "pixelsPerMetre" &&
            it.key() != "section")
            argument("preview_view", "Unknown preview view setting");
    if (request.contains("style") && request.value("style") != technical)
        argument("unsupported_style", "Preview supports only the technical style");
    imageBudget(dimension(request.value("width")) && dimension(request.value("height")),
                "image_dimensions", "Preview width and height must be integers from 1 to 1024");
    View view;
    view.width = request.value("width").toInt();
    view.height = request.value("height").toInt();
    imageBudget(qsizetype(view.width) * view.height <= previewMaxPixels, "image_dimensions",
                "Preview exceeds the pixel budget");
    view.projection = request.value("projection").toString();
    if (view.projection != "plan" && view.projection != "front" && view.projection != "section")
        argument("preview_projection", "Choose plan, front or section projection");
    if (view.projection != "section" && request.contains("section"))
        argument("preview_section", "Section ID requires section projection");

    const auto scale = request.value("pixelsPerMetre");
    if (!scale.isUndefined() && !number(scale, minScale, maxScale))
        argument("preview_camera", "Preview scale must be from 0.001 to 1000 pixels per metre");
    view.scale = scale.toDouble(defaultScale);
    auto &page = view.page;
    page.origin = center(request.value("center"));
    page.widthMm = std::max(10, view.width);
    page.heightMm = std::max(10, view.height);
    page.marginMm = 0;
    page.scaleDenominator = 1000 / view.scale;
    view.canvasOffset = {(page.widthMm - view.width) / 2, (page.heightMm - view.height) / 2, 0};
    if (view.projection == "front") {
        page.up = {0, 0, 1};
        page.towardEye = {0, -1, 0};
    } else if (view.projection == "section") {
        const auto id = request.value("section").toString();
        view.section = id.toULongLong();
        if (!view.section || QString::number(view.section) != id ||
            !doc.sections().contains(view.section))
            argument("preview_section", "Choose an existing section ID");
        const auto &section = *doc.sections().at(view.section);
        if (section.context && !doc.bodies().contains(section.context))
            argument("preview_section", "Preview section context is missing");
        const auto plane = worldPlane(doc, section);
        page.towardEye = plane.normal * -1;
        const Vec3 reference = std::abs(page.towardEye.z) < .99 ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
        page.right = normalized(cross(reference, page.towardEye));
        page.up = cross(page.towardEye, page.right);
        // Default to the closest point on the section plane to world origin.
        if (!request.contains("center"))
            page.origin = plane.normal * -plane.offset;
    }
    try {
        page.validate();
    } catch (const std::runtime_error &) {
        argument("preview_camera", "Preview camera exceeds coordinate bounds");
    }
    return view;
}

QJsonObject sectionMetadata(const Document &doc, const SectionCut &cut) {
    const auto &record = *doc.sections().at(cut.id);
    return {{"id", QString::number(cut.id)},
            {"context", QString::number(record.context)},
            {"normal", point(cut.plane.normal)},
            {"offset", cut.plane.offset},
            {"fill", record.fill},
            {"edges", record.edges}};
}

struct Geometry {
    std::vector<MeasuredEdge> edges;
    std::vector<Id> edgeBodies;
    std::vector<MeasuredTriangle> triangles;
    std::vector<bool> fills;
    std::vector<Id> triangleBodies;
    size_t sourceTriangles{};
    std::map<Id, SectionCut> cuts;
    QJsonObject omissions;
    void omit(const char *name, int count = 1) {
        const auto key = QString::fromLatin1(name);
        omissions[key] = omissions.value(key).toInt() + count;
    }
    void edge(Vec3 a, Vec3 b, Id body) {
        geometryBudget(edges.size() < maxEdges);
        edges.push_back({a, b, edgeBodies.size()});
        edgeBodies.push_back(body);
    }
    void triangle(Vec3 a, Vec3 b, Vec3 c, bool fill = false, Id body = 0) {
        geometryBudget(triangles.size() < maxTriangles);
        triangles.push_back({{a, b, c}});
        fills.push_back(fill);
        triangleBodies.push_back(body);
    }
};

void addBody(Geometry &geo, const Document &doc, const Body &body, const View &view,
             const std::vector<SectionCut> &cuts, const std::function<bool()> &canceled) {
    const auto world = doc.worldTransform(body.id);
    const auto adjacency = body.topology.adjacency(body.surface);
    std::vector<Triangle> triangles;
    std::map<Id, bool> opaque;
    std::map<Id, double> facing;
    for (const auto &[face, record] : body.surface.faces) {
        checkCanceled(canceled);
        const auto front = surfaceAppearance(doc.materials(), body, face);
        const auto back = surfaceAppearance(doc.materials(), body, face, true);
        const bool transparent = front.opacity < 1 || back.opacity < 1;
        const bool textured = (front.material && doc.materials().at(front.material)->asset) ||
                              (back.material && doc.materials().at(back.material)->asset);
        if (transparent)
            geo.omit("transparentSurfacesUnfilled");
        if (textured)
            geo.omit("texturedSurfacesUnfilled");
        opaque[face] = !transparent && !textured;
        const auto faceTriangles = body.surface.triangulate(face);
        geometryBudget(faceTriangles.size() <= maxTriangles - geo.sourceTriangles);
        geo.sourceTriangles += faceTriangles.size();
        Vec3 normal{};
        for (const auto &t : faceTriangles) {
            const auto a = world.point(t.a), b = world.point(t.b), c = world.point(t.c);
            normal = normal + cross(b - a, c - a);
            triangles.push_back({a, b, c, face});
        }
        facing[face] = dot(normal, view.page.towardEye);
    }
    for (const auto &[edge, record] : body.topology.edges) {
        checkCanceled(canceled);
        const auto appearance = edgeAppearance(body, edge);
        if (appearance.hidden) {
            geo.omit("hiddenEdges");
            continue;
        }
        if (appearance.soft) {
            const auto &incidences = adjacency.edgeFaces.at(edge);
            const bool toward = std::any_of(incidences.begin(), incidences.end(), [&](const auto &i) {
                return facing.at(i.face) >= 0;
            });
            const bool away = std::any_of(incidences.begin(), incidences.end(), [&](const auto &i) {
                return facing.at(i.face) < 0;
            });
            if (incidences.size() > 1 && !(toward && away)) {
                geo.omit("softInteriorEdges");
                continue;
            }
        }
        const auto segment = sectionSegment(world.point(body.surface.vertices.at(record.a)),
                                            world.point(body.surface.vertices.at(record.b)), cuts);
        if (segment)
            geo.edge((*segment)[0], (*segment)[1], body.id);
    }
    if (cuts.empty()) {
        for (const auto &t : triangles)
            if (opaque.at(t.face))
                geo.triangle(t.a, t.b, t.c);
        return;
    }
    checkCanceled(canceled);
    const auto section = [&] {
        try {
            return sectionMesh(triangles, cuts);
        } catch (const std::runtime_error &) {
            throw PreviewError("LIMIT_EXCEEDED", "preview_geometry", "Section exceeds geometry budget");
        }
    }();
    checkCanceled(canceled);
    for (const auto &t : section.triangles) {
        const bool fill = t.section && doc.sections().at(t.section)->fill;
        if (t.section ? fill : opaque.at(t.face))
            geo.triangle(t.vertices[0].point, t.vertices[1].point, t.vertices[2].point, fill,
                         body.id);
    }
    for (const auto &e : section.edges)
        if (doc.sections().at(e.section)->edges)
            geo.edge(e.a, e.b, body.id);
    if (!section.unfilledSections.empty())
        geo.omit("unfilledSectionContours", int(section.unfilledSections.size()));
}

Geometry captureGeometry(const Document &doc, const View &view,
                         const std::function<bool()> &canceled) {
    geometryBudget(doc.bodies().size() <= maxBodies);
    Geometry geo;
    ActiveSections active = doc.activeSections();
    bool overrideActive = false;
    if (view.section) {
        const auto &record = *doc.sections().at(view.section);
        geo.cuts.emplace(record.id, SectionCut{record.id, worldPlane(doc, record)});
        overrideActive = !active.contains(record.context) || active.at(record.context) != record.id;
        active[record.context] = record.id;
        try {
            validateSectionDepth(doc, &active);
        } catch (const std::runtime_error &) {
            geometryBudget(false);
        }
    }

    const Selection visibility;
    std::map<Id, std::vector<SectionCut>> cutsByContext;
    size_t sourceEdges{}, sourceFaces{}, sourceVertices{}, sourceReferences{};
    for (const auto &[id, body] : doc.bodies()) {
        checkCanceled(canceled);
        if (visibility.hidden(doc, {id, SelectionKind::Body, 0})) {
            geo.omit("hiddenBodies");
            continue;
        }
        if (!body->guides.empty())
            geo.omit("guides", int(body->guides.size()));
        if (body->kind == BodyKind::ReferenceImage) {
            geo.omit("referenceImages");
            continue;
        }
        if (body->kind == BodyKind::Group || body->kind == BodyKind::Terrain)
            continue;
        geometryBudget(body->topology.edges.size() <= 100000 - sourceEdges &&
                       body->surface.faces.size() <= 20000 - sourceFaces &&
                       body->surface.vertices.size() <= 100000 - sourceVertices);
        sourceEdges += body->topology.edges.size();
        sourceFaces += body->surface.faces.size();
        sourceVertices += body->surface.vertices.size();
        for (const auto &[id, face] : body->surface.faces)
            for (const auto &loop : face.loops) {
                geometryBudget(loop.size() <= 200000 - sourceReferences);
                sourceReferences += loop.size();
            }
        auto context = id;
        while (context && !active.contains(context))
            context = doc.bodies().at(context)->parent;
        auto [cached, inserted] = cutsByContext.try_emplace(context);
        if (inserted) {
            try {
                cached->second = effectiveSectionCuts(doc, context, overrideActive ? &active : nullptr);
            } catch (const std::runtime_error &) {
                geometryBudget(false);
            }
            for (const auto &cut : cached->second)
                geo.cuts.emplace(cut.id, cut);
        }
        addBody(geo, doc, *body, view, cached->second, canceled);
    }
    if (!doc.annotations().empty())
        geo.omit("annotations", int(doc.annotations().size()));
    QJsonArray appearance{"surfaceColors", "lighting", "modelStyleEffects"};
    if (std::find(geo.fills.begin(), geo.fills.end(), true) != geo.fills.end())
        appearance.append("sectionFillColors");
    geo.omissions.insert("appearance", appearance);
    return geo;
}

// Pixel rectangles and all projected line and triangle coordinates use a top-left origin.
enum class Side { Left, Right, Top, Bottom };
constexpr std::array sides{Side::Left, Side::Right, Side::Top, Side::Bottom};
double distanceToSide(Vec3 p, const View &view, Side side) {
    switch (side) {
    case Side::Left:
        return p.x;
    case Side::Right:
        return view.width - p.x;
    case Side::Top:
        return p.y;
    case Side::Bottom:
        return view.height - p.y;
    }
    return 0;
}
Vec3 canvasPoint(Vec3 p, const View &view) {
    return {std::clamp(p.x, 0., double(view.width)), std::clamp(p.y, 0., double(view.height)),
            p.z};
}
std::optional<std::array<Vec3, 2>> canvasLine(const MeasuredLine &line, const View &view) {
    const auto a = line.a - view.canvasOffset, b = line.b - view.canvasOffset;
    double low = 0, high = 1;
    for (auto side : sides) {
        const auto da = distanceToSide(a, view, side), db = distanceToSide(b, view, side);
        if (da < 0 && db < 0)
            return {};
        if (da < 0)
            low = std::max(low, da / (da - db));
        else if (db < 0)
            high = std::min(high, da / (da - db));
    }
    if (low >= high)
        return {};
    return std::array{canvasPoint(a + (b - a) * low, view),
                      canvasPoint(a + (b - a) * high, view)};
}
std::vector<Vec3> canvasPolygon(const MeasuredTriangle &triangle, const View &view) {
    std::vector<Vec3> polygon;
    for (const auto &v : triangle.vertices)
        polygon.push_back(view.page.project(v) - view.canvasOffset);
    for (auto side : sides) {
        if (polygon.empty())
            break;
        std::vector<Vec3> clipped;
        auto previous = polygon.back();
        auto da = distanceToSide(previous, view, side);
        for (const auto &current : polygon) {
            const auto db = distanceToSide(current, view, side);
            if ((da < 0) != (db < 0))
                clipped.push_back(previous + (current - previous) * (da / (da - db)));
            if (db >= 0)
                clipped.push_back(current);
            previous = current;
            da = db;
        }
        polygon = std::move(clipped);
    }
    for (auto &p : polygon)
        p = canvasPoint(p, view);
    return polygon;
}
double cross2(Vec3 a, Vec3 b) { return a.x * b.y - a.y * b.x; }
struct PixelBounds {
    int left, top, right, bottom;
    size_t candidates() const { return size_t(right - left) * size_t(bottom - top); }
};
PixelBounds pixelBounds(Vec3 a, Vec3 b, Vec3 c) {
    return {int(std::floor(std::min({a.x, b.x, c.x}))), int(std::floor(std::min({a.y, b.y, c.y}))),
            int(std::ceil(std::max({a.x, b.x, c.x}))), int(std::ceil(std::max({a.y, b.y, c.y})))};
}
size_t lineCoverage(Vec3 a, Vec3 b) {
    return size_t(std::ceil(std::abs(a.x - b.x) + std::abs(a.y - b.y))) + 1;
}
struct Projected {
    QJsonArray lines, triangles, sourceCredits;
};
Projected project(const Geometry &geo, const View &view, const Document &doc,
                  const std::function<bool()> &canceled) {
    Projected result;
    MeasuredLines visible;
    try {
        visible = measuredHiddenLines(view.page, geo.edges, geo.triangles);
    } catch (const std::runtime_error &) {
        geometryBudget(false);
    }
    SourceCredits credits;
    std::set<const TerrainDemSource *> credited;
    std::set<Id> creditBodies;
    size_t creditBytes{};
    auto credit = [&](Id body) {
        if (!creditBodies.insert(body).second)
            return;
        const auto *dem = demSourceOf(doc, body);
        if (!dem || !credited.insert(dem).second)
            return;
        const auto count = credits.notices().size();
        credits.add(*dem);
        if (credits.notices().size() != count) {
            creditBytes += credits.notices().back().size();
            geometryBudget(creditBytes <= size_t(maxMetadataBytes));
        }
    };
    size_t work{};
    for (const auto &line : visible.lines) {
        checkCanceled(canceled);
        if (const auto clipped = canvasLine(line, view)) {
            const auto [a, b] = *clipped;
            work += lineCoverage(a, b);
            geometryBudget(work <= maxRasterCoverage);
            result.lines.append(QJsonArray{a.x, a.y, b.x, b.y});
            credit(geo.edgeBodies.at(line.source));
        }
    }
    // Visible lines are already occluded. Send triangles only when at least one cap reaches
    // the canvas, so the raster helper can depth-test that fill against opaque surfaces.
    const bool visibleFill = [&] {
        for (size_t i = 0; i < geo.triangles.size(); ++i) {
            checkCanceled(canceled);
            if (geo.fills[i] && canvasPolygon(geo.triangles[i], view).size() >= 3)
                return true;
        }
        return false;
    }();
    if (visibleFill) {
        for (size_t i = 0; i < geo.triangles.size(); ++i) {
            checkCanceled(canceled);
            const auto poly = canvasPolygon(geo.triangles[i], view);
            for (size_t j = 2; j < poly.size(); ++j) {
                const auto [a, b, c] = std::array{poly[0], poly[j - 1], poly[j]};
                if (std::abs(cross2(b - a, c - a)) < 1e-12)
                    continue;
                work += pixelBounds(a, b, c).candidates();
                geometryBudget(work <= maxRasterCoverage &&
                               result.triangles.size() < maxRasterTriangles);
                result.triangles.append(
                    QJsonArray{a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z, bool(geo.fills[i])});
                if (geo.fills[i])
                    credit(geo.triangleBodies[i]);
            }
        }
    }
    for (const auto &notice : credits.notices())
        result.sourceCredits.append(QString::fromStdString(notice));
    return result;
}

class PngSink : public QIODevice {
  public:
    PngSink() { open(QIODevice::WriteOnly); }
    QByteArray bytes;
    bool overflow = false;
    bool isSequential() const override { return true; }

  private:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 size) override {
        if (size > previewMaxPngBytes - bytes.size()) {
            overflow = true;
            return -1;
        }
        bytes.append(data, qsizetype(size));
        return size;
    }
};
struct RasterTriangle {
    Vec3 a, b, c;
    bool fill;
    PixelBounds bounds;
};
struct RasterJob {
    int width{}, height{};
    QVector<QLineF> lines;
    std::vector<RasterTriangle> triangles;
};
Vec3 rasterPoint(const QJsonArray &numbers, int first, const RasterJob &job, bool depth) {
    if (!number(numbers.at(first), 0, job.width) ||
        !number(numbers.at(first + 1), 0, job.height) ||
        (depth && !number(numbers.at(first + 2), -4 * coordinateLimit, 4 * coordinateLimit)))
        invalidJob();
    return {numbers.at(first).toDouble(), numbers.at(first + 1).toDouble(),
            depth ? numbers.at(first + 2).toDouble() : 0};
}
RasterJob decodeJob(const QByteArray &bytes) {
    if (bytes.isEmpty() || bytes.size() > previewMaxJobBytes)
        invalidJob();
    const auto json = QJsonDocument::fromJson(bytes).object();
    if (json.size() != 5 || json.value("version") != jobVersion || !json.value("lines").isArray() ||
        !json.value("triangles").isArray())
        invalidJob();
    if (!dimension(json.value("width")) || !dimension(json.value("height")))
        imageBudget(false, "image_dimensions", "Preview dimensions exceed the pixel budget");
    RasterJob job;
    job.width = json.value("width").toInt();
    job.height = json.value("height").toInt();
    imageBudget(qsizetype(job.width) * job.height <= previewMaxPixels, "image_dimensions",
                "Preview dimensions exceed the pixel budget");
    const auto lines = json.value("lines").toArray(), triangles = json.value("triangles").toArray();
    if (lines.size() > qsizetype(maxLines) || triangles.size() > maxRasterTriangles)
        invalidJob();
    job.lines.reserve(lines.size());
    job.triangles.reserve(size_t(triangles.size()));
    size_t work{};
    for (const auto &value : lines) {
        const auto line = value.toArray();
        if (line.size() != 4)
            invalidJob();
        const auto a = rasterPoint(line, 0, job, false), b = rasterPoint(line, 2, job, false);
        work += lineCoverage(a, b);
        if (work > maxRasterCoverage)
            invalidJob();
        job.lines.append(QLineF(a.x, a.y, b.x, b.y));
    }
    for (const auto &value : triangles) {
        const auto triangle = value.toArray();
        if (triangle.size() != 10 || !triangle.at(9).isBool())
            invalidJob();
        const auto a = rasterPoint(triangle, 0, job, true), b = rasterPoint(triangle, 3, job, true),
                   c = rasterPoint(triangle, 6, job, true);
        const auto bounds = pixelBounds(a, b, c);
        work += bounds.candidates();
        if (work > maxRasterCoverage || std::abs(cross2(b - a, c - a)) < 1e-12)
            invalidJob();
        job.triangles.push_back({a, b, c, triangle.at(9).toBool(), bounds});
    }
    return job;
}

void paintSectionFills(QImage &image, const RasterJob &job) {
    if (job.triangles.empty())
        return;
    std::vector<double> zbuffer(size_t(job.width) * job.height,
                                -std::numeric_limits<double>::infinity());
    for (const auto &[a, b, c, fill, bounds] : job.triangles) {
        const auto ab = b - a, ac = c - a;
        const auto area = cross2(ab, ac);
        const QRgb color = fill ? qRgb(219, 197, 149) : qRgb(255, 255, 255);
        for (int y = bounds.top; y < bounds.bottom; ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = bounds.left; x < bounds.right; ++x) {
                const auto d = Vec3{x + .5, y + .5, 0} - a;
                const auto u = cross2(d, ac) / area, v = cross2(ab, d) / area;
                if (u < -1e-10 || v < -1e-10 || 1 - u - v < -1e-10)
                    continue;
                const auto z = a.z + u * ab.z + v * ac.z;
                auto &previous = zbuffer[size_t(y) * job.width + x];
                if (z > previous + tolerance ||
                    (fill && std::abs(z - previous) <= tolerance)) {
                    previous = std::max(previous, z);
                    row[x] = color;
                }
            }
        }
    }
}
} // namespace

QJsonObject previewViewSchema() {
    const QJsonObject dimensions{{"type", "integer"}, {"minimum", 1},
                                 {"maximum", previewMaxDimension}};
    const QJsonObject coordinate{{"type", "number"}, {"minimum", -coordinateLimit},
                                 {"maximum", coordinateLimit}};
    const QJsonObject properties{
        {"projection", QJsonObject{{"type", "string"}, {"enum", QJsonArray{"plan", "front", "section"}}}},
        {"width", dimensions},
        {"height", dimensions},
        {"center", QJsonObject{{"type", "array"}, {"items", coordinate}, {"minItems", 3}, {"maxItems", 3}}},
        {"pixelsPerMetre", QJsonObject{{"type", "number"}, {"minimum", minScale}, {"maximum", maxScale},
                                       {"default", defaultScale}}},
        {"style", QJsonObject{{"type", "string"}, {"enum", QJsonArray{technical}}, {"default", technical}}},
        {"section", QJsonObject{{"type", "string"}, {"pattern", "^[1-9][0-9]{0,19}$"}}}};
    return {{"type", "object"},
            {"properties", properties},
            {"required", QJsonArray{"projection", "width", "height"}},
            {"additionalProperties", false}};
}

PreparedPreview preparePreview(const Document &snapshot, const QJsonObject &request,
                               const std::function<bool()> &canceled) {
    checkCanceled(canceled);
    const auto view = readView(snapshot, request);
    const auto geometry = captureGeometry(snapshot, view, canceled);
    const auto projected = project(geometry, view, snapshot, canceled);
    QJsonArray sections;
    for (const auto &[id, cut] : geometry.cuts)
        sections.append(sectionMetadata(snapshot, cut));
    PreparedPreview result;
    result.view = {{"projection", view.projection},
                   {"style", technical},
                   {"width", view.width},
                   {"height", view.height},
                   {"center", point(view.page.origin)},
                   {"right", point(view.page.right)},
                   {"up", point(view.page.up)},
                   {"towardEye", point(view.page.towardEye)},
                   {"pixelsPerMetre", view.scale},
                   {"cameraProjection", "orthographic"},
                   {"cameraDepthClipping", false},
                   {"widthMetres", view.width / view.scale},
                   {"heightMetres", view.height / view.scale},
                   {"retainedHalfSpace", "dot(normal,point)+offset>=0"},
                   {"sections", sections}};
    if (view.section)
        result.view.insert("section", QString::number(view.section));
    if (!projected.sourceCredits.empty())
        result.view.insert("sourceCredits", projected.sourceCredits);
    result.omissions = geometry.omissions;
    const QJsonDocument metadata(QJsonObject{{"view", result.view}, {"omissions", result.omissions}});
    geometryBudget(metadata.toJson(QJsonDocument::Compact).size() <= maxMetadataBytes);
    checkCanceled(canceled);
    const QJsonDocument job(QJsonObject{{"version", jobVersion},
                                       {"width", view.width},
                                       {"height", view.height},
                                       {"lines", projected.lines},
                                       {"triangles", projected.triangles}});
    result.job = job.toJson(QJsonDocument::Compact);
    geometryBudget(result.job.size() <= previewMaxJobBytes);
    checkCanceled(canceled);
    return result;
}

PreviewRaster rasterPreview(const QByteArray &bytes) {
    const auto job = decodeJob(bytes);
    QImage image(job.width, job.height, QImage::Format_RGB32);
    if (image.isNull())
        throw PreviewError("RENDER_FAILED", "invalid_helper_reply", "Preview raster allocation failed");
    image.setColorSpace(QColorSpace(QColorSpace::SRgb));
    image.fill(Qt::white);
    paintSectionFills(image, job);
    if (!job.lines.empty()) {
        QPainter painter(&image);
        if (!painter.isActive())
            throw PreviewError("RENDER_FAILED", "invalid_helper_reply", "Preview raster painting failed");
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(32, 32, 32), 1, Qt::SolidLine, Qt::FlatCap));
        painter.drawLines(job.lines);
    }
    PngSink sink;
    const bool encoded = image.save(&sink, "PNG");
    imageBudget(!sink.overflow, "image_bytes", "Preview PNG exceeds the image byte budget");
    if (!encoded || sink.bytes.isEmpty())
        throw PreviewError("RENDER_FAILED", "invalid_helper_reply", "Preview PNG encoding failed");
    const auto sha256 = QCryptographicHash::hash(sink.bytes, QCryptographicHash::Sha256).toHex();
    return {std::move(sink.bytes), QString::fromLatin1(sha256), job.width, job.height};
}
} // namespace sketchy
