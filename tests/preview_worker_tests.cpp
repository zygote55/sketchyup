#include "automation/inspection.hpp"
#include "automation/preview_worker.hpp"
#include "preview/protocol.hpp"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
using namespace sketchy;
using namespace sketchy::preview;

const QByteArray job = R"({"version":1,"width":4,"height":3,"lines":[],"triangles":[]})";

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

QString reason(const InspectionError &error) { return error.details()["reason"].toString(); }

void refusal(const std::function<void()> &call, const char *code, const char *expectedReason) {
    try {
        call();
    } catch (const InspectionError &error) {
        require(error.code() == code && reason(error) == expectedReason, "Unexpected refusal");
        return;
    }
    throw std::runtime_error("Expected preview refusal");
}

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
void writeBytes(QByteArrayView bytes) {
    require(std::fwrite(bytes.data(), 1, bytes.size(), stdout) ==
                static_cast<size_t>(bytes.size()),
            "Fixture write failed");
    require(std::fflush(stdout) == 0, "Fixture flush failed");
}

void frame(Frame frameType, QByteArrayView payload = {}) {
    const auto type = static_cast<char>(frameType);
    writeBytes(QByteArrayView(&type, 1));
    writeBytes(encodeNumber(payload.size()));
    writeBytes(payload);
}

void writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),
            "Fixture file write failed");
}

int standIn(const QString &directory) {
    QFile caseFile(directory + "/preview-case");
    require(caseFile.open(QIODevice::ReadOnly), "Missing fixture case");
    const auto mode = caseFile.readAll();
    require(!qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("LD_PRELOAD") &&
                !qEnvironmentVariableIsSet("SKETCHYUP_PREVIEW_TEST_SECRET") &&
                qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen",
            "Fixture received unexpected environment");
    if (mode == "wrong-version") {
        writeBytes("SKPREV00/irrelevant\n");
        return 0;
    }

    writeBytes(handshake);
    if (mode == "sandbox" || mode == "fonts") {
        const auto value = static_cast<char>(mode == "sandbox" ? Error::sandbox : Error::fonts);
        frame(Frame::error, QByteArrayView(&value, 1));
        return 0;
    }
    frame(Frame::qtStarting);
    if (mode == "qt-crash")
        std::abort();
    frame(Frame::fontsStarting);
    if (mode == "font-crash")
        std::abort();
    frame(Frame::ready, QByteArray(digestSize, 'F'));

    char header[4];
    require(std::fread(header, 1, sizeof header, stdin) == sizeof header,
            "Fixture input length is missing");
    QByteArray received(decodeNumber(header), Qt::Uninitialized);
    require(std::fread(received.data(), 1, received.size(), stdin) ==
                static_cast<size_t>(received.size()) &&
                std::getchar() == EOF && received == job,
            "Fixture private input differs from the submitted job");

    if (mode == "cancel" || mode == "timeout" || mode == "parent-death") {
        // A worker that ignores termination must still be killed and reaped.
        std::signal(SIGTERM, SIG_IGN);
        require(QDir(directory).mkdir("preview-pid-" + QString::number(::getpid())),
                "Fixture could not report its PID");
        for (;;)
            ::pause();
    }
    if (mode == "crash")
        std::abort();
    if (mode == "diagnostics") {
        const QByteArray noise(diagnosticsLimit + 1, 'x');
        std::fwrite(noise.constData(), 1, noise.size(), stderr);
        return 0;
    }
    if (mode == "oversized") {
        writeBytes("P");
        writeBytes(encodeNumber(pngHeaderSize + pngLimit + 1));
        return 0;
    }
    if (mode == "truncated") {
        writeBytes("P");
        writeBytes(encodeNumber(pngHeaderSize + 10));
        writeBytes("partial");
        return 0;
    }

    QImage image(4, 3, QImage::Format_RGB32);
    image.fill(Qt::white);
    image.setColorSpace(QColorSpace::SRgb);
    QByteArray png;
    QBuffer buffer(&png);
    require(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"),
            "Fixture could not encode PNG");
    if (mode == "bad-crc")
        png.back() = png.back() ^ 1;
    const auto digest = mode == "bad-digest" ? QByteArray(digestSize, '0')
                                             : QCryptographicHash::hash(png, QCryptographicHash::Sha256);
    frame(Frame::png, encodeNumber(4) + encodeNumber(3) + digest + png);
    if (mode == "trailing")
        writeBytes("unexpected bytes");
    return 0;
}

QStringList pidMarkers(const QString &directory) {
    return QDir(directory).entryList({"preview-pid-*"}, QDir::Dirs);
}

pid_t fixturePid(const QString &directory) {
    const auto markers = pidMarkers(directory);
    require(markers.size() == 1, "Fixture did not start");
    bool ok = false;
    const auto pid = markers.front().sliced(qsizetype(sizeof("preview-pid-") - 1)).toInt(&ok);
    require(ok && pid > 0, "Fixture PID is invalid");
    return pid;
}

void confirmReaped(const QString &directory) {
    require(::kill(fixturePid(directory), 0) < 0 && errno == ESRCH, "Fixture was not reaped");
}

void confirmParentDeath(QProcess &driver, const QString &directory) {
    QElapsedTimer timer;
    timer.start();
    while (pidMarkers(directory).isEmpty() && driver.state() != QProcess::NotRunning &&
           timer.elapsed() < 3000)
        QThread::msleep(10);
    const auto child = fixturePid(directory);
    driver.kill();
    require(driver.waitForFinished(3000), "Fixture driver did not exit");

    timer.restart();
    do {
        int status = 0;
        const auto reaped = ::waitpid(child, &status, WNOHANG);
        if (reaped == child) {
            require(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
                    "Unexpected exit after parent death");
            return;
        }
        require(reaped == 0 || errno == EINTR, "Could not reap orphaned fixture");
        QThread::msleep(10);
    } while (timer.elapsed() < 3000);
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    throw std::runtime_error("Helper survived death of its parent");
}

