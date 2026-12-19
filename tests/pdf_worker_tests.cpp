#include "automation/pdf_worker.hpp"
#include "core/assets.hpp"
#include "core/drawing_sheets.hpp"
#include "core/scenes.hpp"
#include "io/drawing_items.hpp"
#include "preview/pdf_protocol.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QThread>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
using namespace sketchy;
using namespace sketchy::pdf_worker;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

struct Fixture {
    Document doc;
    Id scene{}, first{}, second{}, view{};

    Fixture() {
        doc.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}}}, "Slab");
        SceneSnapshot plan;
        plan.camera = SceneCamera{};
        plan.camera->target = {1, .5, 0};
        plan.camera->pitch = 90;
        plan.camera->orthographic = true;
        scene = createScene(doc, "Plan", plan);
        first = createDrawingSheet(doc, "Ground floor", {420, 297}, "A-101", 10);
        second = createDrawingSheet(doc, "Detail", {210, 297}, "A-102", 10);
        DrawingViewRecord record;
        record.name = "Slab plan";
        record.sheet = first;
        record.source.scene = scene;
        record.frame = {20, 20, 150, 100};
        record.scaleDenominator = 50;
        view = createDrawingView(doc, record);
        record.name = "Slab detail";
        record.sheet = second;
        createDrawingView(doc, record);
        createAsset(doc, "Unrelated image", "image/png",
                    std::make_shared<AssetPayload>(std::vector<std::uint8_t>{1, 2, 3, 4}));
        DrawingTextItem note;
        note.frame = {20, 140, 80, 20};
        note.text = "Slab plan notes";
        note.font.family = "Missing Project Font";
        createDrawingItem(doc, first, note);
    }

    SheetExportOptions options() const {
        SheetExportOptions options;
        options.allowChanged = true;
        return options;
    }
};

void expectRefusal(const std::function<void()> &call, const char *code, const char *reason) {
    try {
        call();
    } catch (const PreviewError &error) {
        require(error.code == code && error.reason == reason, "Unexpected worker error");
        return;
    }
    throw std::runtime_error("Expected a worker refusal");
}

void expectBlocked(const Fixture &fixture, const char *code) {
    try {
        renderCompactSheetPdf(fixture.doc, fixture.options());
    } catch (const SheetExportError &error) {
        require(error.code() == "EXPORT_BLOCKED" && error.preflight() &&
                    error.preflight()->blocked(),
                "Expected a blocking preflight");
        for (const auto &finding : error.preflight()->findings)
            if (finding.code == code && finding.severity == SheetExportSeverity::Blocking)
                return;
        throw std::runtime_error("Expected a specific blocking finding");
    }
    throw std::runtime_error("Expected sheet export to be blocked");
}

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
void writeBytes(QByteArrayView bytes) {
    require(std::fwrite(bytes.data(), 1, bytes.size(), stdout) == size_t(bytes.size()) &&
                std::fflush(stdout) == 0,
            "Fixture couldn't write");
}

void frame(Frame type, QByteArrayView bytes = {}) {
    const char tag = static_cast<char>(type);
    writeBytes(QByteArrayView(&tag, 1));
    writeBytes(encodeNumber(bytes.size()));
    writeBytes(bytes);
}

void errorFrame(Error error) {
    const char value = static_cast<char>(error);
    frame(Frame::error, QByteArrayView(&value, 1));
}

QStringList pidMarkers(const QString &directory) {
    return QDir(directory).entryList({"pdf-pid-*"}, QDir::Dirs);
}

pid_t fixturePid(const QString &directory) {
    const auto markers = pidMarkers(directory);
    require(markers.size() == 1, "Fixture did not report its PID");
    bool ok = false;
    const auto pid = markers.front().sliced(8).toInt(&ok);
    require(ok && pid > 0, "Fixture reported an invalid PID");
    return pid;
}

