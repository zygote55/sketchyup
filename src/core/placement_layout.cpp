#include "core/placement_layout.hpp"
#include "core/locked_entity_error.hpp"
#include <algorithm>
#include <limits>
#include <numeric>

namespace sketchy {
namespace {
struct Extent {
    double low{std::numeric_limits<double>::infinity()};
    double high{-std::numeric_limits<double>::infinity()};
};

Vec3 axisVector(LayoutAxis axis) {
    switch (axis) {
    case LayoutAxis::X:
        return {1, 0, 0};
    case LayoutAxis::Y:
        return {0, 1, 0};
    case LayoutAxis::Z:
        return {0, 0, 1};
    }
    throw std::runtime_error("Unknown placement layout axis");
}

Transform inverseBasis(Transform transform) {
    transform.m[12] = transform.m[13] = transform.m[14] = 0;
    return transform.inverse();
}

class Layout {
  public:
    Layout(const Document &doc, const std::set<Id> &placements, LayoutFrame frame, Id fixed,
           Id otherFixed = 0)
        : doc_(doc) {
        if (placements.size() > maxLayoutPlacements)
            throw std::runtime_error("Layout accepts at most 10000 placements");
        if (doc.componentDraft())
            throw std::runtime_error("Layout operates on scene placements outside component edit mode");

        const auto &bodies = doc.bodies();
        const auto &hosted = doc.hostedComponents();
        if (frame.context && !bodies.contains(frame.context))
            throw std::runtime_error("Layout frame #" + std::to_string(frame.context) +
                                     " does not exist");
        Transform toAncestor;
        for (auto id = frame.context;; id = bodies.at(id)->parent) {
            frameAncestors_.emplace(id, toAncestor);
            if (!id)
                break;
            if (placements.contains(id) && id != fixed && id != otherFixed)
                throw std::runtime_error("The layout frame must stay fixed");
            toAncestor = bodies.at(id)->transform * toAncestor;
        }
        axis_ = axisVector(frame.axis);
        axisScale_ = length(toAncestor.vector(axis_));

        const auto validate = [&](Id id) {
            if (bodies.at(id)->locked)
                throw LockedEntityError("Layout cannot include a locked placement or its contents");
            if (hosted.hosts.contains(id) || hosted.attachments.contains(id))
                throw std::runtime_error("Layout cannot include a host or attached placement");
        };
        for (const auto id : placements) {
            if (!bodies.contains(id))
                throw std::runtime_error("Layout placement #" + std::to_string(id) +
                                         " does not exist");
            validate(id);
            if (bodies.at(id)->terrainTile)
                throw std::runtime_error("A terrain tile is not an independent placement");
            for (auto parent = bodies.at(id)->parent; parent; parent = bodies.at(parent)->parent) {
                if (placements.contains(parent))
                    throw std::runtime_error("Layout placements cannot contain one another");
                if (doc.instances().contains(parent))
                    throw std::runtime_error("Layout requires placements outside component definitions");
                validate(parent);
            }
        }

        std::multimap<Id, Id> children;
        for (const auto &[id, body] : bodies)
            if (body->parent)
                children.emplace(body->parent, id);

        for (const auto id : placements) {
            auto &extent = extents_[id];
            std::vector<Id> pending{id};
            while (!pending.empty()) {
                const auto member = pending.back();
                pending.pop_back();
                validate(member);
                const auto &body = *bodies.at(member);
                // Project the actual corners using only the branches below the common ancestor.
                const auto [memberToAncestor, frameToAncestor] = toCommonAncestor(member);
                const auto inverse = inverseBasis(frameToAncestor);
                const auto origin = dot(axis_, inverse.vector(memberToAncestor.point({}) -
                                                              frameToAncestor.point({})));
                const auto include = [&](Vec3 point) {
                    const auto coordinate =
                        origin + dot(axis_, inverse.vector(memberToAncestor.vector(point)));
                    extent.low = std::min(extent.low, coordinate);
                    extent.high = std::max(extent.high, coordinate);
                };
                for (const auto &[vertex, point] : body.surface.vertices)
                    include(point);
                if (body.referenceImage)
                    for (const auto point : referenceImageCorners(*body.referenceImage, {}))
                        include(point);

                const auto [first, last] = children.equal_range(member);
                for (auto child = first; child != last; ++child)
                    pending.push_back(child->second);
            }
            if (!std::isfinite(extent.low) || !std::isfinite(extent.high))
                throw std::runtime_error("Layout requires finite geometry on every placement");
        }
    }

    const Extent &extent(Id id) const { return extents_.at(id); }
    double axisTolerance() const { return tolerance / axisScale_; }

