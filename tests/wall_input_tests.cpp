#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "core/wall_commands.hpp"
#include "wall_opening_fixture.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QPushButton>
#include <QTabWidget>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <iostream>

using namespace sketchy;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class T> T *widget(QWidget &parent, const char *name) {
    auto *result = parent.findChild<T *>(name);
    check(result, name);
    return result;
}

template <class F> void plan(Window &window, F edit) {
    std::exception_ptr failure;
    bool opened = false;
    QObject timerScope;
    QTimer::singleShot(50, &timerScope, [&] {
        auto *dialog = window.findChild<QDialog *>("wallPlanDialog");
        if (!dialog)
            return;
        opened = true;
        try {
            check(dialog->isVisible(), "Wall plan is visible");
            check(QTest::qWaitFor([&] { return QApplication::activeWindow() == dialog; }, 4000),
                  "Wall plan receives native keyboard focus");
            edit(*dialog);
        } catch (...) {
            failure = std::current_exception();
        }
        dialog->reject();
    });
    widget<QAction>(window, "wall.plan")->trigger();
    check(opened, "Draw action opens the wall plan");
    if (failure)
        std::rethrow_exception(failure);
}

void enter(QWidget &dialog, const char *name, const char *value) {
    auto *field = widget<QLineEdit>(dialog, name);
    field->setFocus();
    check(field->hasFocus() && !field->isReadOnly(), "Numeric wall field accepts keyboard focus");
    QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(field, value);
}

void select(QWidget &dialog, const char *name, int index) {
    auto *combo = widget<QComboBox>(dialog, name);
    combo->setFocus();
    QTest::keyClick(combo, Qt::Key_Home);
    for (int i = 0; i < index; ++i)
        QTest::keyClick(combo, Qt::Key_Down);
    check(combo->currentIndex() == index, "Wall choice is accessible by keyboard");
}

void placement(QWidget &dialog, Id id) {
    auto *combo = widget<QComboBox>(dialog, "wallPlanPlacement");
    const int index = combo->findData(QVariant::fromValue<qulonglong>(id));
    check(index >= 0, "Compatible placement appears in the opening list");
    select(dialog, "wallPlanPlacement", index);
}

QPushButton *applyButton(QWidget &dialog) { return widget<QPushButton>(dialog, "wallPlanApply"); }

QString feedback(QWidget &dialog) {
    return widget<QLabel>(dialog, "wallPlanFeedback")->text();
}

void preview(QWidget &dialog) {
    if (!QTest::qWaitFor([&] { return applyButton(dialog)->isEnabled(); }, 4000))
        throw std::runtime_error(feedback(dialog).toStdString());
}

void apply(QWidget &dialog) {
    preview(dialog);
    auto *button = applyButton(dialog);
    button->setFocus();
    QTest::keyClick(button, Qt::Key_Space);
    check(feedback(dialog) == "Edit applied.", "Keyboard applies the preview once");
}

QPoint planPoint(const QWidget &canvas, double x, double y) {
    // The fixture's two carriers occupy x=0..10 and y=-.1..6.1 after Fit plan.
    const auto scale = std::min((canvas.width() - 52.) / 10., (canvas.height() - 52.) / 6.2);
    return QPointF(canvas.width() / 2. + (x - 5) * scale,
                   canvas.height() / 2. - (y - 3) * scale).toPoint();
}

void numericWallAndStalePreview(Window &window) {
    auto &doc = window.document();
    plan(window, [&](QDialog &dialog) {
        enter(dialog, "wallPlanEndX", "0 m");
        check(QTest::qWaitFor([&] { return feedback(dialog).contains("distinct"); }, 2000),
              "An invalid numeric wall receives live feedback");
        check(!applyButton(dialog)->isEnabled() && !doc.wallGraph(),
              "An invalid preview leaves the model untouched");
        enter(dialog, "wallPlanEndX", "10 m");
        enter(dialog, "wallPlanHeight", "3.5 m");
        enter(dialog, "wallPlanElevation", "0.25 m");
        preview(dialog);
        check(!doc.wallGraph() && doc.history().total == 0,
              "A valid preview leaves the graph and undo history unchanged");
        apply(dialog);
        check(doc.wallGraph()->walls.size() == 1 && doc.wallGraph()->height == 3.5 &&
                  doc.wallGraph()->elevation == .25 && doc.history().total == 1,
              "Numeric wall input commits the wall and its level in one edit");
        check(window.viewport()->selectedBody() == doc.wallGraph()->walls.begin()->first,
              "A published wall is selected in the model");
    });

    window.viewport()->setSelection(0);
    plan(window, [&](QDialog &dialog) {
        enter(dialog, "wallPlanStartY", "8 m");
        enter(dialog, "wallPlanEndY", "8 m");
        preview(dialog);
        doc.addFace({{{20, 0, 0}, {21, 0, 0}, {20, 1, 0}}});
        QTest::mouseClick(applyButton(dialog), Qt::LeftButton);
        check(feedback(dialog).contains("document") && doc.wallGraph()->walls.size() == 1 &&
                  doc.history().total == 2,
              "A changed document rejects the staged wall without another history entry");
    });
}