int standIn(const QString &directory) {
    QFile modeFile(directory + "/pdf-mode");
    require(modeFile.open(QIODevice::ReadOnly), "Missing fixture mode");
    const auto mode = modeFile.readAll();
    require(::fcntl(55, F_GETFD) == -1 && errno == EBADF, "Fixture inherited a descriptor");
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    require(QFileInfo(runtime).isDir(), "Fixture did not receive a private startup directory");
    require(!qEnvironmentVariableIsSet("DISPLAY") &&
                !qEnvironmentVariableIsSet("SKETCHYUP_PDF_TEST_SECRET") &&
                qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen",
            "Fixture received unexpected environment");
    if (mode == "version") {
        writeBytes("SKPDF000/irrelevant\n");
        return 0;
    }
    writeBytes(handshake);
    if (mode == "sandbox" || mode == "fonts") {
        errorFrame(mode == "sandbox" ? Error::sandbox : Error::fonts);
        return 0;
    }
    frame(Frame::qtStarting);
    if (mode == "qt-crash")
        std::abort();
    frame(Frame::fontsStarting);
    if (mode == "font-crash")
        std::abort();
    frame(Frame::ready);

    char length[4];
    require(std::fread(length, 1, sizeof length, stdin) == sizeof length, "Missing job length");
    const auto size = decodeNumber(length);
    require(size > 4 && size <= inputLimit, "Fixture received an unbounded job");
    QByteArray bytes(size, Qt::Uninitialized);
    require(std::fread(bytes.data(), 1, size, stdin) == size && std::getchar() == EOF,
            "Fixture did not receive one complete job");
    require(!QFileInfo::exists(runtime), "Private startup directory survived readiness");
    const auto job = QJsonDocument::fromJson(bytes.mid(4, decodeNumber(bytes.constData()))).object();
    const auto model = job["model"].toObject();
    const auto assets = model["assets"].toArray();
    const auto asset = assets.isEmpty() ? QJsonObject{} : assets.first().toObject();
    require(job.size() == 4 && job["allowChanged"] == true &&
                model["assetStorage"] == "external" && model["drawingViews"].toArray().size() == 1 &&
                asset["missing"] == true && asset["bytes"] == "0" && asset["data"].isNull() &&
                !bytes.contains(directory.toUtf8()),
            "Fixture received unexpected job data");

    if (mode == "cancel" || mode == "parent-death" || mode == "timeout") {
        std::signal(SIGTERM, SIG_IGN);
        require(QDir(directory).mkdir("pdf-pid-" + QString::number(::getpid())),
                "Fixture could not report its PID");
        for (;;)
            ::pause();
    }
    if (mode == "crash")
        std::abort();
    if (mode == "pdf-limit") {
        errorFrame(Error::pdfBytes);
        return 0;
    }
    if (mode == "diagnostics") {
        const QByteArray noise(diagnosticsLimit + 1, 'x');
        std::fwrite(noise.constData(), 1, noise.size(), stderr);
        return 0;
    }

    const auto sheet = model["drawingSheets"].toArray().first().toObject();
    const auto sync = QByteArray("%PDF-1.4\n1 0 obj\n<<>>\nendobj\n");
    const auto pdf = sync + "xref\n0 2\n0000000000 65535 f \n0000000009 00000 n \n"
                            "trailer\n<< /Size 2 >>\nstartxref\n" +
                     QByteArray::number(sync.size()) + "\n%%EOF\n";
    const auto digest = QCryptographicHash::hash(pdf, QCryptographicHash::Sha256);
    const QJsonObject page{{"page", 1},
                           {"sheet", sheet["id"]},
                           {"number", sheet["number"]},
                           {"name", sheet["name"]},
                           {"paperMm", QJsonObject{{"width", 420}, {"height", 297}}}};
    const QJsonObject report{{"pages", QJsonArray{page}},
                             {"pageCount", 1},
                             {"format", "pdf"},
                             {"bytes", pdf.size()},
                             {"findings", QJsonArray{}},
                             {"documentId", mode == "wrong-source" ? QJsonValue("wrong")
                                                                    : model["documentId"]},
                             {"revision", model["revision"]},
                             {"sha256", QString::fromLatin1(digest.toHex())}};
    frame(Frame::report, QJsonDocument(report).toJson(QJsonDocument::Compact));
    if (mode == "oversized") {
        writeBytes("P");
        writeBytes(encodeNumber(digestSize + pdfLimit + 1));
        return 0;
    }
    if (mode == "truncated")
        return 0;
    const auto payload = mode == "bad-checksum" ? QByteArray(digestSize, '0') : digest;
    frame(Frame::pdf, payload + pdf);
    if (mode == "extra")
        writeBytes("extra");
    if (mode == "nonzero")
        return 12;
    return 0;
}