    void move(Edit &edit, Id id, double offset) const {
        // A repeated layout at the model tolerance should produce no history entry.
        if (std::abs(offset) <= axisTolerance())
            return;
        const auto &bodies = doc_.bodies();
        const auto before = bodies.at(id);
        const auto [parentToAncestor, frameToAncestor] = toCommonAncestor(before->parent);
        const auto localDelta =
            inverseBasis(parentToAncestor).vector(frameToAncestor.vector(axis_)) * offset;
        auto after = std::make_shared<Body>(*before);
        after->transform.m[12] += localDelta.x;
        after->transform.m[13] += localDelta.y;
        after->transform.m[14] += localDelta.z;
        if (after->transform != before->transform)
            edit.changes.push_back({id, before, after});
    }

  private:
    std::pair<Transform, Transform> toCommonAncestor(Id id) const {
        Transform toAncestor;
        auto frame = frameAncestors_.find(id);
        while (frame == frameAncestors_.end()) {
            const auto &body = *doc_.bodies().at(id);
            toAncestor = body.transform * toAncestor;
            id = body.parent;
            frame = frameAncestors_.find(id);
        }
        return {toAncestor, frame->second};
    }

    const Document &doc_;
    std::map<Id, Transform> frameAncestors_;
    Vec3 axis_;
    double axisScale_{};
    std::map<Id, Extent> extents_;
};

double edge(Extent extent, LayoutAlignment alignment) {
    switch (alignment) {
    case LayoutAlignment::Minimum:
        return extent.low;
    case LayoutAlignment::Center:
        return std::midpoint(extent.low, extent.high);
    case LayoutAlignment::Maximum:
        return extent.high;
    }
    throw std::runtime_error("Unknown placement alignment");
}
} // namespace

ChangeReport alignPlacements(Document &doc, const std::set<Id> &placements, LayoutFrame frame,
                             Id anchor, LayoutAlignment alignment) {
    if (placements.size() < 2 || !placements.contains(anchor))
        throw std::runtime_error("Alignment requires two or more placements and a selected anchor");
    const Layout layout(doc, placements, frame, anchor);
    const auto position = edge(layout.extent(anchor), alignment);
    Edit edit{"Align placements", {}};
    for (const auto id : placements)
        if (id != anchor)
            layout.move(edit, id, position - edge(layout.extent(id), alignment));
    return edit.changes.empty() ? ChangeReport{} : doc.apply(std::move(edit), doc.revision());
}

ChangeReport distributePlacements(Document &doc, const std::set<Id> &placements, LayoutFrame frame,
                                  Id start, Id end) {
    if (placements.size() < 3 || start == end || !placements.contains(start) ||
        !placements.contains(end))
        throw std::runtime_error("Spacing requires three or more placements and distinct selected ends");
    const Layout layout(doc, placements, frame, start, end);
    std::vector<Id> interior;
    long double occupied = 0;
    for (const auto id : placements)
        if (id != start && id != end) {
            interior.push_back(id);
            const auto [low, high] = layout.extent(id);
            occupied += static_cast<long double>(high) - low;
        }
    std::sort(interior.begin(), interior.end(), [&](Id a, Id b) {
        return std::pair{layout.extent(a).low, a} < std::pair{layout.extent(b).low, b};
    });
    // Start each tie group at its lowest coordinate. A tolerance comparison inside
    // the sort would make the ordering nontransitive.
    for (auto group = interior.begin(); group != interior.end();) {
        const auto low = layout.extent(*group).low;
        auto next = std::find_if(group + 1, interior.end(), [&](Id id) {
            return layout.extent(id).low - low > layout.axisTolerance();
        });
        std::sort(group, next);
        group = next;
    }

    const auto first = layout.extent(start).high;
    const auto last = layout.extent(end).low;
    const auto free = static_cast<long double>(last) - first - occupied;
    const auto rounding = 8 * std::numeric_limits<double>::epsilon() *
                          (std::abs(first) + std::abs(last) + occupied);
    // A deficit within numerical or model precision is a zero-gap fit.
    if (free < -std::max<long double>(layout.axisTolerance(), rounding))
        throw std::runtime_error("The fixed ends leave too little space for the selected placements");
    const auto gap = std::max(0.L, free) / (placements.size() - 1);
    auto position = first + gap;
    Edit edit{"Distribute placement gaps", {}};
    for (const auto id : interior) {
        const auto [low, high] = layout.extent(id);
        layout.move(edit, id, static_cast<double>(position - low));
        position += (static_cast<long double>(high) - low) + gap;
    }
    return edit.changes.empty() ? ChangeReport{} : doc.apply(std::move(edit), doc.revision());
}
} // namespace sketchy
