#include "app/viewport.hpp"
#include <QPainter>
#include <QPainterPath>
#include <QVector4D>

namespace sketchy {
void Viewport::setClearancePair(Id first, Id second) {
    if (!first || !second) {
        if (clearanceHighlight_) {
            clearanceHighlight_.reset();
            update();
        }
        return;
    }
    auto boundsFor = [&](Id id) {
        auto bounds = bodyBounds(id);
        if (!bounds.valid) {
            const auto origin = doc_.worldTransform(id).point({});
            bounds = {origin, origin, true};
        }
        return bounds;
    };
    clearanceHighlight_ = ClearanceHighlight{doc_.saveStamp(),
                                             {boundsFor(first), boundsFor(second)}};
    update();
}

void Viewport::paintClearancePair(QPainter &p) {
    if (!clearanceHighlight_ || !isEnabled() || inspectionBusy() || hasAssistantPreview() ||
        !doc_.isCurrentSnapshot(clearanceHighlight_->stamp))
        return;

    const auto transform = matrix();
    const auto clip = [&](Vec3 point) {
        const auto local = point - renderOrigin_;
        return transform * QVector4D(local.x, local.y, local.z, 1);
    };
    const auto screen = [&](QVector4D point) -> QPointF {
        return {(1 + point.x() / point.w()) * width() / 2,
                (1 - point.y() / point.w()) * height() / 2};
    };
    p.save();
    for (int i = 0; i < 2; ++i) {
        const auto &bounds = clearanceHighlight_->bounds[i];
        std::array<QVector4D, 8> corners;
        for (int j = 0; j < int(corners.size()); ++j)
            corners[j] = clip({j & 1 ? bounds.maximum.x : bounds.minimum.x,
                               j & 2 ? bounds.maximum.y : bounds.minimum.y,
                               j & 4 ? bounds.maximum.z : bounds.minimum.z});

        QPainterPath outline;
        std::optional<QPointF> labelAnchor;
        for (int j = 0; j < int(corners.size()); ++j) {
            for (int axis : {1, 2, 4}) {
                if (j & axis)
                    continue;
                auto a = corners[j], b = corners[j | axis];
                const float nearA = a.z() + a.w(), nearB = b.z() + b.w();
                if (nearA < 0 && nearB < 0)
                    continue;
                if (nearA < 0)
                    a += (b - a) * (nearA / (nearA - nearB));
                else if (nearB < 0)
                    b += (a - b) * (nearB / (nearB - nearA));
                const auto start = screen(a), end = screen(b);
                outline.moveTo(start);
                outline.lineTo(end);
                for (auto point : {start, end})
                    if (rect().contains(point.toPoint()) &&
                        (!labelAnchor || (i ? point.y() > labelAnchor->y()
                                            : point.y() < labelAnchor->y())))
                        labelAnchor = point;
            }
        }
        p.strokePath(outline, QPen(colors_.surface, 5));
        p.strokePath(outline, QPen(colors_.selectionStroke, 2.5,
                                   i ? Qt::DashLine : Qt::SolidLine));
        if (labelAnchor) {
            const int size = std::max(20, p.fontMetrics().height() + 6);
            const auto x = std::clamp(labelAnchor->x() - size / 2., 0.,
                                      double(std::max(0, width() - size)));
            const auto y = std::clamp(labelAnchor->y() + (i ? 4. : -size - 4.), 0.,
                                      double(std::max(0, height() - size)));
            const QRectF badge(x, y, size, size);
            p.setPen(QPen(colors_.selectionStroke, 2, i ? Qt::DashLine : Qt::SolidLine));
            p.setBrush(colors_.surface);
            p.drawRoundedRect(badge, 3, 3);
            p.setPen(colors_.ink);
            p.drawText(badge, Qt::AlignCenter, i ? "B" : "A");
        }
    }
    p.restore();
}
} // namespace sketchy
