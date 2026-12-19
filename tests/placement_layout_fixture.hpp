#pragma once
#include "core/components.hpp"
#include "core/groups.hpp"
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <limits>
#include <set>

namespace sketchy::layout_test {
inline void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

inline void near(double actual, double expected, const char *message) {
    check(std::abs(actual - expected) < 1e-9, message);
}

inline Id box(Document &doc, double width, double depth, double height) {
    const auto body = doc.addFace({{{0, 0, 0}, {width, 0, 0}, {width, depth, 0}, {0, depth, 0}}});
    doc.extrude(body, doc.bodies().at(body)->surface.faces.begin()->first, height);
    return body;
}

struct CabinetLayout {
    Document doc;
    Id frame{};
    std::array<Id, 3> cabinets{};

    CabinetLayout() {
        for (std::size_t i = 0; i < cabinets.size(); ++i) {
            const auto body = box(doc, std::array{1.2, 1.6, 2.1}[i], std::array{.7, .8, .95}[i],
                                  std::array{1.0, 1.3, 1.1}[i]);
            cabinets[i] = createComponent(doc, body, "Cabinet " + std::to_string(i + 1)).instance;
        }

        frame = createGroup(doc, placements(), "Rotated kitchen");
        doc.transform(cabinets[0], Transform::translation({0, .5, 0}), frame);
        doc.transform(cabinets[1], Transform::translation({3.6, 2, .4}) *
                                       Transform::rotation({0, 0, 1}, std::acos(0.0)), frame);
        doc.transform(cabinets[2], Transform::translation({9, -.4, 0}), frame);
        doc.transform(frame, Transform::translation({27, -42, 3}) *
                                 Transform::rotation({0, 0, 1}, .63));
    }

    std::set<Id> placements() const { return {cabinets.begin(), cabinets.end()}; }

    QJsonObject distribution() const {
        return {{"command", "layout.distribute"},
                {"placements", QJsonArray{QString::number(cabinets[2]), QString::number(cabinets[1]),
                                          QString::number(cabinets[0])}},
                {"frame", QString::number(frame)}, {"axis", "x"},
                {"start", QString::number(cabinets[0])}, {"end", QString::number(cabinets[2])}};
    }

    QJsonObject alignment(const char *alignment = "center") const {
        return {{"command", "layout.align"}, {"placements", distribution().value("placements")},
                {"frame", QString::number(frame)}, {"axis", "y"},
                {"alignment", alignment}, {"anchor", QString::number(cabinets[0])}};
    }

    std::pair<double, double> extent(const Document &model, Id root, int axis) const {
        const auto relative = model.worldTransform(frame).inverse();
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (const auto &[canonical, member] : model.instances().at(root)->members) {
            for (const auto &triangle : model.worldTriangles(member)) {
                for (const auto corner : {triangle.a, triangle.b, triangle.c}) {
                    const auto p = relative.point(corner);
                    const auto value = std::array{p.x, p.y, p.z}[axis];
                    low = std::min(low, value);
                    high = std::max(high, value);
                }
            }
        }
        return {low, high};
    }

    void checkGaps(const Document &model) const {
        const auto left = extent(model, cabinets[0], 0);
        const auto middle = extent(model, cabinets[1], 0);
        const auto right = extent(model, cabinets[2], 0);
        near(left.second, 1.2, "Start cabinet's high edge remains fixed");
        near(right.first, 9, "End cabinet's low edge remains fixed");
        near(middle.first, 4.7, "Middle cabinet has the expected new extent");
        near(middle.second - middle.first, .8, "Individually rotated cabinet retains its width");
        near(middle.first - left.second, 3.5, "First gap matches the free-span calculation");
        near(right.first - middle.second, 3.5, "Second gap matches the first");
    }
};
} // namespace sketchy::layout_test