int driver(const QByteArray &mode, const QString &directory) {
    qputenv("DISPLAY", ":42");
    qputenv("SKETCHYUP_PDF_TEST_SECRET", "fixture-only");
    const Fixture fixture;
    auto options = fixture.options();
    options.sheets = {fixture.first};
    QFile marker(directory + "/pdf-mode");
    require(marker.open(QIODevice::ReadOnly), "Couldn't open test driver marker");
    require(::dup2(marker.handle(), 55) == 55, "Couldn't establish test driver descriptor");
    const auto run = [&] { return renderCompactSheetPdf(fixture.doc, options); };
    if (mode == "missing" || mode == "version" || mode == "sandbox" || mode == "fonts" ||
        mode == "qt-crash" || mode == "font-crash") {
        const auto reason = mode == "missing"   ? "helper_missing"
                            : mode == "version" ? "helper_incompatible"
                            : mode == "sandbox" ? "sandbox_unavailable"
                            : (mode == "fonts" || mode == "font-crash") ? "fonts_unavailable"
                                                : "offscreen_unavailable";
        expectRefusal(run, "RENDER_UNAVAILABLE", reason);
    } else if (mode == "crash" || mode == "nonzero") {
        expectRefusal(run, "RENDER_FAILED", "helper_crash");
    } else if (mode == "pdf-limit" || mode == "oversized") {
        expectRefusal(run, "LIMIT_EXCEEDED", "pdf_bytes");
    } else if (mode == "cancel") {
        expectRefusal(
            [&] {
                renderCompactSheetPdf(fixture.doc, options,
                                      [&] { return !pidMarkers(directory).isEmpty(); });
            },
            "RENDER_CANCELED", "canceled");
        require(::kill(fixturePid(directory), 0) < 0 && errno == ESRCH, "Helper was not reaped");
    } else if (mode == "timeout") {
        QElapsedTimer timer;
        timer.start();
        expectRefusal(run, "RENDER_TIMEOUT", "deadline");
        require(timer.elapsed() >= 60'000 && timer.elapsed() < 66'000, "Wrong PDF deadline");
        require(::kill(fixturePid(directory), 0) < 0 && errno == ESRCH, "Helper was not reaped");
    } else if (mode == "parent-death") {
        run();
        throw std::runtime_error("Parent-death fixture completed");
    } else if (mode == "valid") {
        require(run().preflight.pages.size() == 1, "Valid fixture failed");
    } else {
        expectRefusal(run, "RENDER_FAILED", "invalid_helper_reply");
    }
    return 0;
}

void confirmParentDeath(QProcess &driver, const QString &directory) {
    QElapsedTimer timer;
    timer.start();
    while (pidMarkers(directory).isEmpty() && driver.state() != QProcess::NotRunning &&
           timer.elapsed() < 3000)
        QThread::msleep(10);
    const auto child = fixturePid(directory);
    driver.kill();
    require(driver.waitForFinished(3000), "Driver survived SIGKILL");

    timer.restart();
    do {
        int status = 0;
        const auto reaped = ::waitpid(child, &status, WNOHANG);
        if (reaped == child) {
            require(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
                    "Helper exit after parent death was not SIGKILL");
            return;
        }
        require(reaped == 0 || errno == EINTR, "Couldn't reap orphaned helper");
        QThread::msleep(10);
    } while (timer.elapsed() < 3000);
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    throw std::runtime_error("Helper survived parent death");
}

