#include "core/model.hpp"
#include "core/sections.hpp"
#include "io/preview_projection.hpp"
#include <QColorSpace>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <iostream>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, const char *message) {
    check(std::isfinite(actual) && std::abs(actual - expected) < 1e-7, message);
}
template <class Call>
void refuses(Call call, const char *code, const char *reason) {
    try {
        call();
    } catch (const PreviewError &e) {
        check(e.code == QString::fromLatin1(code) && e.reason == QString::fromLatin1(reason),
              "Preview refusal has the expected code and reason");
        return;
    }
    throw std::runtime_error("Expected preview to refuse");
}
QJsonObject request(const char *projection, int width = 64, int height = 64) {
    return {{"projection", QString::fromLatin1(projection)}, {"width", width}, {"height", height},
            {"pixelsPerMetre", 16}};
}
QJsonObject job(const PreparedPreview &preview) {
    check(preview.job.size() <= previewMaxJobBytes, "Private job fits its budget");
    return QJsonDocument::fromJson(preview.job).object();
}
bool hasLine(const QJsonArray &lines, double ax, double ay, double bx, double by) {
    for (const auto &value : lines) {
        const auto line = value.toArray();
        const auto matches = [&](int i, double x, double y) {
            return std::abs(line.at(i).toDouble() - x) < 1e-7 &&
                   std::abs(line.at(i + 1).toDouble() - y) < 1e-7;
        };
        if ((matches(0, ax, ay) && matches(2, bx, by)) ||
            (matches(0, bx, by) && matches(2, ax, ay)))
            return true;
    }
    return false;
}
void projectionAndFraming() {
    Document doc;
    const auto body = doc.addWire(0, {0, 0, 0}, {1, 1, 2});
    const auto frozen = doc.readSnapshot();
    doc.transform(body, Transform::translation({1, 0, 0}));
    const auto plan = preparePreview(frozen, request("plan"));
    const auto planLines = job(plan).value("lines").toArray();
    check(planLines.size() == 1 && hasLine(planLines, 32, 32, 48, 16),
          "Plan looks from +Z, keeps X to the right and puts +Y above center");
    const auto front = preparePreview(frozen, request("front"));
    const auto frontLines = job(front).value("lines").toArray();
    check(frontLines.size() == 1 && hasLine(frontLines, 32, 32, 48, 0),
          "Front looks from -Y, retaining X across and Z up at requested scale");
    check(front.view.value("towardEye") == QJsonArray{0, -1, 0},
          "Front metadata identifies the axis toward the eye");
    check(hasLine(job(preparePreview(doc, request("plan"))).value("lines").toArray(), 48, 32, 64, 16),
          "A newer snapshot sees its own transform");

    auto centered = request("plan", 48, 16);
    centered.insert("center", QJsonArray{1, 1, 2});
    const auto cropped = job(preparePreview(frozen, centered)).value("lines").toArray();
    check(hasLine(cropped, 16, 16, 24, 8), "Image viewport crops without refitting the camera");

    auto tiny = request("plan", 1, 1024);
    const auto onePixel = preparePreview(frozen, tiny);
    check(hasLine(job(onePixel).value("lines").toArray(), .5, 512, 1, 511.5),
          "Thin image retains the requested camera and clips to true width");
    const auto thinPng = rasterPreview(onePixel.job);
    check(thinPng.width == 1 && thinPng.height == 1024, "Extreme aspect is preserved in PNG");
}
void occlusionAndClipping() {
    Document doc;
    doc.addWire(0, {-2, 0, 0}, {2, 0, 0});
    doc.addFace({{{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}});
    auto plan = preparePreview(doc, request("plan", 80, 64));
    auto lines = job(plan).value("lines").toArray();
    check(hasLine(lines, 8, 32, 24, 32) && hasLine(lines, 56, 32, 72, 32),
          "An opaque foreground face removes the hidden middle of the wire");
    check(lines.size() == 6, "Only visible wire pieces and the four face boundary edges survive");

    const auto cut = createSection(doc, "Through wire", 0, {{1, 0, 0}, 0});
    setActiveSection(doc, 0, cut);
    plan = preparePreview(doc, request("plan", 80, 64));
    lines = job(plan).value("lines").toArray();
    check(hasLine(lines, 56, 32, 72, 32) && !hasLine(lines, 8, 32, 24, 32),
          "An active model section clips the wire independently of occlusion");
    check(plan.omissions.value("unfilledSectionContours").toInt() == 1,
          "An open clipped sheet reports that its contour could not be filled");
}
void sectionAndPng() {
    Document doc;
    const auto body = doc.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}}});
    doc.extrude(body, doc.bodies().at(body)->surface.faces.begin()->first, 2);
    const auto cut = createSection(doc, "Cut", 0, {{0, 1, 0}, -1});
    auto section = request("section");
    section.insert("section", QString::number(cut));
    section.insert("center", QJsonArray{1, 1, 1});
    const auto stamp = doc.saveStamp();
    const auto preview = preparePreview(doc, section);
    check(doc.isCurrentSnapshot(stamp) && doc.activeSections().empty(),
          "Section preview leaves section activation and source revision alone");
    const auto metadata = preview.view.value("sections").toArray().at(0).toObject();
    check(metadata.value("id") == QString::number(cut) && metadata.value("normal") == QJsonArray{0, 1, 0} &&
              metadata.value("offset") == -1 && preview.view.value("towardEye") == QJsonArray{0, -1, 0},
          "Section metadata reports the world plane and the actual camera side");
    const auto rasterJob = job(preview);
    check(rasterJob.size() == 5 && !rasterJob.contains("section"),
          "The helper receives only projected dimensions and primitives");
    int caps = 0;
    for (const auto &value : rasterJob.value("triangles").toArray()) {
        const auto triangle = value.toArray();
        if (!triangle.at(9).toBool())
            continue;
        ++caps;
        for (int i : {0, 3, 6}) {
            const auto x = triangle.at(i).toDouble(), y = triangle.at(i + 1).toDouble();
            check(x >= 16 && x <= 48 && y >= 16 && y <= 48, "Section fill projects into the cut square");
            near(triangle.at(i + 2).toDouble(), 0, "Section fill stays on the camera's center plane");
        }
    }
    check(caps >= 2, "Solid intersection has a generated section fill");

    const auto raster = rasterPreview(preview.job);
    check(raster.width == 64 && raster.height == 64 && raster.png.size() <= previewMaxPngBytes,
          "PNG receipt describes the requested dimensions and byte limit");
    const auto image = QImage::fromData(raster.png, "PNG");
    check(!image.isNull() && image.size() == QSize(64, 64) && image.colorSpace().isValid(),
          "Renderer encodes a valid color-tagged image");
    check(image.pixelColor(32, 32) == QColor(219, 197, 149) && image.pixelColor(0, 0) == Qt::white,
          "Flat section fill covers the cut with a white background outside");
    check(raster.sha256.toLatin1() == QCryptographicHash::hash(raster.png, QCryptographicHash::Sha256).toHex() &&
              rasterPreview(preview.job).png == raster.png,
          "PNG checksum matches the bytes and repeat rasterization is deterministic");

    auto disabledFill = *doc.sections().at(cut);
    disabledFill.fill = false;
    updateSection(doc, cut, disabledFill);
    const auto unfilled = preparePreview(doc, section);
    check(job(unfilled).value("triangles").toArray().isEmpty(), "A disabled cap carries no fill payload");
    check(QImage::fromData(rasterPreview(unfilled.job).png).pixelColor(32, 32) == Qt::white,
          "Disabling section fill preserves an unfilled interior");
}
void pngByteBudget() {
    // Each scanline has independently jittered short antialiased strokes. The
    // bounded private job still produces enough entropy to exceed the PNG cap.
    QJsonArray lines;
    quint32 state = 0x7c1a9e42;
    auto fraction = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return double(state & 0xffff) / 65536;
    };
    for (int y = 0; y < 1024; ++y)
        for (int x = 0; x + 11 <= 1024; x += 11) {
            const auto x1 = x + fraction(), y1 = y + fraction(), x2 = x + 7 + 4 * fraction(),
                       y2 = y + fraction();
            lines.append(QJsonArray{x1, y1, x2, y2});
        }
    const QJsonObject noisy{{"version", 1}, {"width", 1024}, {"height", 1024},
                            {"lines", lines}, {"triangles", QJsonArray{}}};
    const auto bytes = QJsonDocument(noisy).toJson(QJsonDocument::Compact);
    check(bytes.size() <= previewMaxJobBytes, "High-entropy job fits the private input budget");
    refuses([&] { rasterPreview(bytes); }, "LIMIT_EXCEEDED", "image_bytes");
}
void limitsAndCancellation() {
    Document doc;
    auto bad = request("plan", 1025);
    refuses([&] { preparePreview(doc, bad); }, "LIMIT_EXCEEDED", "image_dimensions");
    bad = request("plan", 0);
    refuses([&] { preparePreview(doc, bad); }, "LIMIT_EXCEEDED", "image_dimensions");
    bad = request("plan");
    bad.insert("width", 1.5);
    refuses([&] { preparePreview(doc, bad); }, "LIMIT_EXCEEDED", "image_dimensions");
    bad = request("plan");
    bad.insert("style", "textured");
    refuses([&] { preparePreview(doc, bad); }, "INVALID_ARGUMENT", "unsupported_style");
    bad = request("section");
    refuses([&] { preparePreview(doc, bad); }, "INVALID_ARGUMENT", "preview_section");

    const auto good = preparePreview(doc, request("plan", 1024, 1024));
    const auto maximum = rasterPreview(good.job);
    check(maximum.width == 1024 && maximum.height == 1024, "Maximum image area is permitted");
    auto corrupt = job(good);
    corrupt.insert("width", 1025);
    refuses([&] { rasterPreview(QJsonDocument(corrupt).toJson()); }, "LIMIT_EXCEEDED", "image_dimensions");
    corrupt = job(good);
    corrupt.insert("lines", QJsonArray{QJsonArray{-1, 0, 1024, 1024}});
    refuses([&] { rasterPreview(QJsonDocument(corrupt).toJson()); }, "RENDER_FAILED", "invalid_helper_reply");
    const QByteArray oversized(previewMaxJobBytes + 1, ' ');
    refuses([&] { rasterPreview(oversized); }, "RENDER_FAILED", "invalid_helper_reply");
    QJsonArray expensive;
    for (int i = 0; i < 33; ++i)
        expensive.append(QJsonArray{0, 0, 0, 1024, 0, 0, 1024, 1024, 0, true});
    corrupt = job(good);
    corrupt.insert("triangles", expensive);
    refuses([&] { rasterPreview(QJsonDocument(corrupt).toJson()); }, "RENDER_FAILED", "invalid_helper_reply");

    for (int i = 0; i < 8; ++i)
        doc.addWire(0, {0, double(i), 0}, {1, double(i), 1});
    int checks = 0;
    const auto before = doc.saveStamp();
    refuses([&] { preparePreview(doc, request("plan"), [&] { return ++checks == 6; }); },
            "RENDER_CANCELED", "canceled");
    check(checks == 6 && doc.isCurrentSnapshot(before), "Geometry preparation honors cancellation");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        projectionAndFraming();
        occlusionAndClipping();
        sectionAndPng();
        limitsAndCancellation();
        pngByteBudget();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
