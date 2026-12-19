#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "core/wall_commands.hpp"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QLocale>
#include <QTimer>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <algorithm>
#include <iostream>

using namespace sketchy;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
QTreeWidgetItem *roomDisclosure(QTreeWidget &tree) {
    for (int i = 0; i < tree.topLevelItemCount(); ++i)
        if (tree.topLevelItem(i)->text(0) == "Authored rooms")
            return tree.topLevelItem(i);
    return nullptr;
}
void checkReadOnly(QTreeWidgetItem &row) {
    const auto controls = Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled |
                          Qt::ItemIsDropEnabled | Qt::ItemIsUserCheckable;
    check(!(row.flags() & controls) && !row.data(0, Qt::UserRole).isValid(),
          "Room disclosure row is read-only and has no model ID");
    for (int i = 0; i < row.childCount(); ++i)
        checkReadOnly(*row.child(i));
}
void frame(Viewport &view) {
    check(!view.grabFramebuffer().isNull() && view.rendererReady() &&
              view.renderStats().glError == 0,
          "Room labels painted in a valid viewport");
}
bool hasLabel(const Viewport &view, const QString &text) {
    return std::ranges::any_of(view.paintedWallRoomLabels(),
                               [&](const auto &label) { return label.contains(text); });
}
void checkRooms(Viewport &view, QTreeWidget &tree, Id divider, QStringList expectedAreas) {
    frame(view);
    auto *rooms = roomDisclosure(tree);
    check(rooms && rooms->childCount() == expectedAreas.size(), "Outliner contains derived rooms");
    checkReadOnly(*rooms);
    QStringList areas;
    for (int i = 0; i < rooms->childCount(); ++i) {
        const auto *room = rooms->child(i);
        areas.push_back(room->text(1));
        check(hasLabel(view, room->text(0) + " · " + room->text(1) + " · 4 walls"),
              "Viewport label shows current area and wall count");
        check(room->childCount() == 4, "Outliner shows four room boundary sides");
        const auto dividerSide = QString("Wall #%1 · %2 side").arg(divider).arg(
            room->text(1) == "22.04 m²" ? "left" : "right");
        QString member;
        for (int j = 0; j < room->childCount(); ++j)
            if (room->child(j)->text(0).startsWith(QString("Wall #%1 · ").arg(divider)))
                member = room->child(j)->text(0);
        check(!member.isEmpty(), "Both rooms disclose membership of the same divider");
        if (room->text(1) == "22.04 m²" || room->text(1) == "33.64 m²")
            check(member == dividerSide,
                  "The two rooms use opposite finished sides of the divider");
    }
    areas.sort();
    expectedAreas.sort();
    check(areas == expectedAreas, "Outliner areas match the finished boundaries");
}
} // namespace
int main(int argc, char **argv) {
    QTemporaryDir settings;
    if (!settings.isValid())
        return 2;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    qputenv("XDG_DATA_HOME", settings.path().toUtf8());
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    setDefaultViewportFormat(format);
    QApplication app(argc, argv);
    app.setOrganizationName("SketchyUp");
    app.setApplicationName("SketchyUp");
    QLocale::setDefault(QLocale::c());
    try {
        Window window;
        auto &doc = window.document();
        auto &view = *window.viewport();
        auto *tree = window.findChild<QTreeWidget *>("outlinerTree");
        check(tree, "Native Outliner is present");
        window.resize(1440, 900);
        window.show();
        check(QTest::qWaitForWindowExposed(&window), "Room test window exposed");
        frame(view);
        check(!roomDisclosure(*tree) && view.paintedWallRoomLabels().isEmpty(),
              "Documents without an authored graph have no room disclosure");

        doc.setDisplayUnits(DisplayUnit::Meters, 2);
        const Id south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
        const auto first = doc.wallGraph()->walls.at(south);
        emit view.changed();
        view.standardView(1);
        view.fit();
        frame(view);
        const auto *open = roomDisclosure(*tree);
        check(open && open->childCount() == 2 && open->child(0)->text(0) == "Open boundary" &&
                  hasLabel(view, "Open boundary"),
              "Open authored wall ends are disclosed in both views");

        const Id east = createWall(doc, first.end, WallPointNode{10, 6}, .2);
        const Id north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{0, 6}, .2);
        createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
        const Id divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
        emit view.changed();
        view.fit();
        const QStringList original{"22.04 m²", "33.64 m²"}, revised{"27.84 m²", "27.84 m²"};
        checkRooms(view, *tree, divider, original);
        check(!view.pick(view.project({2, 3, 0})).first,
              "Room label supplies no selectable viewport geometry");
        const auto plan = view.disclosedWallRooms();
        check(plan && view.disclosedWallRooms() == plan, "Same snapshot reuses the derived result");
        const auto raster = view.renderRaster({960, 640});
        const auto draft = std::make_shared<const Document::PreparedEdit>(
            doc.prepareEdit([&](Document &candidate) { slideWall(candidate, divider, -1); }));
        view.setAssistantPreview(draft);
        check(!roomDisclosure(*tree), "Outliner hides live rooms before the preview is painted");
        bool opened = false;
        {
            QObject guard;
            QTimer::singleShot(0, &guard, [&] {
                if (auto *dialog = window.findChild<QDialog *>("wallPlanDialog")) {
                    opened = true;
                    dialog->reject();
                }
            });
            window.findChild<QAction *>("wall.plan")->trigger();
        }
        check(!opened && view.hasAssistantPreview(), "Wall editor must respect the assistant preview");
        frame(view);
        check(!roomDisclosure(*tree) && view.paintedWallRoomLabels().isEmpty(),
              "Room labels are hidden during preview");
        check(raster == view.renderRaster(raster.size()),
              "Image export is independent of room and preview overlays");
        view.setAssistantPreview({});
        check(roomDisclosure(*tree), "Outliner restores rooms without a paint pass");
        checkRooms(view, *tree, divider, original);
        doc.applyPrepared(*draft);
        emit view.changed();
        checkRooms(view, *tree, divider, revised);
        window.findChild<QAction *>("edit.undo")->trigger();
        checkRooms(view, *tree, divider, original);
        window.findChild<QAction *>("edit.redo")->trigger();
        checkRooms(view, *tree, divider, revised);

        // Two different drafts can share both identity and revision. A replaced snapshot
        // must still invalidate room derivation before a repaint or a panel refresh.
        Document branch = doc.readSnapshot();
        Viewport branchView(branch);
        auto otherBranch = branch.readSnapshot();
        slideWall(branch, divider, 1);
        slideWall(otherBranch, divider, -1);
        const auto firstPlan = branchView.disclosedWallRooms();
        check(branch.identity() == otherBranch.identity() &&
                  branch.revision() == otherBranch.revision(),
              "Replacement fixture shares the cached identity and revision");
        branch = std::move(otherBranch);
        check(firstPlan && branchView.disclosedWallRooms() != firstPlan,
              "Equal identity and revision do not keep stale room results");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Authored room label tests passed\n";
}