void sharedWall(Window &window, Id lower, Id upper) {
    auto &doc = window.document();
    window.viewport()->setSelection(0);
    Id divider{};
    plan(window, [&](QDialog &dialog) {
        auto *canvas = widget<QWidget>(dialog, "wallPlanCanvas");
        QTest::mouseClick(canvas, Qt::LeftButton, {}, planPoint(*canvas, 4, 0));
        QTest::mouseMove(canvas, planPoint(*canvas, 4, 6));
        check(widget<QComboBox>(dialog, "wallPlanStartKind")->currentText() == "Tee",
              "Pointer snaps to a tee on the lower carrier");
        QTest::mouseClick(canvas, Qt::LeftButton, {}, planPoint(*canvas, 4, 6));
        preview(dialog);
        check(doc.wallGraph()->walls.size() == 2, "Pointer preview leaves both carriers unchanged");
        apply(dialog);
        divider = window.viewport()->selectedBody();
        const auto &wall = doc.wallGraph()->walls.at(divider);
        const auto a = std::get<WallTeeNode>(doc.wallGraph()->nodes.at(wall.start));
        const auto b = std::get<WallTeeNode>(doc.wallGraph()->nodes.at(wall.end));
        check(a.carrier == lower && b.carrier == upper && std::abs(a.station - 4) < .05 &&
                  std::abs(b.station - 4) < .05,
              "Pointer drawing binds the divider to both tee stations");

        QTest::mouseClick(canvas, Qt::LeftButton, {}, planPoint(*canvas, 10, 0));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, planPoint(*canvas, 10, 6));
        apply(dialog);
        const auto &side = doc.wallGraph()->walls.at(window.viewport()->selectedBody());
        check(side.start == doc.wallGraph()->walls.at(lower).end &&
                  side.end == doc.wallGraph()->walls.at(upper).end,
              "Pointer drawing reuses both free endpoint IDs");
    });

    window.viewport()->setSelection(divider);
    const auto before = *doc.wallGraph();
    const auto history = doc.history().position;
    plan(window, [&](QDialog &dialog) {
        check(widget<QTabWidget>(dialog, "wallPlanTabs")->currentIndex() == 1,
              "Selected wall opens the wall editing tab");
        select(dialog, "wallPlanEditMode", 2);
        enter(dialog, "wallPlanSlide", "1 m");
        apply(dialog);
    });
    const auto &wall = before.walls.at(divider);
    const auto after = *doc.wallGraph();
    check(doc.history().position == history + 1 &&
              after.nodes.at(wall.start) != before.nodes.at(wall.start) &&
              after.nodes.at(wall.end) != before.nodes.at(wall.end),
          "Sliding a divider moves both stations in one history entry");
    widget<QAction>(window, "edit.undo")->trigger();
    check(doc.wallGraph() == before, "One native undo restores the entire shared divider");
    widget<QAction>(window, "edit.redo")->trigger();
    check(doc.wallGraph() == after, "One native redo restores both shifted joins");

    window.viewport()->setSelection(divider);
    plan(window, [&](QDialog &dialog) {
        select(dialog, "wallPlanEditMode", 1);
        enter(dialog, "wallPlanEditY", "0.5 m");
        apply(dialog);
        check(std::holds_alternative<WallPointNode>(doc.wallGraph()->nodes.at(wall.start)),
              "Detaching a tee replaces it with a free XY endpoint");
    });

    window.viewport()->setSelection(lower);
    window.viewport()->lockSelection();
    plan(window, [&](QDialog &dialog) {
        widget<QTabWidget>(dialog, "wallPlanTabs")->setCurrentIndex(1);
        select(dialog, "wallPlanEditWall", 0);
        enter(dialog, "wallPlanEditX", "-1 m");
        check(QTest::qWaitFor([&] { return feedback(dialog).contains("Unlock"); }, 2000) &&
                  !applyButton(dialog)->isEnabled(),
              "A viewport-locked wall rejects numeric edits");
    });
    window.viewport()->setSelection(divider);
    plan(window, [&](QDialog &dialog) {
        select(dialog, "wallPlanEditEnd", 1);
        const auto prior = doc.history().position;
        enter(dialog, "wallPlanEditStation", "2.5 m");
        apply(dialog);
        check(doc.history().position == prior + 1,
              "An unlocked edit can proceed beside an unrelated view-locked wall");
    });
    window.viewport()->unlockContexts();
}

