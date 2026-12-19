#include "app/quantities_panel.hpp"
#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/report_schedules.hpp"
#include "core/wall_commands.hpp"
#include "core/wall_rooms.hpp"
#include "io/document_io.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>

using namespace sketchy;

namespace {
const QString scheduleName = QStringLiteral("Pinned architecture plan");

void check(bool condition, const QString &message) {
    if (!condition)
        throw std::runtime_error(message.toStdString());
}

template <class Widget> Widget &control(QObject &parent, const char *name) {
    auto *widget = parent.findChild<Widget *>(name);
    check(widget != nullptr, QString("Missing control %1").arg(QString::fromLatin1(name)));
    return *widget;
}

// Key the displayed quantities by the exact ID exposed in each row's tooltip.
using Rows = std::map<QString, QString>;

Rows rows(const QTreeWidget &tree, const QString &heading) {
    for (int i = 0; i < tree.topLevelItemCount(); ++i) {
        const auto *group = tree.topLevelItem(i);
        if (group->text(0) != heading)
            continue;
        Rows result;
        for (int j = 0; j < group->childCount(); ++j) {
            const auto *item = group->child(j);
            const auto id = item->toolTip(0);
            check(!id.isEmpty() && result.emplace(id, item->text(1)).second,
                  "Missing or duplicate ID in " + heading);
        }
        return result;
    }
    return {};
}

QStringList rowIds(const Rows &rows) {
    QStringList ids;
    for (const auto &[id, value] : rows)
        ids.append(id);
    return ids;
}

QStringList savedIds(const QJsonObject &bindings, const char *key) {
    check(bindings[key].isArray(), QString("Missing pinned IDs for %1").arg(QString::fromLatin1(key)));
    QStringList ids;
    for (const auto &id : bindings[key].toArray())
        ids.append(id.toString());
    ids.sort();
    return ids;
}

void savePinnedSchedule(QuantitiesPanel &panel) {
    auto &save = control<QPushButton>(panel, "quantitiesSaveSchedule");
    check(save.isEnabled(), "A model opened from a file can save a schedule");
    QString problem = "Save as schedule did not open its dialog";
    bool submitted = false;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &save, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (submitted) {
            const auto *error = dialog->findChild<QLabel *>("scheduleDialogError");
            problem = error ? error->text() : QString("Schedule save opened another dialog");
            dialog->reject();
            return;
        }
        auto *name = dialog->findChild<QLineEdit *>("scheduleName");
        auto *pin = dialog->findChild<QCheckBox *>("schedulePinArchitecture");
        auto *confirm = dialog->findChild<QPushButton *>("scheduleSave");
        if (dialog->objectName() != "scheduleNameDialog" || !name || !pin || !confirm ||
            !pin->isVisible() || !pin->isEnabled() || pin->isChecked()) {
            problem = "Save as schedule should offer an unchecked Pin current IDs option";
            dialog->reject();
            return;
        }
        name->setText(scheduleName);
        pin->click();
        if (!confirm->isEnabled()) {
            problem = "Save is disabled for the named pinned schedule";
            dialog->reject();
            return;
        }
        submitted = true;
        problem.clear();
        confirm->click();
    });
    driver.start(10);
    save.click();
    driver.stop();
    check(submitted && problem.isEmpty(), problem);
}

