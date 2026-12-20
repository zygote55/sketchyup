#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/commands.hpp"
#include "automation/native_proposal.hpp"
#include <QAction>
#include <QApplication>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <iostream>
#include <stdexcept>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class Widget> Widget &control(QObject &owner, const char *name) {
    auto *value = owner.findChild<Widget *>(name);
    check(value != nullptr, name);
    return *value;
}

QString stageFace(NativeProposalService &host, NativeProposalService::Connection connection,
                  const Document &document, const QString &operation, int ttl = 60) {
    const auto draft = host.begin(connection, QString::fromStdString(document.identity()),
                                  document.revision(), ttl);
    const auto handle = draft.value("draftHandle").toString();
    const auto face = compactCommandDescription("geometry.face").value("example").toObject();
    const auto staged = host.append(connection, handle, 0, operation, CompactStepClass::Create,
                                    {QJsonObject{{"stepId", "face"}, {"input", face}}});
    check(staged.value("stageVersion") == 1, "Face staged privately");
    const auto receipt = host.preview(connection, handle, 1);
    check(receipt.value("status") == "pending", "Face sealed for native review");
    return receipt.value("proposalHandle").toString();
}

void focusButton(QPushButton &button) {
    button.setFocus(Qt::TabFocusReason);
    if (!QTest::qWaitFor([&] { return button.hasFocus(); }))
        throw std::runtime_error("Could not focus " + button.objectName().toStdString());
}

void activate(QPushButton &button) {
    focusButton(button);
    QTest::keyClick(&button, Qt::Key_Space);
}

void embeddedReservation(const QString &outcomes) {
    QSettings preferences("SketchyUp", "SketchyUp");
    preferences.setValue("assistant/provider", "OpenAI");
    preferences.setValue("assistant/openaiModel", "test-model");
    preferences.setValue("assistant/openaiAuth", "api");
    preferences.setValue("assistant/consentOpenAICompactV1", false);
    AssistantPanel::HostServices services;
    services.outcomeRoot = outcomes;
    Window window(nullptr, services);
    auto &panel = *window.assistantPanel();
    auto &doc = window.document();
    auto &host = panel.proposalService();
    const auto generation = host.startListener({{"geometry.face"}, {}});
    const auto connection = host.connect(generation);
    panel.submit("Reserve the embedded modeling slot before connecting.");
    try {
        host.begin(connection, QString::fromStdString(doc.identity()), doc.revision());
        throw std::runtime_error("External draft took the embedded task's reserved slot");
    } catch (const InspectionError &error) {
        check(error.code() == "PROPOSAL_BUSY", "Client is refused during embedded consent");
    }
    panel.stop();
    const auto draft = host.begin(connection, QString::fromStdString(doc.identity()), doc.revision());
    check(!draft.value("draftHandle").toString().isEmpty(), "Canceling consent frees the review slot");
    host.stopListener(generation);
}

void showReview(Window &window) {
    auto &open = control<QPushButton>(window, "mcpProposalReview");
    check(QTest::qWaitFor([&] { return open.isVisible(); }), "Window shows proposal review action");
    if (QGuiApplication::platformName() == "xcb")
        window.activateWindow();
    check(QTest::qWaitFor([&] { return window.isActiveWindow(); }), "Model window accepts keyboard focus");
    activate(open);
    check(QTest::qWaitFor([&] { return window.assistantPanel()->isVisible(); }),
          "Keyboard access opens the Assistant panel");
}