void openings(Window &window, Id host, test::WallOpeningFixture fixture) {
    auto &doc = window.document();
    window.viewport()->setSelection(host);
    plan(window, [&](QDialog &dialog) {
        widget<QTabWidget>(dialog, "wallPlanTabs")->setCurrentIndex(2);
        placement(dialog, fixture.window);
        enter(dialog, "wallPlanOpeningStation", "2 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.window).station == 2 &&
                  window.viewport()->selectedBody() == fixture.window,
              "An existing compatible window root is placed and selected");

        select(dialog, "wallPlanOpeningSide", 1);
        enter(dialog, "wallPlanOpeningStation", "2.5 m");
        enter(dialog, "wallPlanOpeningSill", "1 m");
        enter(dialog, "wallPlanOpeningWidth", "1.2 m");
        enter(dialog, "wallPlanOpeningHeight", "1.1 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.window) ==
                  WallOpening{host, WallSide::Right, WallOpeningKind::Window, 2.5, 1, 1.2, 1.1},
              "Opening station, side and dimensions update together");

        const auto pose = doc.worldTransform(fixture.window);
        select(dialog, "wallPlanOpeningMode", 1);
        apply(dialog);
        check(!doc.wallGraph()->openings.contains(fixture.window) &&
                  doc.worldTransform(fixture.window) == pose,
              "Detaching fills the opening and keeps the component pose");

        placement(dialog, fixture.door);
        enter(dialog, "wallPlanOpeningStation", "6 m");
        enter(dialog, "wallPlanOpeningWidth", "1.2 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.door).kind == WallOpeningKind::Door &&
                  doc.instances().at(fixture.door)->overrides.contains("width") &&
                  doc.instances().at(fixture.sibling)->overrides.empty(),
              "Door placement drives only its own width variant");

        select(dialog, "wallPlanOpeningMode", 2);
        apply(dialog);
        check(!doc.instances().contains(fixture.door) &&
                  !doc.wallGraph()->openings.contains(fixture.door),
              "Deleting an opening removes the placed component and the binding");
    });
}
} // namespace

int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    setDefaultViewportFormat(format);
    QApplication app(argc, argv);
    try {
        Window window;
        window.show();
        check(QTest::qWaitForWindowExposed(&window), "The model window is exposed");
        numericWallAndStalePreview(window);
        auto &doc = window.document();
        const Id lower = doc.wallGraph()->walls.begin()->first;
        const Id upper = createWall(doc, WallPointNode{0, 6}, WallPointNode{10, 6}, .2,
                                    WallJustification::Center, 3.5, .25);
        sharedWall(window, lower, upper);
        auto fixture = test::createWallOpeningFixture(doc);
        openings(window, lower, fixture);
        doc.setDisplayUnits(DisplayUnit::FeetInches);
        window.viewport()->setSelection(lower);
        plan(window, [&](QDialog &dialog) {
            select(dialog, "wallPlanEditEnd", 1);
            QTest::qWait(300);
            check(!applyButton(dialog)->isEnabled(), "Rounded feet and inches caused a phantom move");
            widget<QTabWidget>(dialog, "wallPlanTabs")->setCurrentIndex(2);
            placement(dialog, fixture.sibling);
            doc.erase(fixture.window);
            placement(dialog, fixture.window);
            check(QTest::qWaitFor([&] { return feedback(dialog).contains("document"); }, 2000) &&
                      !applyButton(dialog)->isEnabled(), "Stale placement must not be dereferenced");
        });
        std::cout << "Qt wall plan drawing, shared edits, openings and history passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
