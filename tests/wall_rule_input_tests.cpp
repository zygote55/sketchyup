#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "core/wall_commands.hpp"
#include "wall_opening_fixture.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <iostream>
#include <set>

using namespace sketchy;
namespace {
void check(bool valid, const char *message) {
    if (!valid)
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
    QObject scope;
    QTimer::singleShot(50, &scope, [&] {
        auto *dialog = window.findChild<QDialog *>("wallPlanDialog");
        if (!dialog)
            return;
        opened = true;
        try {
            check(QTest::qWaitFor([&] { return QApplication::activeWindow() == dialog; }, 4000),
                  "Wall plan has native keyboard focus");
            edit(*dialog);
        } catch (...) {
            failure = std::current_exception();
        }
        dialog->reject();
    });
    widget<QAction>(window, "wall.plan")->trigger();
    check(opened, "Wall plan opens from the native action");
    if (failure)
        std::rethrow_exception(failure);
}

void select(QWidget &dialog, const char *name, int index) {
    auto *box = widget<QComboBox>(dialog, name);
    box->setFocus();
    check(box->hasFocus() && !box->accessibleName().isEmpty(), name);
    QTest::keyClick(box, Qt::Key_Home);
    for (int i = 0; i < index; ++i)
        QTest::keyClick(box, Qt::Key_Down);
    check(box->currentIndex() == index, name);
}

void selectId(QWidget &dialog, const char *name, Id id) {
    auto *box = widget<QComboBox>(dialog, name);
    const auto index = box->findData(QVariant::fromValue<qulonglong>(id));
    check(index >= 0, name);
    select(dialog, name, index);
}

void enter(QWidget &dialog, const char *name, const char *value) {
    auto *field = widget<QLineEdit>(dialog, name);
    field->setFocus();
    check(field->hasFocus() && !field->isReadOnly() && !field->accessibleName().isEmpty(), name);
    QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(field, value);
}

void press(QWidget &dialog, const char *name) {
    auto *button = widget<QPushButton>(dialog, name);
    button->setFocus();
    check(button->hasFocus() && button->isEnabled(), name);
    QTest::keyClick(button, Qt::Key_Space);
}

QString feedback(QWidget &dialog) {
    return widget<QLabel>(dialog, "wallPlanFeedback")->text();
}

QString ruleSummary(QWidget &dialog) {
    return widget<QLabel>(dialog, "wallPlanRuleSummary")->text();
}

double ruleLength(QWidget &dialog, const char *name) {
    auto *field = widget<QLineEdit>(dialog, name);
    check(field->text() == field->property("sourceText").toString(), name);
    return field->property("sourceMetres").toDouble();
}

void checkMnemonics(QWidget &dialog) {
    std::set<int> keys;
    const auto add = [&](const QKeySequence &shortcut) {
        if (!shortcut.isEmpty())
            check(keys.insert(shortcut[0].toCombined()).second,
                  "Visible wall plan mnemonics must be unique");
    };
    auto *tabs = widget<QTabWidget>(dialog, "wallPlanTabs");
    for (int tab = 0; tab < tabs->count(); ++tab)
        add(QKeySequence::mnemonic(tabs->tabText(tab)));
    for (auto *label : dialog.findChildren<QLabel *>())
        if (label->isVisible() && label->buddy())
            add(QKeySequence::mnemonic(label->text()));
    for (auto *button : dialog.findChildren<QPushButton *>())
        if (button->isVisible())
            add(button->shortcut());
}

void preview(QWidget &dialog) {
    auto *button = widget<QPushButton>(dialog, "wallPlanApply");
    if (!QTest::qWaitFor([&] { return button->isEnabled(); }, 4000))
        throw std::runtime_error(feedback(dialog).toStdString());
}

void rejects(QWidget &dialog, const char *message) {
    if (!QTest::qWaitFor([&] { return feedback(dialog).contains(message); }, 4000))
        throw std::runtime_error(feedback(dialog).toStdString());
    check(!widget<QPushButton>(dialog, "wallPlanApply")->isEnabled(), message);
}

void apply(QWidget &dialog) {
    preview(dialog);
    press(dialog, "wallPlanApply");
    check(feedback(dialog) == "Edit applied.", "Keyboard publishes the validated preview");
}

void openDriving(QWidget &dialog) {
    press(dialog, "wallPlanOpenDriving");
    auto *tabs = widget<QTabWidget>(dialog, "wallPlanTabs");
    check(tabs->tabText(tabs->currentIndex()).remove('&') == "Driving dimensions" &&
              widget<QComboBox>(dialog, "wallPlanRuleAction")->hasFocus(),
          "The opening shortcut focuses the separate Driving dimensions tab");
}

void fixedOffsets(Window &window, Id wall, const test::WallOpeningFixture &fixture) {
    auto &doc = window.document();
    window.viewport()->setSelection(fixture.window);
    plan(window, [&](QDialog &dialog) {
        check(!widget<QLineEdit>(dialog, "wallPlanOpeningStation")->isReadOnly(),
              "An unlinked station is manually editable");
        openDriving(dialog);
        checkMnemonics(dialog);
        select(dialog, "wallPlanRuleAnchor", 1);
        enter(dialog, "wallPlanRuleOffset", "-7 m");
        const auto prior = doc.history().position;
        preview(dialog);
        check(widget<QLabel>(dialog, "wallPlanRuleSummary")->text().contains("11") &&
                  doc.wallGraph()->rules.empty() && doc.history().position == prior,
              "The end-anchored preview describes the proposed station without editing history");
        apply(dialog);
        check(doc.wallGraph()->rules.at(fixture.window) ==
                  WallRule(WallFixedOffset{wall, WallRuleAnchor::End, 0, -7}) &&
                  doc.wallGraph()->openings.at(fixture.window).station == 11 &&
                  doc.history().position == prior + 1,
              "Apply saves the end offset and station together");

        selectId(dialog, "wallPlanRuleTarget", fixture.door);
        check(widget<QComboBox>(dialog, "wallPlanRuleAnchor")->currentIndex() == 0 &&
                  ruleLength(dialog, "wallPlanRuleOffset") == 3,
              "A new fixed target starts at its own station from the wall start");
        enter(dialog, "wallPlanRuleOffset", "4 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.door).station == 4 &&
                  std::get<WallFixedOffset>(doc.wallGraph()->rules.at(fixture.door)).anchor ==
                      WallRuleAnchor::Start,
              "The start anchor fixes the center station");

        select(dialog, "wallPlanRuleAnchor", 2);
        checkMnemonics(dialog);
        auto *drivers = widget<QComboBox>(dialog, "wallPlanRuleDriver");
        check(drivers->findData(QVariant::fromValue<qulonglong>(fixture.sibling)) == -1,
              "An opening on another host is excluded from driver choices");
        selectId(dialog, "wallPlanRuleDriver", fixture.window);
        enter(dialog, "wallPlanRuleOffset", "-6 m");
        apply(dialog);
        check(doc.wallGraph()->rules.at(fixture.door) ==
                  WallRule(WallFixedOffset{wall, WallRuleAnchor::Opening, fixture.window, -6}) &&
                  doc.wallGraph()->openings.at(fixture.door).station == 5,
              "The opening-center driver and signed offset are saved");

        const auto before = *doc.wallGraph();
        const auto history = doc.history().position;
        selectId(dialog, "wallPlanRuleTarget", fixture.window);
        select(dialog, "wallPlanRuleAnchor", 2);
        selectId(dialog, "wallPlanRuleDriver", fixture.door);
        enter(dialog, "wallPlanRuleOffset", "6 m");
        rejects(dialog, "cycle");
        check(doc.wallGraph() == before && doc.history().position == history,
              "A driver cycle leaves the graph and history intact");
    });

    window.viewport()->setSelection(fixture.window);
    plan(window, [&](QDialog &dialog) {
        const auto link = widget<QLabel>(dialog, "wallPlanOpeningLink")->text();
        check(link.contains("wall end") && link.contains("Drives Door profile") &&
                  widget<QLineEdit>(dialog, "wallPlanOpeningStation")->isReadOnly(),
              "Opening edits show both the anchor and the opening it drives");
    });
}

void moveHost(Window &window, Id wall, const test::WallOpeningFixture &fixture) {
    auto &doc = window.document();
    const auto before = *doc.wallGraph();
    const auto unaffectedPose = doc.worldTransform(fixture.sibling);
    const auto history = doc.history().position;
    window.viewport()->setSelection(fixture.door);
    window.viewport()->lockSelection();
    window.viewport()->setSelection(wall);
    plan(window, [&](QDialog &dialog) {
        select(dialog, "wallPlanEditEnd", 1);
        enter(dialog, "wallPlanEditX", "20 m");
        rejects(dialog, "Unlock");
        check(doc.wallGraph() == before && doc.history().position == history,
              "An indirect move of a view-locked opening is blocked");
    });
    window.viewport()->unlockContexts();
    window.viewport()->setSelection(wall);
    plan(window, [&](QDialog &dialog) {
        select(dialog, "wallPlanEditEnd", 1);
        enter(dialog, "wallPlanEditX", "20 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.window).station == 13 &&
                  doc.wallGraph()->openings.at(fixture.door).station == 7 &&
                  doc.worldTransform(fixture.sibling) == unaffectedPose &&
                  doc.history().position == history + 1,
              "One native wall edit propagates both links and preserves the other host");
    });
    const auto after = *doc.wallGraph();
    widget<QAction>(window, "edit.undo")->trigger();
    check(doc.wallGraph() == before, "One undo restores linked stations and their wall");
    widget<QAction>(window, "edit.redo")->trigger();
    check(doc.wallGraph() == after, "One redo restores both propagated stations");
}

void drivingFieldTransitions(Window &window, Id wall, Id other,
                             const test::WallOpeningFixture &fixture) {
    auto &doc = window.document();
    window.viewport()->setSelection(fixture.door);
    plan(window, [&](QDialog &dialog) {
        openDriving(dialog);
        auto *target = widget<QComboBox>(dialog, "wallPlanRuleTarget");
        auto *anchor = widget<QComboBox>(dialog, "wallPlanRuleAnchor");
        auto *driver = widget<QComboBox>(dialog, "wallPlanRuleDriver");
        auto *members = widget<QListWidget>(dialog, "wallPlanRuleMembers");
        auto *action = widget<QComboBox>(dialog, "wallPlanRuleAction");
        action->setFocus();
        QTest::keyClick(action, Qt::Key_End);
        check(target->currentData().toULongLong() == fixture.door,
              "Release can retain the opening selected in the fixed form");
        preview(dialog);
        auto *applyButton = widget<QPushButton>(dialog, "wallPlanApply");
        applyButton->setFocus();
        QTest::keyClick(applyButton, Qt::Key_T, Qt::AltModifier);
        check(action->hasFocus(), "Alt+T focuses the driving action");
        select(dialog, "wallPlanRuleAction", 1);
        checkMnemonics(dialog);
        check(ruleSummary(dialog).isEmpty() && target->currentData().toULongLong() == 0,
              "Entering spacing immediately clears the release preview and target");
        members->item(0)->setCheckState(Qt::Checked);
        enter(dialog, "wallPlanRuleStartMargin", "2 m");
        enter(dialog, "wallPlanRuleEndMargin", "1 m");
        action->setFocus();
        QTest::keyClick(action, Qt::Key_End);
        check(action->currentIndex() == 2, "End switches directly from spacing to release");
        checkMnemonics(dialog);
        rejects(dialog, "Choose an opening with a driving link to release.");
        check(target->currentData().toULongLong() == 0,
              "Release after spacing requires a fresh target");
        select(dialog, "wallPlanRuleAction", 1);
        check(members->item(0)->checkState() == Qt::Unchecked &&
                  ruleLength(dialog, "wallPlanRuleStartMargin") == 0 &&
                  ruleLength(dialog, "wallPlanRuleEndMargin") == 0,
              "Returning to spacing discards unapplied members and margins");

        members->item(0)->setCheckState(Qt::Checked);
        enter(dialog, "wallPlanRuleStartMargin", "3 m");
        selectId(dialog, "wallPlanRuleWall", other);
        check(members->count() == 1 && members->item(0)->checkState() == Qt::Unchecked &&
                  ruleLength(dialog, "wallPlanRuleStartMargin") == 0,
              "Changing walls clears spacing edits");
        select(dialog, "wallPlanRuleAction", 0);
        selectId(dialog, "wallPlanRuleTarget", fixture.sibling);
        enter(dialog, "wallPlanRuleOffset", "6 m");
        selectId(dialog, "wallPlanRuleWall", wall);
        check(target->currentData().toULongLong() == 0 && anchor->currentIndex() == 0 &&
                  driver->currentData().toULongLong() == 0 &&
                  ruleLength(dialog, "wallPlanRuleOffset") == 0,
              "Changing walls clears fixed target, driver, anchor and offset");
        selectId(dialog, "wallPlanRuleTarget", fixture.door);
        check(anchor->currentIndex() == 2 && driver->currentData().toULongLong() == fixture.window &&
                  ruleLength(dialog, "wallPlanRuleOffset") == -6,
              "Re-selecting a linked opening loads its saved driver and offset");
        selectId(dialog, "wallPlanRuleTarget", fixture.window);
        check(anchor->currentIndex() == 1 && driver->currentData().toULongLong() == 0 &&
                  ruleLength(dialog, "wallPlanRuleOffset") == -7 &&
                  doc.wallGraph()->rules.size() == 2,
              "Changing targets replaces saved fields and clears the previous driver");
    });
}

void equalSpacingAndRelease(Window &window, const test::WallOpeningFixture &fixture) {
    auto &doc = window.document();
    window.viewport()->setSelection(fixture.door);
    plan(window, [&](QDialog &dialog) {
        openDriving(dialog);
        select(dialog, "wallPlanRuleAction", 1);
        auto *members = widget<QListWidget>(dialog, "wallPlanRuleMembers");
        check(members->count() == 2 &&
                  members->item(0)->data(Qt::UserRole).toULongLong() == fixture.door &&
                  members->item(1)->data(Qt::UserRole).toULongLong() == fixture.window,
              "Same-host candidates appear in start-to-end order");
        members->setFocus();
        check(members->hasFocus() && !members->accessibleDescription().isEmpty(),
              "Spacing members can be checked with the keyboard");
        QTest::keyClick(members, Qt::Key_Home);
        QTest::keyClick(members, Qt::Key_Space);
        rejects(dialog, "at least two");
        QTest::keyClick(members, Qt::Key_Down);
        QTest::keyClick(members, Qt::Key_Space);
        rejects(dialog, "already has a driving link");

        const auto before = doc.wallGraph()->openings;
        select(dialog, "wallPlanRuleAction", 2);
        selectId(dialog, "wallPlanRuleTarget", fixture.door);
        apply(dialog);
        select(dialog, "wallPlanRuleAction", 2);
        selectId(dialog, "wallPlanRuleTarget", fixture.window);
        apply(dialog);
        check(doc.wallGraph()->rules.empty() && doc.wallGraph()->openings == before,
              "Releasing both fixed links preserves their stations");

        select(dialog, "wallPlanRuleAction", 1);
        members->setFocus();
        QTest::keyClick(members, Qt::Key_Home);
        QTest::keyClick(members, Qt::Key_Space);
        QTest::keyClick(members, Qt::Key_Down);
        QTest::keyClick(members, Qt::Key_Space);
        enter(dialog, "wallPlanRuleStartMargin", "30 m");
        const auto history = doc.history().position;
        rejects(dialog, "insufficient length");
        check(doc.wallGraph()->rules.empty() && doc.wallGraph()->openings == before &&
                  doc.history().position == history,
              "Impossible margins are rejected atomically");
        enter(dialog, "wallPlanRuleStartMargin", "2 m");
        enter(dialog, "wallPlanRuleEndMargin", "1 m");
        preview(dialog);
        check(widget<QLabel>(dialog, "wallPlanRuleSummary")->text().contains("clear gap") &&
                  doc.wallGraph()->openings == before && doc.history().position == history,
              "The equal spacing preview reports the resulting clear gap without moving openings");
        apply(dialog);
        const auto &spacing = std::get<WallEqualSpacing>(doc.wallGraph()->rules.at(fixture.door));
        const auto &first = doc.wallGraph()->openings.at(fixture.door);
        const auto &second = doc.wallGraph()->openings.at(fixture.window);
        const auto gap = second.station - second.width / 2 - first.station - first.width / 2;
        check(spacing.members == std::vector<Id>{fixture.door, fixture.window} &&
                  spacing.startMargin == 2 && spacing.endMargin == 1 &&
                  std::abs(first.station - first.width / 2 - gap - 2) < tolerance &&
                  std::abs(20 - second.station - second.width / 2 - gap - 1) < tolerance &&
                  doc.history().position == history + 1,
              "Clear gaps are measured between opening edges and extra margins apply at host ends");
    });

    const auto after = *doc.wallGraph();
    const auto doorPose = doc.worldTransform(fixture.door);
    const auto windowPose = doc.worldTransform(fixture.window);
    window.viewport()->setSelection(fixture.door);
    window.viewport()->lockSelection();
    window.viewport()->setSelection(fixture.window);
    plan(window, [&](QDialog &dialog) {
        openDriving(dialog);
        select(dialog, "wallPlanRuleAction", 2);
        selectId(dialog, "wallPlanRuleTarget", fixture.window);
        rejects(dialog, "Unlock");
        check(doc.wallGraph() == after, "Release respects a view lock on a different group member");
    });
    window.viewport()->unlockContexts();
    window.viewport()->setSelection(fixture.window);
    plan(window, [&](QDialog &dialog) {
        check(widget<QLabel>(dialog, "wallPlanOpeningLink")->text().contains("Opening 2 of 2"),
              "A non-key member displays its existing spacing link");
        openDriving(dialog);
        auto *members = widget<QListWidget>(dialog, "wallPlanRuleMembers");
        enter(dialog, "wallPlanRuleStartMargin", "3 m");
        members->item(0)->setCheckState(Qt::Unchecked);
        select(dialog, "wallPlanRuleAction", 0);
        select(dialog, "wallPlanRuleAction", 1);
        check(members->item(0)->checkState() == Qt::Checked &&
                  members->item(1)->checkState() == Qt::Checked &&
                  ruleLength(dialog, "wallPlanRuleStartMargin") == 2 &&
                  ruleLength(dialog, "wallPlanRuleEndMargin") == 1,
              "Returning to spacing restores the saved group and margins");
        select(dialog, "wallPlanRuleAction", 2);
        selectId(dialog, "wallPlanRuleTarget", fixture.window);
        const auto history = doc.history().position;
        apply(dialog);
        check(doc.wallGraph()->rules.empty() && doc.wallGraph()->openings == after.openings &&
                  doc.worldTransform(fixture.door) == doorPose &&
                  doc.worldTransform(fixture.window) == windowPose &&
                  doc.history().position == history + 1,
              "Release from any group member preserves both world poses in one edit");

        widget<QTabWidget>(dialog, "wallPlanTabs")->setCurrentIndex(2);
        enter(dialog, "wallPlanOpeningStation", "15 m");
        apply(dialog);
        check(doc.wallGraph()->openings.at(fixture.window).station == 15,
              "The released opening accepts manual station input");
    });
}

void stalePreviews(Window &window, const test::WallOpeningFixture &fixture) {
    auto &doc = window.document();
    const auto changeOtherWall = [&] {
        auto opening = doc.wallGraph()->openings.at(fixture.sibling);
        ++opening.station;
        setWallOpening(doc, fixture.sibling, opening);
    };
    window.viewport()->setSelection(fixture.window);
    plan(window, [&](QDialog &dialog) {
        openDriving(dialog);
        enter(dialog, "wallPlanRuleOffset", "14 m");
        preview(dialog);
        check(!ruleSummary(dialog).isEmpty(), "A driving preview shows its proposed station");
        changeOtherWall();
        press(dialog, "wallPlanApply");
        rejects(dialog, "Reopen Wall plan.");
        check(ruleSummary(dialog).isEmpty() && doc.wallGraph()->rules.empty(),
              "A rejected apply discards the prepared rule and its summary");
    });
    plan(window, [&](QDialog &dialog) {
        auto *tabs = widget<QTabWidget>(dialog, "wallPlanTabs");
        const auto openings = tabs->currentIndex();
        enter(dialog, "wallPlanOpeningStation", "14 m");
        preview(dialog);
        changeOtherWall();
        press(dialog, "wallPlanOpenDriving");
        rejects(dialog, "Reopen Wall plan.");
        check(tabs->currentIndex() == openings &&
                  doc.wallGraph()->openings.at(fixture.window).station == 15,
              "The Driving shortcut stays on Openings and discards a stale preview");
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
        auto &doc = window.document();
        doc.setDisplayUnits(DisplayUnit::Meters);
        const Id wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{18, 0}, .2);
        const Id other = createWall(doc, WallPointNode{0, 6}, WallPointNode{12, 6}, .2);
        const auto fixture = test::createWallOpeningFixture(doc);
        setWallOpening(doc, fixture.door, {wall, WallSide::Left, WallOpeningKind::Door, 3, 0, .9, 2.1});
        setWallOpening(doc, fixture.window,
                       {wall, WallSide::Left, WallOpeningKind::Window, 9, .9, 1, 1.2});
        setWallOpening(doc, fixture.sibling,
                       {other, WallSide::Left, WallOpeningKind::Door, 5, 0, .9, 2.1});
        fixedOffsets(window, wall, fixture);
        moveHost(window, wall, fixture);
        drivingFieldTransitions(window, wall, other, fixture);
        equalSpacingAndRelease(window, fixture);
        stalePreviews(window, fixture);
        std::cout << "Qt wall plan driving dimensions, previews, locks and release passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
