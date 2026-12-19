#include "app/surface_format.hpp"
#include "app/window.hpp"
#include "automation/mcp.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QLabel>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using sketchy::Window;

void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class Widget> Widget &control(QObject &parent, const char *name) {
    auto *widget = parent.findChild<Widget *>(name);
    check(widget != nullptr, name);
    return *widget;
}

QDialog &connectionDialog(Window &window) {
    QDialog *visible = nullptr;
    check(QTest::qWaitFor([&] {
        for (auto *dialog : window.findChildren<QDialog *>("mcpInspectDialog")) {
            if (dialog->isVisible()) {
                visible = dialog;
                return true;
            }
        }
        return false;
    }), "Local MCP Inspect dialog visible");
    return *visible;
}

void openFromCommands(Window &window) {
    // Ctrl+K opens a modal command palette. Enter the search once its loop runs.
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("commandPalette");
        if (!dialog || !dialog->isVisible())
            return;
        timer.stop();
        if (auto *query = dialog->findChild<QLineEdit *>("paletteQuery")) {
            QTest::keyClicks(query, "MCP Inspect");
            QTest::keyClick(query, Qt::Key_Return);
        }
        if (dialog->isVisible())
            dialog->reject();
    });
    timer.start(10);
    QTest::keyClick(window.viewport(), Qt::Key_K, Qt::ControlModifier);
}

QString start(Window &window, bool thumbnails, bool propose = false) {
    auto &dialog = connectionDialog(window);
    check(QTest::qWaitForWindowActive(&dialog), "MCP consent window accepts keyboard focus");
    auto &profile = control<QComboBox>(dialog, "mcpConsentProfile");
    check(profile.currentText() == "Inspect", "Every new consent defaults to Inspect");
    if (propose) {
        profile.setFocus(Qt::TabFocusReason);
        check(QTest::qWaitFor([&] { return profile.hasFocus(); }), "Profile receives focus");
        QTest::keyClick(&profile, Qt::Key_Down);
    }
    check(profile.currentText() == (propose ? "Propose" : "Inspect"), "Explicit profile selected");
    auto &images = control<QCheckBox>(dialog, "mcpInspectImages");
    check(images.isVisible() && !images.isChecked(), "Every new grant starts with images off");
    auto &button = control<QPushButton>(dialog, "mcpInspectStart");
    check(!button.isDefault(), "Starting requires an explicit action");
    if (thumbnails) {
        images.setFocus(Qt::TabFocusReason);
        check(QTest::qWaitFor([&] { return images.hasFocus(); }), "Image permission receives focus");
        QTest::keyClick(&images, Qt::Key_Space);
        check(images.isChecked(), "Space opts in to viewport images");
    }
    QSignalSpy clicked(&button, &QPushButton::clicked);
    button.setFocus();
    if (!QTest::qWaitFor([&] { return button.hasFocus(); })) {
        const auto *focus = QApplication::focusWidget();
        throw std::runtime_error(
            QString("Start could not receive focus. Visible=%1 Enabled=%2 Policy=%3 Focus=%4 "
                    "Dialog active=%5")
                .arg(button.isVisible()).arg(button.isEnabled()).arg(int(button.focusPolicy()))
                .arg(focus ? focus->objectName() : QString("none")).arg(dialog.isActiveWindow())
                .toStdString());
    }
    QTest::keyClick(&button, Qt::Key_Space);
    check(clicked.size() == 1, "Space activates the focused Start button");
    auto &command = control<QLineEdit>(dialog, "mcpInspectCommand");
    if (!command.isVisible()) {
        const auto &error = control<QLabel>(dialog, "mcpInspectError");
        throw std::runtime_error(error.isVisible()
                                     ? "Listener startup error: " + error.text().toStdString()
                                     : "Start did not activate the connection");
    }
    check(command.isReadOnly(), "Active connection shows a read-only command");
    auto &status = control<QPushButton>(window, "mcpInspectStatus");
    check(status.isVisible(), "Active status shown in the main window");
    check(status.text() == (propose ? "MCP Propose active" : "MCP Inspect active"),
          "Window shows the active profile");
    return command.text();
}

QString endpoint(const QString &command) {
    const auto match = QRegularExpression(" --mcp-connect '([^']+)'$").match(command);
    check(match.hasMatch(), "Command contains the generated bridge endpoint");
    const auto path = match.captured(1);
    struct stat info {};
    check(::stat(QFile::encodeName(QFileInfo(path).absolutePath()).constData(), &info) == 0 &&
              S_ISDIR(info.st_mode) && info.st_uid == geteuid() && (info.st_mode & 0777) == 0700,
          "Socket directory is private and user-owned");
    check(::lstat(QFile::encodeName(path).constData(), &info) == 0 &&
              S_ISSOCK(info.st_mode) && info.st_uid == geteuid() && (info.st_mode & 0077) == 0,
          "Socket is private and user-owned");
    return path;
}

QJsonObject request(QIODevice &transport, const QString &method, QJsonObject params = {},
                    int expectedError = 0) {
    params["_meta"] = QJsonObject{
        {"io.modelcontextprotocol/protocolVersion", sketchy::mcpProtocolVersion},
        {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}};
    static int sequence{};
    const auto id = ++sequence;
    const auto line = QJsonDocument(QJsonObject{{"jsonrpc", "2.0"},
                                                {"id", id},
                                                {"method", method},
                                                {"params", params}})
                          .toJson(QJsonDocument::Compact) +
                      '\n';
    check(transport.write(line) == line.size(), "MCP request queued");
    check(QTest::qWaitFor([&] { return transport.canReadLine(); }), "MCP reply received");
    const auto received = transport.readLine();
    const auto reply = QJsonDocument::fromJson(received).object();
    const auto result = expectedError ? reply.value("error").toObject()
                                      : reply.value("result").toObject();
    if (reply["id"].toInt() != id || result.isEmpty() ||
        (expectedError && result.value("code").toInt() != expectedError)) {
        throw std::runtime_error(
            QString("Invalid MCP reply to %1: %2").arg(method, QString::fromUtf8(received.left(1024)))
                .toStdString());
    }
    return result;
}