void verifyArchitectureSchedule(Window &window, const QTemporaryDir &home) {
    const auto path = QDir::current().absoluteFilePath("examples/architecture-plan.sketchyup");
    check(QFileInfo(path).isFile(), "Missing architecture-plan.sketchyup in the source directory");
    window.openPath(path);
    auto &doc = window.document();
    check(doc.wallGraph().has_value() && !doc.dirty(), "Opened the saved architecture model");
    const auto &graph = *doc.wallGraph();

    QStringList wallIds, openingIds;
    Id divider = 0, windowOpening = 0;
    for (const auto &[id, wall] : graph.walls) {
        wallIds.append(QString::number(id));
        if (doc.bodies().at(id)->name == "Shared Divider")
            divider = id;
    }
    for (const auto &[id, opening] : graph.openings) {
        openingIds.append(QString::number(id));
        if (opening.kind == WallOpeningKind::Window)
            windowOpening = id;
    }
    wallIds.sort();
    openingIds.sort();
    check(divider && windowOpening && wallIds.size() == 5 && openingIds.size() == 2,
          "The plan contains five walls and two openings, including the divider and its window");

    Rows initialRooms, slidRooms;
    for (const auto &room : deriveWallRooms(doc).rooms) {
        const auto id = QString::fromStdString(room.id);
        const auto west = std::ranges::any_of(room.boundary, [&](const auto &span) {
            return doc.bodies().at(span.wall)->name == "West Wall";
        });
        initialRooms.emplace(id, west ? QStringLiteral("22.04 m²") : QStringLiteral("33.64 m²"));
        slidRooms.emplace(id, QStringLiteral("27.84 m²"));
    }
    check(initialRooms.size() == 2, "The plan contains two distinct rooms");

    control<QAction>(window, "view.quantities").trigger();
    auto &panel = control<QuantitiesPanel>(window, "quantitiesPanel");
    auto &tree = control<QTreeWidget>(panel, "quantitiesArchitecture");
    auto &include = control<QCheckBox>(panel, "quantitiesIncludeArchitecture");
    auto &revision = control<QLabel>(panel, "quantitiesRevision");
    auto &status = control<QLabel>(panel, "quantitiesStatus");
    auto &error = control<QLabel>(panel, "quantitiesError");
    const auto revisionText = [&] { return QString("Computed at revision %1").arg(doc.revision()); };
    const auto waitForReport = [&](const auto &matches, const QString &message) {
        const bool ready = QTest::qWaitFor([&] {
            return tree.isVisible() && revision.text() == revisionText() && matches();
        }, 8000);
        check(ready, message + " (" + revision.text() + ", " + status.text() + " " + error.text() + ")");
    };

    check(panel.isVisible() && include.isEnabled() && !include.isChecked() && !tree.isVisible(),
          "View > Quantities opens with architectural quantities opt-in");
    include.click();
    check(!control<QPushButton>(panel, "quantitiesSaveSchedule").isEnabled(),
          "Schedule saving waits until the current plan can be pinned");
    waitForReport([&] { return rows(tree, "Rooms") == initialRooms; },
                  "Live report shows the original areas under the correct room IDs");
    check(rowIds(rows(tree, "Walls")) == wallIds && rowIds(rows(tree, "Openings")) == openingIds &&
              rows(tree, "Broken references").empty(),
          "Live report shows the native wall and opening IDs without any broken reference");

    const auto storePath = reportScheduleStorePath();
    check(storePath.startsWith(home.filePath("data") + '/'), "The schedule store is isolated");
    savePinnedSchedule(panel);
    const auto saved = ReportScheduleStore(storePath).schedules(doc.identity());
    check(saved.size() == 1 && saved.front().name == scheduleName,
          "Save writes one schedule under the opened model's identity");
    const auto request = saved.front().request;
    const auto bindings = request["architecture"].toObject();
    check(request["metrics"].toArray().contains("architecture") && bindings.size() == 3 &&
              savedIds(bindings, "rooms") == rowIds(initialRooms) &&
              savedIds(bindings, "walls") == wallIds && savedIds(bindings, "openings") == openingIds,
          "The saved request pins exactly the original room, wall and opening IDs");

    auto &schedule = control<QWidget>(panel, "quantitiesSchedule0");
    control<QPushButton>(schedule, "quantitiesScheduleRun").click();
    check(control<QLabel>(panel, "quantitiesHeader").text() == "Schedule · " + scheduleName &&
              !include.isEnabled(),
          "Run opens the pinned schedule with live controls disabled");
    waitForReport([&] {
        return status.text().startsWith(revisionText()) && rows(tree, "Rooms") == initialRooms;
    }, "The pinned schedule computes both original room areas");

    // Send the window the same change notification as a viewport edit.
    slideWall(doc, divider, -1);
    emit window.viewport()->changed();
    waitForReport([&] { return rows(tree, "Rooms") == slidRooms; },
                  "The open schedule refreshes both pinned room areas after the slide");
    check(rowIds(rows(tree, "Walls")) == wallIds && rowIds(rows(tree, "Openings")) == openingIds &&
              rows(tree, "Broken references").empty(),
          "All pinned IDs still resolve after the slide");

    editWallRules(doc, {{windowOpening, std::nullopt}});
    detachWallOpening(doc, windowOpening);
    emit window.viewport()->changed();
    const auto detachedId = QString::number(windowOpening);
    openingIds.removeOne(detachedId);
    waitForReport([&] {
        return rows(tree, "Broken references") ==
               Rows{{detachedId, "Pinned ID is missing. Review this schedule."}};
    }, "The schedule warns about the exact detached opening ID");
    check(doc.instances().contains(windowOpening) && rows(tree, "Rooms") == slidRooms &&
              rowIds(rows(tree, "Walls")) == wallIds && rowIds(rows(tree, "Openings")) == openingIds &&
              ReportScheduleStore(storePath).lookup(doc.identity(), scheduleName).request == request,
          "The detached component and remaining quantities persist, and the saved IDs stay pinned");

    const auto priorRevision = doc.revision();
    doc = decodeContainer(encodeContainer(doc));
    check(doc.revision() == priorRevision, "Reopen preserves the revision used by the previous report");
    emit window.viewport()->changed();
    waitForReport([&] {
        return control<QLabel>(panel, "quantitiesHeader").text() == "Quantities" &&
               rows(tree, "Rooms") == slidRooms && rows(tree, "Broken references").empty();
    }, "A new document session opens the live view even at the same identity and revision");

    createWall(doc, WallPointNode{1, 4}, WallPointNode{2.5, 4}, .2);
    emit window.viewport()->changed();
    waitForReport([&] {
        return rows(tree, "Rooms").size() == 1 && rows(tree, "Quantity warnings").size() == 1;
    }, "An omitted room is disclosed in the live report");
}
} // namespace

int main(int argc, char **argv) {
    try {
        QTemporaryDir home;
        check(home.isValid(), "Cannot create an isolated home for the quantities fixture");
        qputenv("HOME", home.path().toUtf8());
        qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
        qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
        qputenv("XDG_CACHE_HOME", home.filePath("cache").toUtf8());
        qputenv("XDG_STATE_HOME", home.filePath("state").toUtf8());

        QSurfaceFormat format;
        format.setDepthBufferSize(24);
        setDefaultViewportFormat(format);
        QApplication app(argc, argv);
        QApplication::setOrganizationName("SketchyUp");
        QApplication::setApplicationName("SketchyUp");
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

        Window window;
        window.resize(1280, 900);
        window.show();
        check(QTest::qWaitForWindowExposed(&window), "The model window is exposed");
        verifyArchitectureSchedule(window, home);
        std::cout << "Architectural quantities, pinned IDs, live areas and broken references passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