int runFixtures(const QByteArray &mode) {
    const QString directory = QCoreApplication::applicationDirPath();
    qputenv("DISPLAY", ":42");
    qputenv("SKETCHYUP_PREVIEW_TEST_SECRET", "fixture-only");
    const auto launch = [] { renderPreviewJob(job, {}, nullptr, QSize(4, 3)); };
    if (mode == "missing") {
        refusal(launch, "RENDER_UNAVAILABLE", "helper_missing");
    } else if (mode == "wrong-version") {
        refusal(launch, "RENDER_UNAVAILABLE", "helper_incompatible");
    } else if (mode == "sandbox" || mode == "fonts" || mode == "qt-crash" ||
               mode == "font-crash") {
        const auto expected = mode == "sandbox" ? "sandbox_unavailable"
                              : mode == "qt-crash" ? "offscreen_unavailable"
                                                  : "fonts_unavailable";
        refusal(launch, "RENDER_UNAVAILABLE", expected);
    } else if (mode == "crash") {
        refusal(launch, "RENDER_FAILED", "helper_crash");
    } else if (mode == "cancel") {
        refusal([&] { renderPreviewJob(job, [&] { return !pidMarkers(directory).isEmpty(); }); },
                "RENDER_CANCELED", "canceled");
        confirmReaped(directory);
    } else if (mode == "parent-death") {
        launch();
        throw std::runtime_error("Parent-death fixture completed");
    } else if (mode == "timeout") {
        QElapsedTimer timer;
        timer.start();
        refusal(launch, "RENDER_TIMEOUT", "deadline");
        require(timer.elapsed() >= 9950 && timer.elapsed() < 15'000, "Wrong preview deadline");
        confirmReaped(directory);
    } else if (mode == "wrong-dimensions") {
        refusal([] { renderPreviewJob(job, {}, nullptr, QSize(5, 3)); }, "RENDER_FAILED",
                "invalid_helper_reply");
    } else if (mode == "valid") {
        QString fingerprint;
        const auto png = renderPreviewJob(job, {}, &fingerprint, QSize(4, 3));
        require(QImage::fromData(png, "PNG").size() == QSize(4, 3), "Invalid fixture PNG");
        require(fingerprint == QString::fromLatin1(QByteArray(digestSize, 'F').toHex()),
                "Wrong runtime fingerprint");
    } else {
        refusal(launch, "RENDER_FAILED", "invalid_helper_reply");
    }
    return 0;
}

void runIsolated(const QByteArray &mode) {
    QTemporaryDir directory;
    require(directory.isValid(), "Could not make fixture directory");
    const auto executable = directory.filePath("preview_worker_tests");
    const auto source = QCoreApplication::applicationFilePath();
    require(QFile::copy(source, executable), "Could not stage test driver");
    if (mode != "missing")
        require(QFile::copy(source, directory.filePath("sketchyup-preview-worker")),
                "Could not stage test helper");
    writeFile(directory.filePath("preview-case"), mode);
    if (mode == "parent-death")
        require(::prctl(PR_SET_CHILD_SUBREAPER, 1UL, 0UL, 0UL, 0UL) == 0,
                "Could not prepare to reap orphaned fixture");
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(executable, {"--fixture", QString::fromLatin1(mode)});
    require(process.waitForStarted(), "Isolated fixture did not start");
    if (mode == "parent-death")
        return confirmParentDeath(process, directory.path());
    require(process.waitForFinished(20'000) && process.exitStatus() == QProcess::NormalExit &&
                process.exitCode() == 0,
            "Isolated fixture failed");
}
#endif

int runReal() {
    try {
        QString fingerprint;
        const auto first = renderPreviewJob(job, {}, &fingerprint, QSize(4, 3));
        require(QImage::fromData(first, "PNG").size() == QSize(4, 3), "Invalid real PNG");
        require(fingerprint.size() == 2 * digestSize, "Missing runtime fingerprint");
        require(first == renderPreviewJob(job, {}, nullptr, QSize(4, 3)),
                "Repeated previews yielded different PNG bytes");
    } catch (const InspectionError &error) {
        if (error.code() == "RENDER_UNAVAILABLE") {
            std::fprintf(stderr, "Preview runtime unavailable (%s)\n", qPrintable(reason(error)));
            return 77;
        }
        throw;
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
    if (QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == "sketchyup-preview-worker")
        return standIn(QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath());
#endif
    QCoreApplication app(argc, argv);
    try {
        const auto arguments = app.arguments();
        if (arguments.size() == 2 && arguments[1] == "--real")
            return runReal();
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
        if (arguments.size() == 3 && arguments[1] == "--fixture")
            return runFixtures(arguments[2].toLatin1());
        for (const QByteArray mode : {"missing", "wrong-version", "sandbox", "fonts", "qt-crash",
                                      "font-crash", "crash", "diagnostics", "oversized", "truncated",
                                      "bad-digest", "bad-crc", "trailing", "wrong-dimensions",
                                      "cancel", "timeout", "parent-death", "valid"})
            runIsolated(mode);
#else
        refusal([] { renderPreviewJob(job); }, "RENDER_UNAVAILABLE", "sandbox_unavailable");
#endif
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