void connectClient(QLocalSocket &client, const QString &path) {
    client.connectToServer(path);
    check(QTest::qWaitFor([&] { return client.state() == QLocalSocket::ConnectedState; }),
          "Local client connected");
    request(client, "server/discover");
}

bool advertises(QIODevice &transport, const QString &name) {
    const auto tools = request(transport, "tools/list")["tools"].toArray();
    check(!tools.isEmpty(), "Inspect tool catalog available");
    for (const auto &tool : tools)
        if (tool.toObject()["name"] == name)
            return true;
    return false;
}

void checkRevoked(Window &window, QLocalSocket &client, const QString &path) {
    check(QTest::qWaitFor([&] { return client.state() == QLocalSocket::UnconnectedState; }),
          "Existing client disconnected");
    check(!QFileInfo::exists(path) && !QFileInfo::exists(QFileInfo(path).absolutePath()),
          "Endpoint and its private directory removed");
    check(!control<QPushButton>(window, "mcpInspectStatus").isVisible(), "Active status cleared");
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir settings;
    qputenv("XDG_CONFIG_HOME", settings.path().toUtf8());
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    sketchy::setDefaultViewportFormat(format);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QSettings("SketchyUp", "SketchyUp").setValue("recoverySeconds", 0);
    try {
        Window window;
        const QString model = "examples/m4-room-study.sketchyup";
        window.openPath(model);
        const auto identity = window.document().identity();
        window.resize(1000, 750);
        window.show();
        check(QTest::qWaitForWindowExposed(&window), "Native window exposed");
        window.activateWindow();
        window.viewport()->setFocus();
        check(QTest::qWaitFor([&] { return window.viewport()->hasFocus(); }), "Viewport focused");
        auto &action = control<QAction>(window, "view.mcpInspect");
        check(!control<QPushButton>(window, "mcpInspectStatus").isVisible(), "Idle on startup");
        openFromCommands(window);
        QPointer<QDialog> cancel(&connectionDialog(window));
        check(!control<QCheckBox>(*cancel, "mcpInspectImages").isChecked(),
              "Consent defaults to images off");
        QTest::keyClick(cancel, Qt::Key_Return);
        check((!cancel || !cancel->isVisible()) &&
                  !control<QPushButton>(window, "mcpInspectStatus").isVisible(),
              "The consent prompt's default action leaves Inspect off");

        window.activateWindow();
        check(QTest::qWaitForWindowActive(&window), "Focus returns after canceled consent");
        action.trigger();
        const auto command = start(window, false);
        const auto firstPath = endpoint(command);
        QPointer<QDialog> active(&connectionDialog(window));
        auto &copy = control<QPushButton>(*active, "mcpInspectCopy");
        QTest::keyClick(&copy, Qt::Key_Space);
        check(QApplication::clipboard()->text() == command, "Copy provides the displayed command");
        QProcess bridge;
        bridge.start("/bin/sh", {"-c", "exec " + command});
        check(bridge.waitForStarted(), "Displayed command starts the stdio bridge");
        request(bridge, "server/discover");
        check(!advertises(bridge, "view.thumbnail"), "Default grant omits thumbnail access");
        check(!advertises(bridge, "model.draft_begin"), "Inspect omits proposal controls");
        QLocalSocket first;
        connectClient(first, firstPath);
        request(first, "tools/call",
                {{"name", "view.thumbnail"}, {"arguments", QJsonObject{}}}, -32602);
        QTest::keyClick(active, Qt::Key_Escape);
        check(!active || !active->isVisible(), "Management dialog closes");
        check(first.state() == QLocalSocket::ConnectedState, "Closing the dialog preserves access");
        action.trigger();
        auto &revoke = control<QPushButton>(connectionDialog(window), "mcpInspectRevoke");
        QTest::keyClick(&revoke, Qt::Key_Space);
        checkRevoked(window, first, firstPath);
        check(QTest::qWaitFor([&] { return bridge.state() == QProcess::NotRunning; }),
              "Revocation closes the stdio bridge's existing session");

        action.trigger();
        const auto secondPath = endpoint(start(window, true));
        check(secondPath != firstPath, "New consent creates a fresh endpoint");
        QLocalSocket second;
        connectClient(second, secondPath);
        check(advertises(second, "view.thumbnail"), "Explicit grant exposes thumbnail access");
        window.openPath(model);
        check(window.document().identity() == identity, "Reopened model has the same identity");
        checkRevoked(window, second, secondPath);

        action.trigger();
        const auto thirdPath = endpoint(start(window, false, true));
        QLocalSocket third;
        connectClient(third, thirdPath);
        check(advertises(third, "model.draft_begin"), "Explicit Propose grants draft access");
        check(!advertises(third, "view.thumbnail"), "Propose also defaults to images off");
        check(!advertises(third, "model.commit"), "Propose leaves Apply with the window");
        Window other;
        check(control<QPushButton>(other, "mcpInspectStatus").isHidden(),
              "Propose consent is local to the granting window");
        QTest::keyClick(&connectionDialog(window), Qt::Key_Escape);
        check(window.close(), "Window closes with a live Propose connection");
        checkRevoked(window, third, thirdPath);
        std::cout << "Native MCP consent passed\n";
    } catch (const std::exception &error) {
        std::cerr << "Native MCP consent: " << error.what() << '\n';
        return 1;
    }
}
