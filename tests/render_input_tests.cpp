#include "app/render_panel.hpp"
#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/commands.hpp"
#include "blender_stand_in.hpp"
#include "core/entity_measure.hpp"
#include "core/scenes.hpp"
#include "io/document_io.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <iostream>
#include <numbers>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
QByteArray read(QString path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Read image");
    return file.readAll();
}
QString quote(QString value) { return "'" + value.replace("'", "'\\''") + "'"; }
int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    sketchy::setDefaultViewportFormat(format);
    QTemporaryDir files;
    qputenv("XDG_CONFIG_HOME", files.path().toUtf8());
    qputenv("XDG_DATA_HOME", files.path().toUtf8());
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QSettings preferences("SketchyUp", "SketchyUp");
    preferences.setValue("recoverySeconds", 0);
    preferences.setValue("render/blenderPath", files.path() + "/absent");
    try {
        {
            std::cerr << "Native render: opening model window and setup\n";
            Window window;
            window.resize(1200, 850);
            window.show();
            auto &doc = window.document();
            auto &view = *window.viewport();
            auto &panel = *window.renderPanel();
            check(QTest::qWaitFor([&] { return view.rendererReady(); }),
                  "Native GL renderer ready");
            auto *tabs = window.findChild<QTabWidget *>("modelTabs");
            check(tabs && tabs->count() == 1, "Model tab initially alone");
            const auto sourceModel = qEnvironmentVariable("SKETCHYUP_RENDER_MODEL");
            if (!sourceModel.isEmpty())
                doc = loadDocument(sourceModel);
            else {
                executeBatch(doc,
                             {{"apiVersion", 1},
                              {"documentId", QString::fromStdString(doc.identity())},
                              {"expectedRevision", QString::number(doc.revision())},
                              {"commands", QJsonArray{QJsonObject{{"command", "assembly.room"}}}}});
            }
            view.refresh();
            emit view.changed();
            view.fit();
            if (const auto focus = qEnvironmentVariable("SKETCHYUP_RENDER_FOCUS");
                !focus.isEmpty()) {
                bool valid{};
                const auto body = focus.toULongLong(&valid);
                check(valid && doc.bodies().contains(body), "Explicit render fixture focus exists");
                const auto bounds = measureEntity(doc, {body, SelectionKind::Body, 0}).world.bounds;
                check(bounds.has_value(), "Render fixture focus has finite bounds");
                view.frameBounds(bounds->low, bounds->high);
            }
            auto *action = window.findChild<QAction *>("camera.render");
            check(action, "Render is in action registry");
            action->trigger();
            auto *setup = window.findChild<QDialog *>("renderSetup");
            check(setup && setup->isVisible(), "Render opens setup");
            auto *start = setup->findChild<QPushButton *>("startRender");
            auto *probe = setup->findChild<QPushButton *>("probeBlender");
            auto *status = setup->findChild<QLabel *>("renderSetupStatus");
            check(QTest::qWaitFor([&] { return probe->isEnabled(); }),
                  "Absent Blender check completes");
            check(!start->isEnabled() && status->text().contains("unavailable"),
                  "Missing executable gives setup state");
            setup->activateWindow();
            check(QTest::qWaitForWindowFocused(setup),
                  "Render setup owns keyboard focus before Escape");
            QTest::keyClick(setup, Qt::Key_Escape);
            check(!setup->isVisible(), "Setup closes by keyboard");
            const auto before = encodeDocument(doc);
            const auto capturedSections = doc.activeSections();
            const auto history = doc.history().total;
            const auto camera = view.renderCamera();
            check(!camera.orthographic &&
                      std::abs(camera.verticalFov - view.fieldOfView() * std::numbers::pi / 180) <
                          1e-8,
                  "Perspective camera captured");
            view.standardView(1);
            const auto top = view.renderCamera();
            check(top.orthographic && top.up.y == 1 && top.up.z == 0,
                  "Top-view orthographic camera has stable up vector");
            view.standardView(6);
            check(view.renderCamera().up.y == -1, "Bottom-view up vector");
            view.standardView(0);
            auto executable = [&](QString mode) {
                return blender_stand_in::place(files.path() + "/blender-" + mode, mode);
            };
            action->trigger();
            auto *path = setup->findChild<QLineEdit *>("blenderPath");
            auto *backend = setup->findChild<QComboBox *>("renderBackend");
            path->setText(executable("success"));
            probe->click();
            check(QTest::qWaitFor([&] { return start->isEnabled(); }),
                  "Valid CPU probe enables Render");
            backend->setCurrentText("METAL");
            check(!start->isEnabled(), "Backend change invalidates previous device proof");
            probe->click();
            check(QTest::qWaitFor([&] { return probe->isEnabled(); }),
                  "Unsupported device probe completes");
            check(!start->isEnabled(), "Unsupported/mismatched device cannot start from setup");
            backend->setCurrentText("CPU");
            setup->resize(340, 350);
            QTest::qWait(20);
            check(setup->rect().contains(start->mapTo(setup, start->rect().bottomRight())),
                  "Primary controls remain visible in short setup sheet");
            check(QTest::qWaitForWindowFocused(setup), "Short render setup owns keyboard focus");
            setup->hide();
            std::cerr << "Native render: checking cancellation and worker failures\n";
            RenderOptions settings;
            settings.settings = {128, 128, 4, 0};
            if (!qEnvironmentVariableIsEmpty("SKETCHYUP_RENDER_FOCUS"))
                settings.camera = camera;
            BlenderJob::Options worker;
            worker.executable = executable("success");
            panel.start(settings, worker, true);
            check(panel.active(), "Preparation is asynchronous");
            panel.cancel();
            check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                  "Preparation cancellation completes");
            check(!panel.latest() && panel.status().contains("canceled"),
                  "Canceled preparation publishes no image");
            for (auto mode : {"unsupported", "invalid-png", "fail"}) {
                worker.executable = executable(mode);
                panel.start(settings, worker, true);
                check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                      "Failed worker terminates");
                check(!panel.latest() && !panel.status().contains("ready"),
                      "Failure never creates result tab");
            }
            worker.executable = executable("hang");
            panel.start(settings, worker, false);
            check(QTest::qWaitFor([&] { return panel.status() == "Rendering"; }, 10000),
                  "Background worker started");
            panel.cancel();
            check(QTest::qWaitFor([&] { return !panel.active(); }, 10000), "Running job canceled");
            check(encodeDocument(doc) == before && doc.history().total == history,
                  "Render and cancellation preserve document and undo");
            std::cerr << "Native render: checking captured revision and result tabs\n";
            worker.executable = executable("success");
            const auto real = qEnvironmentVariable("SKETCHYUP_BLENDER_TEST");
            if (!real.isEmpty()) {
                worker.executable = real;
                if (!qEnvironmentVariableIsEmpty("SKETCHYUP_RENDER_UI_EVIDENCE"))
                    settings.settings = {512, 512, 32, 0};
            }
            panel.start(settings, worker, false);
            const auto captured = doc.revision();
            doc.addFace({{{10, 0, 0}, {11, 0, 0}, {11, 1, 0}, {10, 1, 0}}});
            view.refresh();
            emit view.changed();
            check(QTest::qWaitFor([&] { return !panel.active(); }, 60000),
                  "Render finishes while modeling continues");
            check(panel.latest() && panel.latest()->manifest.value("revision").toString() ==
                                        QString::number(captured),
                  "Verified result belongs to captured revision");
            check(doc.activeSections() == capturedSections,
                  "Native render leaves captured section activation unchanged");
            if (qEnvironmentVariableIsSet("SKETCHYUP_RENDER_SECTION_FIXTURE")) {
                check(panel.latest()
                              ->manifest["losses"]
                              .toObject()["sectionCutEdgesOmitted"]
                              .toInt() > 0,
                      "Native section result reports omitted cut-edge lines");
                if (!real.isEmpty()) {
                    int green{};
                    const auto &image = panel.latest()->image;
                    for (int y = 0; y < image.height(); ++y)
                        for (int x = 0; x < image.width(); ++x) {
                            const auto color = image.pixelColor(x, y);
                            green += color.green() > 50 && color.green() > color.red() * 2 &&
                                     color.green() > color.blue() * 2;
                        }
                    check(green > 10, "Actual native Blender result contains green section caps");
                }
            }
            check(tabs->count() == 2 && tabs->currentIndex() == 1,
                  "Result is beside model in native window");
            auto *provenance = window.findChild<QLabel *>("renderProvenance");
            check(provenance && provenance->text().contains("model has changed since"),
                  "Changed source is labeled");
            if (qEnvironmentVariableIsSet("SKETCHYUP_RENDER_SECTION_FIXTURE"))
                check(provenance->text().contains("section cut edges omitted"),
                      "Native result labels section line-transfer limitation");
            const auto imagePath = files.path() + "/result.png";
            panel.saveLatest(imagePath);
            check(read(imagePath) == panel.latest()->png, "Saved PNG matches verified bytes");
            window.resize(640, 480);
            QTest::qWait(30);
            check(tabs->currentWidget()->width() > 120, "Result usable in narrow window");
            window.resize(1200, 850);
            QTest::qWait(30);
            if (const auto evidence = qEnvironmentVariable("SKETCHYUP_RENDER_UI_EVIDENCE");
                !evidence.isEmpty()) {
                check(window.grab().save(evidence + ".png"), "Capture native render UI");
                panel.saveLatest(evidence + "-image.png");
                QFile manifest(evidence + "-manifest.json");
                const auto bytes = QJsonDocument(panel.latest()->manifest).toJson();
                check(manifest.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
                          manifest.write(bytes) == bytes.size(),
                      "Retain verified native render manifest");
            }
            worker.executable = executable("success");
            for (int i = 0; i < 2; ++i) {
                panel.start(settings, worker, false);
                check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                      "Subsequent render completes");
            }
            check(tabs->count() == 3, "Only two result tabs are retained");
            std::cerr << "Native render: checking HDR, Eevee and Blender handoff\n";
            action->trigger();
            path->setText(executable("success"));
            probe->click();
            check(QTest::qWaitFor([&] { return start->isEnabled(); }),
                  "HDR setup worker is verified");
            auto *environmentPath = setup->findChild<QLineEdit *>("renderEnvironmentPath");
            auto *environmentStrength =
                setup->findChild<QDoubleSpinBox *>("renderEnvironmentStrength");
            auto *environmentRotation =
                setup->findChild<QDoubleSpinBox *>("renderEnvironmentRotation");
            check(environmentPath && environmentStrength && environmentRotation,
                  "Native setup exposes environment selection, strength and rotation");
            QByteArray hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
            for (int i = 0; i < 2; ++i)
                hdr.append(char(128)).append(char(64)).append(char(32)).append(char(129));
            const auto hdrPath = files.filePath("lighting.hdr");
            QFile hdrFile(hdrPath);
            check(hdrFile.open(QIODevice::WriteOnly) && hdrFile.write(hdr) == hdr.size(),
                  "Write native HDR fixture");
            hdrFile.close();
            const auto beforeHdr = encodeDocument(doc);
            const auto beforeHdrHistory = doc.history().total;
            environmentPath->setText(hdrPath);
            environmentStrength->setValue(.75);
            environmentRotation->setValue(90);
            check(QTest::qWaitForWindowFocused(setup), "HDR render setup owns keyboard focus");
            start->click();
            check(panel.active() && !setup->isVisible(),
                  "Native HDR setup captures asynchronous job");
            check(QFile::remove(hdrPath), "Original HDR can disappear after setup capture");
            check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                  "Native HDR job completes");
            check(panel.latest() &&
                      panel.latest()
                              ->manifest["lighting"]
                              .toObject()["environment"]
                              .toObject()["strength"] == .75 &&
                      panel.latest()
                              ->manifest["lighting"]
                              .toObject()["environment"]
                              .toObject()["rotationDegrees"] == 90 &&
                      panel.latest()->manifest["losses"].toObject()["environmentLightingOmitted"] ==
                          0 &&
                      encodeDocument(doc) == beforeHdr && doc.history().total == beforeHdrHistory,
                  "Native HDR job retains chosen settings without document or history changes");
            check(tabs->currentWidget()
                      ->findChild<QLabel *>("renderProvenance")
                      ->text()
                      .contains("HDR"),
                  "Native result identifies applied HDR lighting");
            action->trigger();
            environmentPath->clear();
            auto *engine = setup->findChild<QComboBox *>("renderEngine");
            check(engine && engine->count() == 2, "Native render engine choice exists");
            engine->setCurrentIndex(1);
            check(backend->currentText() == "OPENGL" && !start->isEnabled(),
                  "Eevee requires a fresh proof of the active OpenGL renderer");
            probe->click();
            check(QTest::qWaitFor([&] { return start->isEnabled(); }),
                  "Explicit Eevee device probe enables preview");
            check(QTest::qWaitForWindowFocused(setup), "Eevee render setup owns keyboard focus");
            start->click();
            check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                  "Native Eevee preview completes");
            check(panel.latest() &&
                      panel.latest()->manifest["preset"].toObject()["engine"] == "BLENDER_EEVEE" &&
                      tabs->currentWidget()
                          ->findChild<QLabel *>("renderProvenance")
                          ->text()
                          .contains("indirect lighting approximated"),
                  "Native preview identifies engine and transfer approximation");
            const auto beforeHandoff = encodeDocument(doc);
            const auto handoffHistory = doc.history().total;
            const auto blendPath = files.filePath("native-scene.blend");
            const auto launchProof = files.filePath("scene-launch.txt");
            qputenv("SKETCHYUP_HANDOFF_LAUNCH_PROOF", launchProof.toUtf8());
            check(tabs->currentWidget()
                      ->findChild<QLabel *>("blenderHandoffNotice")
                      ->text()
                      .contains("one way"),
                  "Handoff explains external edits before launch");
            panel.handoffLatest(blendPath, true);
            check(QTest::qWaitFor([&] { return !panel.active(); }, 10000),
                  "Native scene creation finishes asynchronously");
            check(read(blendPath).startsWith("BLENDER17-01v0502"),
                  "Native handoff saves verified scene bytes");
            check(QTest::qWaitFor([&] { return QFileInfo::exists(launchProof); }),
                  "External Blender launch starts after file publication");
            check(read(launchProof) == blendPath.toUtf8(),
                  "External Blender receives explicit saved scene path");
            qunsetenv("SKETCHYUP_HANDOFF_LAUNCH_PROOF");
            QFile external(blendPath);
            check(external.open(QIODevice::WriteOnly) && external.write("external edit") == 13,
                  "Simulate an external scene edit");
            external.close();
            check(encodeDocument(doc) == beforeHandoff && doc.history().total == handoffHistory,
                  "Scene handoff and external edits never change native model/history");
            provenance = tabs->currentWidget()->findChild<QLabel *>("renderProvenance");
            doc = Document();
            panel.refreshProvenance();
            check(provenance->text().contains("another model session"),
                  "Replacement document never adopts old render provenance");
            tabs->setCurrentIndex(0);
            while (tabs->count() > 1)
                tabs->tabCloseRequested(1);
            check(tabs->count() == 1 && !panel.latest(), "Result close releases result");
            tabs->tabCloseRequested(0);
            check(tabs->count() == 1, "Model tab cannot close");
            std::cerr << "Native render: checking the Jobs window and concurrent queue\n";
            panel.showJobs();
            auto *jobs = window.findChild<QDialog *>("renderJobs");
            auto *jobList = jobs->findChild<QTreeWidget *>("renderJobList");
            auto *openJob = jobs->findChild<QPushButton *>("openStoredRender");
            auto *removeJob = jobs->findChild<QPushButton *>("removeStoredRender");
            check(jobs->isVisible() && jobList->topLevelItemCount() >= 8,
                  "Jobs retains failed and completed work after result tabs close");
            for (int i = 0; i < jobList->topLevelItemCount(); ++i) {
                if (jobList->topLevelItem(i)->text(0) == "completed") {
                    jobList->setCurrentItem(jobList->topLevelItem(i));
                    break;
                }
            }
            check(openJob->isEnabled(), "Completed image can be reopened from Jobs");
            openJob->click();
            check(panel.latest() && tabs->count() == 2,
                  "Closed result reopens from verified disk pixels");
            const auto count = jobList->topLevelItemCount();
            removeJob->click();
            check(jobList->topLevelItemCount() == count - 1 && tabs->count() == 1,
                  "Explicit removal cleans retained job and its open result tab");
            jobs->findChild<QPushButton *>("clearStoredRenders")->click();
            check(jobList->topLevelItemCount() == 0, "Native cleanup removes all finished jobs");
            doc.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
            worker = BlenderJob::Options{};
            worker.executable = executable("hang");
            panel.start(settings, worker, false);
            check(QTest::qWaitFor([&] { return panel.status() == "Rendering"; }),
                  "First native queued worker starts");
            panel.start(settings, worker, false);
            check(QTest::qWaitFor([&] {
                      return jobList->topLevelItemCount() == 2 &&
                             jobList->topLevelItem(1)->text(0).startsWith("running");
                  }),
                  "Second native worker runs concurrently");
            worker.executable = executable("success");
            panel.start(settings, worker, false);
            check(QTest::qWaitFor([&] { return jobList->topLevelItemCount() == 3; }),
                  "Third native render queues behind active workers");
            check(jobList->topLevelItem(2)->text(0) == "queued", "Jobs shows queued state");
            check(
                window.findChild<QPushButton *>("renderStatusChip")->text().contains("2 rendering"),
                "Status chip counts all active jobs");
            if (const auto evidence = qEnvironmentVariable("SKETCHYUP_RENDER_JOBS_EVIDENCE");
                !evidence.isEmpty()) {
                check(jobs->grab().save(evidence + "-jobs.png"), "Capture native Jobs list");
                check(window.grab().save(evidence + "-window.png"),
                      "Capture modeling window with queued work");
            }
            jobList->setCurrentItem(jobList->topLevelItem(0));
            jobs->findChild<QPushButton *>("cancelStoredRender")->click();
            check(QTest::qWaitFor([&] { return jobList->topLevelItem(2)->text(0) == "completed"; }),
                  "Cancel advances native queue");
            jobList->setCurrentItem(jobList->topLevelItem(1));
            jobs->findChild<QPushButton *>("cancelStoredRender")->click();
            check(QTest::qWaitFor([&] { return !panel.active(); }),
                  "Native per-job cancellation drains queue");
            check(jobs->findChild<QPlainTextEdit *>("renderJobDetails")
                      ->toPlainText()
                      .contains("runs"),
                  "Jobs exposes retained worker attempt logs");
            jobs->findChild<QPushButton *>("clearStoredRenders")->click();
            worker.executable = executable("success");
            panel.start(settings, worker, false);
            check(QTest::qWaitFor([&] { return !panel.active(); }),
                  "Leave verified image for window restart");
            std::cerr << "Native render: checking animation export and cancellation\n";
            SceneSnapshot animationScene;
            animationScene.camera = SceneCamera{};
            const auto sceneA = createScene(doc, "Animation A", animationScene);
            animationScene.camera->yaw = 90;
            const auto sceneB = createScene(doc, "Animation B", animationScene);
            const auto animationBefore = encodeDocument(doc);
            const auto animationHistory = doc.history().total;
            auto animationSettings = settings;
            animationSettings.camera.reset();
            check(setup->findChild<QPushButton *>("exportSceneAnimation"),
                  "Render setup exposes saved-scene animation export");
            panel.exportAnimation({sceneA, sceneB}, {24, 2, 0}, animationSettings, worker,
                                  files.filePath("native-animation"));
            auto *animationProgress =
                window.findChild<QProgressDialog *>("animationExportProgress");
            check(animationProgress && animationProgress->isVisible(),
                  "Animation progress is native and modeless");
            check(QTest::qWaitFor([&] { return !panel.active(); }, 15000),
                  "Native frame batch completes");
            check(panel.status().contains("completed") &&
                      QFileInfo::exists(files.filePath("native-animation/frame-0003.png")),
                  "Native export publishes complete frame sequence");
            panel.showSetup();
            path->setText(executable("success"));
            backend->setCurrentText("CPU");
            probe->click();
            check(QTest::qWaitFor([&] { return start->isEnabled(); }),
                  "Animation setup verifies selected worker");
            setup->findChild<QSpinBox *>("renderWidth")->setValue(64);
            setup->findChild<QSpinBox *>("renderHeight")->setValue(64);
            bool choseAnimation{};
            QTimer::singleShot(0, &window, [&] {
                auto *sheet = window.findChild<QDialog *>("animationSetup");
                if (!sheet)
                    return;
                sheet->activateWindow();
                if (!QTest::qWaitForWindowFocused(sheet)) {
                    std::cerr << "Animation setup did not receive keyboard focus\n";
                    sheet->reject();
                    return;
                }
                auto *fps = sheet->findChild<QSpinBox *>("animationFps");
                auto *transition = sheet->findChild<QDoubleSpinBox *>("animationTransition");
                auto *hold = sheet->findChild<QDoubleSpinBox *>("animationHold");
                auto *destination = sheet->findChild<QLineEdit *>("animationDestination");
                auto *buttons = sheet->findChild<QDialogButtonBox *>();
                if (!fps || !transition || !hold || !destination || !buttons) {
                    sheet->reject();
                    return;
                }
                fps->setValue(1);
                transition->setValue(1);
                hold->setValue(0);
                destination->setText(files.filePath("native-animation-dialog"));
                if (const auto evidence = qEnvironmentVariable("SKETCHYUP_ANIMATION_EVIDENCE");
                    !evidence.isEmpty())
                    sheet->grab().save(evidence + "-setup.png");
                choseAnimation = true;
                buttons->button(QDialogButtonBox::Save)->click();
                if (sheet->isVisible())
                    sheet->reject();
            });
            setup->findChild<QPushButton *>("exportSceneAnimation")->click();
            check(choseAnimation && QTest::qWaitFor([&] { return !panel.active(); }, 15000) &&
                      QFileInfo::exists(files.filePath("native-animation-dialog/frame-0002.png")),
                  "Native animation dialog chooses scenes, timing and destination and exports "
                  "frames");
            worker.executable = executable("hang");
            panel.exportAnimation({sceneA, sceneB}, {24, 2, 0}, animationSettings, worker,
                                  files.filePath("native-animation-canceled"));
            check(panel.active(), "Animation contributes to render busy state");
            panel.cancel();
            check(QTest::qWaitFor([&] { return !panel.active(); }, 15000) &&
                      panel.status().contains("canceled"),
                  "Native animation cancel reaches terminal status");
            check(encodeDocument(doc) == animationBefore && doc.history().total == animationHistory,
                  "Native animation leaves model and history unchanged");
            check(doc.markSaved(doc.saveStamp()), "Mark disposable fixture saved before closing");
            std::cerr << "Native render: closing the first model window\n";
            jobs->hide();
            check(window.close(), "First render window closes before restart");
        }
        {
            std::cerr << "Native render: reopening window and checking retained result\n";
            Window reopened;
            reopened.resize(1000, 750);
            reopened.show();
            check(QTest::qWaitFor([&] { return reopened.viewport()->rendererReady(); }),
                  "Reopened window renderer ready");
            auto &panel = *reopened.renderPanel();
            panel.showJobs();
            auto *jobs = reopened.findChild<QDialog *>("renderJobs");
            check(jobs && QTest::qWaitForWindowFocused(jobs),
                  "Reopened Jobs window owns keyboard focus");
            auto *list = jobs->findChild<QTreeWidget *>("renderJobList");
            check(list->topLevelItemCount() == 1 && list->topLevelItem(0)->text(0) == "completed",
                  "New window restores durable completed job");
            list->setCurrentItem(list->topLevelItem(0));
            jobs->findChild<QPushButton *>("openStoredRender")->click();
            check(panel.latest() && reopened.findChild<QLabel *>("renderProvenance")
                                        ->text()
                                        .contains("restored capture"),
                  "Restored image never claims current-session provenance");
            jobs->findChild<QPushButton *>("clearStoredRenders")->click();
            std::cerr << "Native render: closing the reopened window\n";
            jobs->hide();
            check(reopened.close(), "Reopened render window closes after the restart checks");
        }
        std::cout << "Native render setup, cancellation, revision capture, result and image save "
                     "passed\n" << std::flush;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