void reviewInput(const QString &outcomes, bool dark) {
    QSettings preferences("SketchyUp", "SketchyUp");
    preferences.setValue("theme", dark ? 2 : 1);
    preferences.setValue("assistant/provider", "Ollama");
    AssistantPanel::HostServices services;
    services.outcomeRoot = outcomes;
    auto now = StagingSession::Clock::now();
    services.transactions.monotonic = [&] { return now; };
    Window window(nullptr, services);
    auto &panel = *window.assistantPanel();
    auto &doc = window.document();
    auto &host = panel.proposalService();
    const auto generation = host.startListener({{"geometry.face"}, {}});
    auto connection = host.connect(generation);
    window.resize(dark ? 640 : 1200, dark ? 480 : 800);
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "Native window exposed");

    const auto original = doc.revision();
    stageFace(host, connection, doc, "first");
    try {
        panel.submit("Try to create a face while review is owned by MCP.");
        throw std::runtime_error("Embedded request took the occupied review slot");
    } catch (const InspectionError &error) {
        check(error.code() == "PROPOSAL_BUSY", "Embedded task refused before provider startup");
    }
    host.disconnect(connection);
    check(doc.revision() == original && host.review(), "Detached seal remains private and reviewable");
    showReview(window);
    auto &apply = control<QPushButton>(panel, "assistantExternalApply");
    auto &discard = control<QPushButton>(panel, "assistantExternalDiscard");
    auto &measured = control<QPlainTextEdit>(panel, "assistantExternalMeasurements");
    check(apply.isVisible() && discard.isVisible(), "Review shows keyboard Apply and Discard");
    check(measured.toPlainText().contains("Before") && measured.toPlainText().contains("Proposed")
              && measured.toPlainText().contains("×"),
          "Review shows numerical changes without images");
    activate(apply);
    check(doc.bodies().size() == 1 && doc.history().total == 1 && !host.review(),
          "Keyboard Apply publishes one native edit");
    apply.click();
    check(doc.history().total == 1, "Duplicate Apply does not publish again");
    control<QAction>(window, "edit.undo").trigger();
    check(doc.bodies().empty(), "One native Undo reverses the proposal");

    connection = host.connect(generation);
    stageFace(host, connection, doc, "discard");
    panel.refresh();
    activate(discard);
    check(!host.review() && doc.bodies().empty(), "Keyboard Discard retires the seal");

    stageFace(host, connection, doc, "old_action");
    panel.refresh();
    // Keep the first button press active while a successor replaces the displayed review.
    focusButton(apply);
    QTest::keyPress(&apply, Qt::Key_Space);
    host.discard(host.review()->pair);
    stageFace(host, connection, doc, "successor");
    panel.refresh();
    QTest::keyRelease(&apply, Qt::Key_Space);
    check(host.review() && doc.bodies().empty(), "A held Apply key cannot approve a successor");

    const auto center = apply.rect().center();
    QTest::mousePress(&apply, Qt::LeftButton, Qt::NoModifier, center);
    host.discard(host.review()->pair);
    stageFace(host, connection, doc, "mouse_successor");
    panel.refresh();
    for (const auto position : {QPoint(-20, -20), center}) {
        QMouseEvent move(QEvent::MouseMove, position, apply.mapToGlobal(position),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&apply, &move);
    }
    QTest::mouseRelease(&apply, Qt::LeftButton, Qt::NoModifier, center);
    check(host.review() && doc.bodies().empty(), "A held Apply pointer cannot approve a successor");
    const auto edited = doc.addFace({{{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}});
    panel.refresh();
    check(!host.review() && doc.bodies().contains(edited) && doc.bodies().size() == 1,
          "A competing human edit retires the proposal and remains in history");

    stageFace(host, connection, doc, "expiry", 5);
    host.disconnect(connection);
    now += std::chrono::seconds(6);
    check(QTest::qWaitFor([&] { return !host.review() && !window.viewport()->hasAssistantPreview(); }),
          "A detached proposal expires on the host timer");
    host.stopListener(generation);
}

void lostReply(const QString &outcomes) {
    QSettings("SketchyUp", "SketchyUp").setValue("assistant/provider", "None");
    bool armed{};
    AssistantPanel::HostServices services;
    services.outcomeRoot = outcomes;
    services.transactions.fault = [&](OutcomeStore::Phase point) {
        if (armed && point == OutcomeStore::Phase::AfterRename)
            throw std::runtime_error("Injected lost publication reply");
    };
    Window window(nullptr, services);
    auto &panel = *window.assistantPanel();
    auto &doc = window.document();
    auto &host = panel.proposalService();
    const auto generation = host.startListener({{"geometry.face"}, {}});
    const auto connection = host.connect(generation);
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "Recovery fixture window exposed");
    stageFace(host, connection, doc, "uncertain");
    showReview(window);
    armed = true;
    activate(control<QPushButton>(panel, "assistantExternalApply"));
    check(panel.uncertain() && doc.bodies().empty() && !window.viewport()->isEnabled(),
          "Uncertain publication fences native editing");
    host.stopListener(generation);
    check(!window.close() && window.isVisible(), "Uncertainty blocks close before a save prompt");
    armed = false;
    auto &reconcile = control<QPushButton>(panel, "assistantReconcile");
    check(reconcile.isVisible(), "Recovery is available with no provider or listener");
    activate(reconcile);
    check(!panel.uncertain() && window.viewport()->isEnabled() && doc.history().total == 1,
          "Keyboard reconciliation publishes the verified edit once");
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir settings, outcomes;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    setDefaultViewportFormat(format);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QSettings("SketchyUp", "SketchyUp").setValue("recoverySeconds", 0);
    try {
        check(settings.isValid() && outcomes.isValid(), "Fixture directories created");
        reviewInput(outcomes.path(), false);
        reviewInput(outcomes.path(), true);
        lostReply(outcomes.path());
        embeddedReservation(outcomes.path());
        std::cout << "Native MCP proposal review input passed\n";
    } catch (const std::exception &error) {
        std::cerr << "Native MCP proposal review input: " << error.what() << '\n';
        return 1;
    }
}