void runIsolated(const QByteArray &mode) {
    QTemporaryDir directory;
    require(directory.isValid(), "Couldn't create fixture directory");
    const auto source = QCoreApplication::applicationFilePath();
    const auto executable = directory.filePath("pdf_worker_tests");
    require(QFile::copy(source, executable), "Couldn't copy fixture driver");
    if (mode != "missing")
        require(QFile::copy(source, directory.filePath("sketchyup-pdf-worker")),
                "Couldn't copy fixture helper");
    QFile modeFile(directory.filePath("pdf-mode"));
    require(modeFile.open(QIODevice::WriteOnly) && modeFile.write(mode) == mode.size(),
            "Couldn't write fixture mode");
    modeFile.close();
    if (mode == "parent-death")
        require(::prctl(PR_SET_CHILD_SUBREAPER, 1UL, 0UL, 0UL, 0UL) == 0,
                "Couldn't configure fixture reaping");

    QProcess process;
    process.start(executable, {"--driver", QString::fromLatin1(mode)});
    require(process.waitForStarted(3000), "Fixture driver did not start");
    if (mode == "parent-death") {
        confirmParentDeath(process, directory.path());
        return;
    }
    const bool finished = process.waitForFinished(mode == "timeout" ? 68'000 : 5'000);
    if (!finished || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const auto stderrBytes = process.readAllStandardError();
        throw std::runtime_error("Fixture " + mode.toStdString() + " failed: " +
                                 stderrBytes.toStdString());
    }
}
#endif

int realWorker() {
    Fixture fixture;
    SheetExport result;
    try {
        result = renderCompactSheetPdf(fixture.doc, fixture.options());
    } catch (const PreviewError &error) {
        if (error.code == "RENDER_UNAVAILABLE")
            return 77;
        throw;
    }
    require(result.preflight.pages.size() == 2 && result.report["pageCount"] == 2 &&
                result.report["revision"] == QString::number(fixture.doc.revision()) &&
                result.report["bytes"].toInteger() == result.bytes.size() &&
                !result.report["fontSubstitutions"].toArray().isEmpty(),
            "PDF report differs from the source");
    require(result.bytes.contains("/EmbeddedFile"), "PDF lacks its reconciliation attachment");
    const auto view = result.report["pages"].toArray().first().toObject()["views"]
                          .toArray().first().toObject();
    require(view["scale"] == "1:50" && view["content"] == "vector",
            "PDF reconciliation did not preserve the declared scale and vector mode");
    const auto match =
        QRegularExpression(R"(/MediaBox\s*\[\s*0\s+0\s+([0-9.]+)\s+([0-9.]+)\s*\])")
            .match(QString::fromLatin1(result.bytes));
    require(match.hasMatch() && std::abs(match.captured(1).toDouble() - 420 * 72 / 25.4) < 0.51 &&
                std::abs(match.captured(2).toDouble() - 297 * 72 / 25.4) < 0.51,
            "PDF's first page media box has the wrong dimensions");
    auto selected = fixture.options();
    selected.sheets = {fixture.second};
    const auto one = renderCompactSheetPdf(fixture.doc, selected);
    require(one.preflight.pages.size() == 1 && one.preflight.pages.front().sheet == fixture.second,
            "PDF selected the wrong page");

    auto raster = *fixture.doc.drawingViews().at(fixture.view);
    raster.content = DrawingViewContent::RasterAppearance;
    updateDrawingView(fixture.doc, fixture.view, raster);
    expectBlocked(fixture, "rasterUnavailable");
    eraseScene(fixture.doc, fixture.scene);
    expectBlocked(fixture, "viewBroken");
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
        const auto directory = QCoreApplication::applicationDirPath();
        if (QFileInfo(QCoreApplication::applicationFilePath()).fileName() == "sketchyup-pdf-worker")
            return standIn(directory);
        if (argc == 3 && QByteArrayView(argv[1]) == "--driver")
            return driver(argv[2], directory);
        if (argc == 2 && QByteArrayView(argv[1]) == "--real")
            return realWorker();
        if (argc == 2 && QByteArrayView(argv[1]) == "--deadline") {
            runIsolated("timeout");
            return 0;
        }
        for (const auto mode : {"valid", "missing", "version", "sandbox", "fonts", "qt-crash",
                                "font-crash", "crash", "pdf-limit", "oversized", "truncated", "diagnostics",
                                "bad-checksum", "wrong-source", "extra", "nonzero", "cancel",
                                "parent-death"})
            runIsolated(mode);
#endif
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
