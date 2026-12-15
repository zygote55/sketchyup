#pragma once
#include "core/component_parameters.hpp"

namespace sketchy::test {
struct WallOpeningFixture {
    Id door{}, window{}, sibling{};
};

inline WallOpeningFixture createWallOpeningFixture(Document &doc) {
    const auto placement = [&](const char *name, double width, double height) {
        const auto source =
            doc.addFace({{{0, 0, 0}, {width, 0, 0}, {width, height, 0}, {0, height, 0}}}, name);
        const auto created = createComponent(doc, source, name);
        const Id member = created.movedGeometry.at(source);
        const Id face =
            doc.definitions().at(created.definition)->members.at(member)->surface.faces.begin()->first;
        setComponentGlue(doc, created.definition,
                         ComponentGlue{member, face, {width / 2, height / 2, 0}, {1, 0, 0}, true});
        return std::pair{created, member};
    };

    const auto [door, member] = placement("Door profile", .9, 2.1);
    defineComponentParameter(doc, door.definition,
                             {"width", "Width", ParameterType::Length, ComponentParameterMode::Input,
                              "0.9 m", .6, 3., .05, {}});
    driveComponent(doc, door.definition, 0,
                   {ComponentDriverKind::Stretch, member, "width", ComponentAxis::X, .45, 1, {}, {}});
    const Id sibling =
        placeComponent(doc, door.definition, Transform::translation({20, 0, 0})).instance;
    const auto [window, windowMember] = placement("Window profile", 1., 1.2);
    return {door.instance, window.instance, sibling};
}
} // namespace sketchy::test
