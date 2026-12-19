#include "app/viewport.hpp"
#include "app/unit_display.hpp"
#include "core/wall_rooms.hpp"
#include <QPainter>
#include <algorithm>
#include <numeric>

namespace sketchy {
namespace {
// Sample between vertex heights so crossings are unambiguous and a concave room's label
// stays in an interior interval even when the polygon centroid is outside.
std::optional<Vec3> labelAnchor(const WallRoom &room) {
    std::vector<double> levels;
    for (const auto &point : room.footprint)
        levels.push_back(point.y);
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
    std::optional<Vec3> anchor;
    double bestClearance = 0;
    std::vector<double> crossings;
    for (std::size_t row = 1; row < levels.size(); ++row) {
        const auto y = std::midpoint(levels[row - 1], levels[row]);
        crossings.clear();
        auto previous = room.footprint.back();
        for (const auto &point : room.footprint) {
            if ((previous.y > y) != (point.y > y))
                crossings.push_back(std::lerp(previous.x, point.x,
                                              (y - previous.y) / (point.y - previous.y)));
            previous = point;
        }
        std::sort(crossings.begin(), crossings.end());
        for (std::size_t col = 1; col < crossings.size(); col += 2) {
            const auto clearance = std::min(crossings[col] - crossings[col - 1],
                                            levels[row] - levels[row - 1]);
            if (clearance > bestClearance) {
                bestClearance = clearance;
                anchor = Vec3{std::midpoint(crossings[col - 1], crossings[col]), y, room.level};
            }
        }
    }
    return anchor;
}
} // namespace

QString wallRoomDiagnosticTitle(WallRoomDiagnosticKind kind) {
    switch (kind) {
    case WallRoomDiagnosticKind::OpenBoundary:
        return "Open boundary";
    case WallRoomDiagnosticKind::InvalidGraph:
        return "Invalid wall graph";
    case WallRoomDiagnosticKind::AmbiguousBoundary:
        return "Ambiguous boundary";
    case WallRoomDiagnosticKind::UnsupportedHole:
        return "Unsupported room hole";
    }
    return "Room diagnostic";
}

std::shared_ptr<const WallRoomPlan> Viewport::disclosedWallRooms() {
    if (hasAssistantPreview())
        return {};
    if (!doc_.isCurrentSnapshot(wallRoomStamp_) || wallRoomRevision_ != doc_.revision()) {
        std::shared_ptr<const WallRoomPlan> plan;
        std::vector<std::optional<Vec3>> anchors;
        if (doc_.wallGraph()) {
            plan = std::make_shared<const WallRoomPlan>(deriveWallRooms(doc_));
            anchors.reserve(plan->rooms.size());
            for (const auto &room : plan->rooms)
                anchors.push_back(labelAnchor(room));
        }
        wallRoomPlan_ = std::move(plan);
        wallRoomAnchors_ = std::move(anchors);
        wallRoomStamp_ = doc_.saveStamp();
        wallRoomRevision_ = doc_.revision();
    }
    return wallRoomPlan_;
}

void Viewport::paintWallRooms(QPainter &painter, const QMatrix4x4 &transform, int top) {
    paintedWallRoomLabels_.clear();
    if (benchmarkTriangles_ || selection_.context() || clipPlane_ || !doc_.activeSections().empty())
        return;
    const auto plan = disclosedWallRooms();
    if (!plan)
        return;

    const QRect available(20, top, width() - 40, hudBottom() - top - 92);
    if (available.isEmpty())
        return;
    const auto metrics = painter.fontMetrics();
    std::vector<QRect> occupied;
    auto paintChip = [&](const QString &text, const QRect &box, bool warning) {
        if (!available.contains(box) ||
            std::ranges::any_of(occupied, [&](const auto &other) { return box.intersects(other); }))
            return;
        painter.setPen(warning ? colors_.warning : colors_.border);
        painter.setBrush(warning ? colors_.warningSurface : colors_.surface);
        painter.drawRoundedRect(box, 4, 4);
        painter.setPen(warning ? colors_.warning : colors_.ink);
        painter.drawText(box, Qt::AlignCenter, text);
        occupied.push_back(box.adjusted(-3, -3, 3, 3));
        paintedWallRoomLabels_.push_back(text);
    };

    painter.save();
    std::map<WallRoomDiagnosticKind, int> diagnosticCounts;
    for (const auto &diagnostic : plan->diagnostics)
        ++diagnosticCounts[diagnostic.kind];
    int diagnosticY = available.top();
    for (const auto &[kind, count] : diagnosticCounts) {
        const auto text = metrics.elidedText(
            "Rooms · " + wallRoomDiagnosticTitle(kind) +
                (count > 1 ? QString(" (%1)").arg(count) : QString{}),
            Qt::ElideRight, std::max(0, available.width() - 16));
        const QRect box(available.left(), diagnosticY, metrics.horizontalAdvance(text) + 16,
                        metrics.height() + 8);
        paintChip(text, box, true);
        diagnosticY += box.height() + 4;
    }
    for (std::size_t index = 0; index < plan->rooms.size(); ++index) {
        const auto &room = plan->rooms[index];
        const auto &anchor = wallRoomAnchors_[index];
        if (!anchor)
            continue;
        std::set<Id> walls;
        for (const auto &span : room.boundary)
            walls.insert(span.wall);
        if (std::ranges::any_of(walls, [&](Id wall) {
                return selection_.hidden(doc_, {wall, SelectionKind::Body, 0});
            }))
            continue;
        const auto point = *anchor - renderOrigin_;
        const auto clip = transform * QVector4D(float(point.x), float(point.y), float(point.z), 1);
        if (clip.w() <= 0 || std::abs(clip.z()) > clip.w() ||
            std::abs(clip.x()) > clip.w() || std::abs(clip.y()) > clip.w())
            continue;
        const auto ndc = clip.toVector3DAffine();
        const QPoint center(qRound((ndc.x() + 1) * width() / 2),
                            qRound((1 - ndc.y()) * height() / 2));
        const auto area = displayMeasure(std::abs(room.signedNetArea), 2, doc_.displayUnits(),
                                         doc_.displayPrecision());
        const auto text = QString("%1 · %2 · %3 walls")
                              .arg(QString::fromStdString(room.name), area)
                              .arg(walls.size());
        QRect box(QPoint{}, QSize(metrics.horizontalAdvance(text) + 16, metrics.height() + 8));
        box.moveCenter(center);
        paintChip(text, box, false);
    }
    painter.restore();
}
} // namespace sketchy
