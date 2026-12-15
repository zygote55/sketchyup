#include "automation/pdf_worker.hpp"

#include "core/drawing_sheets.hpp"
#include "io/document_io.hpp"
#include "io/drawing_items_io.hpp"
#include "io/drawing_sheets_io.hpp"
#include "io/presentation_io.hpp"
#include "io/terrain_io.hpp"
#include "preview/pdf_protocol.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>

#include <algorithm>
#include <set>
#include <utility>
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace sketchy {
namespace {

[[noreturn]] void pdfFailure(const char *code, const char *message, const char *reason) {
    throw PreviewError(QString::fromLatin1(code), QString::fromLatin1(reason), message);
}

[[noreturn]] void unavailable(const char *reason) {
    pdfFailure("RENDER_UNAVAILABLE", "PDF rendering is unavailable", reason);
}

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
using namespace pdf_worker;

constexpr int deadlineMs = 60'000;
constexpr int cancelPollMs = 20;
constexpr int terminateGraceMs = 250;
constexpr qsizetype writeChunk = 64 * 1024;
constexpr qsizetype replyLimit =
    sizeof(handshake) - 1 + 5 * frameHeaderSize + reportLimit + digestSize + pdfLimit;

[[noreturn]] void invalidReply() {
    pdfFailure("RENDER_FAILED", "The PDF helper returned an invalid reply", "invalid_helper_reply");
}

[[noreturn]] void childFailure() {
    pdfFailure("RENDER_FAILED", "The PDF helper exited unexpectedly", "helper_crash");
}

[[noreturn]] void pdfBytesExceeded() {
    pdfFailure("LIMIT_EXCEEDED", "The sheet PDF exceeds the byte limit", "pdf_bytes");
}

[[noreturn]] void reportRefusal(QByteArrayView payload) {
    if (payload.size() != 1)
        invalidReply();
    switch (static_cast<Error>(payload.front())) {
    case Error::sandbox:
        unavailable("sandbox_unavailable");
    case Error::offscreen:
        unavailable("offscreen_unavailable");
    case Error::fonts:
        unavailable("fonts_unavailable");
    case Error::pdfBytes:
        pdfBytesExceeded();
    case Error::reportBytes:
        pdfFailure("LIMIT_EXCEEDED", "The sheet export report exceeds the byte limit", "response_bytes");
    case Error::rendering:
        pdfFailure("RENDER_FAILED", "The PDF helper could not render the job", "helper_crash");
    case Error::invalidJob:
        invalidReply();
    }
    invalidReply();
}

QString pdfExecutable() {
    const auto directory = QCoreApplication::applicationDirPath();
    for (const QString &root : {directory, QDir::cleanPath(directory + "/../lib/sketchyup")}) {
        const QFileInfo candidate(root + "/sketchyup-pdf-worker");
        if (candidate.isFile() && candidate.isExecutable() && !candidate.isSymLink())
            return candidate.canonicalFilePath();
    }
    unavailable("helper_missing");
}

void limit(QProcess &process, int resource, rlim_t requested) noexcept {
    // If a launcher supplied a stricter limit, preserve it.
    struct rlimit limits {};
    if (::getrlimit(resource, &limits) != 0)
        process.failChildProcessModifier("PDF getrlimit", errno);
    limits.rlim_cur = limits.rlim_max = std::min({requested, limits.rlim_cur, limits.rlim_max});
    if (::setrlimit(resource, &limits) != 0)
        process.failChildProcessModifier("PDF setrlimit", errno);
}

int pollInterval(const std::function<bool()> &canceled, const QElapsedTimer &timer) {
    if (canceled && canceled())
        pdfFailure("RENDER_CANCELED", "PDF rendering was canceled", "canceled");
    const auto remaining = deadlineMs - timer.elapsed();
    if (remaining <= 0)
        pdfFailure("RENDER_TIMEOUT", "PDF rendering reached its deadline", "deadline");
    return std::min<qint64>(cancelPollMs, remaining);
}

void configureProcess(QProcess &process, const QString &scratch) {
    QProcessEnvironment env;
    env.insert("HOME", scratch);
    env.insert("XDG_RUNTIME_DIR", scratch);
    env.insert("XDG_CACHE_HOME", scratch + "/cache");
    env.insert("XDG_CONFIG_HOME", scratch);
    env.insert("XDG_DATA_HOME", scratch);
    env.insert("TMPDIR", scratch);
    env.insert("LANG", "C.UTF-8");
    env.insert("LC_ALL", "C.UTF-8");
    env.insert("TZ", "UTC");
    env.insert("QT_QPA_PLATFORM", "offscreen");
    env.insert("QT_QPA_PLATFORMTHEME", "generic");
    env.insert("QT_IM_MODULE", "compose");
    env.insert("QT_QPA_OFFSCREEN_NO_GLX", "1");
    env.insert("QT_SCALE_FACTOR", "1");
    env.insert("QT_ENABLE_HIGHDPI_SCALING", "0");
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(scratch);

    using Flags = QProcess::UnixProcessFlag;
    QProcess::UnixProcessParameters params;
    params.flags = Flags::CloseFileDescriptors | Flags::CreateNewSession | Flags::ResetSignalHandlers;
    params.lowestFileDescriptorToClose = STDERR_FILENO + 1;
    process.setUnixProcessParameters(params);
    process.setChildProcessModifier([&process, parent = ::getpid()] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL, 0UL, 0UL, 0UL) != 0)
            process.failChildProcessModifier("PDF parent death signal", errno);
        if (::getppid() != parent)
            ::_exit(1);
        limit(process, RLIMIT_CORE, 0);
        limit(process, RLIMIT_CPU, 60);
        limit(process, RLIMIT_AS, 768 * 1024 * 1024);
        limit(process, RLIMIT_FSIZE, 0);
        limit(process, RLIMIT_NOFILE, 64);
    });
}

class PdfProcess {
  public:
    PdfProcess(const std::function<bool()> &canceled, const QElapsedTimer &timer)
        : canceled_(canceled), timer_(timer) {
        QObject::connect(&process_, &QProcess::readyReadStandardOutput, &process_,
                         [this] { receive(); });
        QObject::connect(&process_, &QProcess::readyReadStandardError, &process_,
                         [this] { receive(); });
    }

    ~PdfProcess() {
        if (process_.state() == QProcess::NotRunning)
            return;
        process_.terminate();
        process_.waitForFinished(terminateGraceMs);
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            process_.waitForFinished(-1);
        }
    }

    void start(const QString &executable, const QString &scratch) {
        configureProcess(process_, scratch);
        process_.start(executable, {});
        while (!process_.waitForStarted(waitInterval())) {
            if (process_.state() == QProcess::NotRunning)
                unavailable("helper_incompatible");
        }

        awaitBytes(sizeof(handshake) - 1, true);
        if (!output_.startsWith(handshake))
            unavailable("helper_incompatible");
        output_.remove(0, sizeof(handshake) - 1);
    }

    void sendJob(const QByteArray &job) {
        if (process_.write(encodeNumber(job.size())) != 4)
            childFailure();
        for (qsizetype offset = 0; offset < job.size();) {
            const auto count = std::min(writeChunk, job.size() - offset);
            if (process_.write(job.constData() + offset, count) != count)
                childFailure();
            offset += count;
            while (process_.bytesToWrite() != 0) {
                const auto interval = waitInterval();
                const bool written = process_.waitForBytesWritten(interval);
                collectOutput();
                if (!written && (process_.state() == QProcess::NotRunning ||
                                 process_.error() == QProcess::WriteError))
                    childFailure();
            }
        }
        process_.closeWriteChannel();
    }

    struct Reply {
        Frame type;
        QByteArray payload;
    };

    Reply readFrame() {
        awaitBytes(frameHeaderSize);
        const auto type = static_cast<Frame>(output_.front());
        const auto size = decodeNumber(output_.constData() + 1);
        switch (type) {
        case Frame::qtStarting:
        case Frame::fontsStarting:
        case Frame::ready:
            if (size != 0)
                invalidReply();
            break;
        case Frame::error:
            if (size != 1)
                invalidReply();
            break;
        case Frame::blocked:
        case Frame::report:
            if (size == 0 || size > reportLimit)
                invalidReply();
            break;
        case Frame::pdf:
            if (size > digestSize + pdfLimit)
                pdfBytesExceeded();
            if (size <= digestSize)
                invalidReply();
            break;
        default:
            invalidReply();
        }
        awaitBytes(frameHeaderSize + size);
        output_.remove(0, frameHeaderSize);
        if (output_.size() == size)
            return {type, std::exchange(output_, {})};
        auto payload = output_.first(size);
        output_.remove(0, size);
        return {type, std::move(payload)};
    }

    void requireCleanExit() {
        while (process_.state() != QProcess::NotRunning) {
            process_.waitForFinished(waitInterval());
            collectOutput();
        }
        waitInterval();
        collectOutput();
        if (process_.exitStatus() != QProcess::NormalExit || process_.exitCode() != 0)
            exited();
        if (!output_.isEmpty())
            invalidReply();
    }

    void ready() {
        expect(Frame::qtStarting);
        startupCrashReason_ = "offscreen_unavailable";
        expect(Frame::fontsStarting);
        startupCrashReason_ = "fonts_unavailable";
        expect(Frame::ready);
        if (!output_.isEmpty())
            invalidReply();
        startupCrashReason_ = nullptr;
    }

    QByteArray expect(Frame expected) {
        auto reply = nextReply();
        if (reply.type != expected)
            invalidReply();
        return reply.payload;
    }

    Reply nextReply() {
        auto reply = readFrame();
        if (reply.type == Frame::error) {
            requireCleanExit();
            reportRefusal(reply.payload);
        }
        return reply;
    }

  private:
    int waitInterval() const { return pollInterval(canceled_, timer_); }

    void receive() {
        const auto bytes = process_.readAllStandardOutput();
        diagnosticsBytes_ += process_.readAllStandardError().size();
        if (overflow_ || diagnosticsBytes_ > diagnosticsLimit ||
            bytes.size() > replyLimit - receivedBytes_) {
            overflow_ = true;
            process_.kill();
            return;
        }
        receivedBytes_ += bytes.size();
        output_.append(bytes);
    }

    void collectOutput() {
        receive();
        if (overflow_)
            invalidReply();
    }

    [[noreturn]] void exited() const {
        if (startupCrashReason_ && process_.exitStatus() == QProcess::CrashExit)
            unavailable(startupCrashReason_);
        childFailure();
    }

    void awaitBytes(qsizetype size, bool startup = false) {
        for (;;) {
            const int interval = waitInterval();
            collectOutput();
            if (output_.size() >= size)
                return;
            if (process_.state() == QProcess::NotRunning) {
                if (startup)
                    unavailable("helper_incompatible");
                if (process_.exitStatus() == QProcess::NormalExit && process_.exitCode() == 0)
                    invalidReply();
                exited();
            }
            process_.waitForReadyRead(interval);
        }
    }

    const std::function<bool()> &canceled_;
    const QElapsedTimer &timer_;
    QByteArray output_;
    qsizetype receivedBytes_ = 0;
    qsizetype diagnosticsBytes_ = 0;
    const char *startupCrashReason_ = nullptr;
    bool overflow_ = false;
    QProcess process_;
};


[[noreturn]] void inputLimitExceeded() {
    pdfFailure("LIMIT_EXCEEDED", "The sheet export snapshot exceeds the byte limit", "input_bytes");
}

std::vector<Id> selectedSheets(const Document &snapshot, const SheetExportOptions &options) {
    if (options.allowBroken || options.rasterRenderer)
        throw SheetExportError("INVALID_REQUEST", "Headless sheet export requires complete vector views");
    if (options.rasterDpi < 72 || options.rasterDpi > 1200)
        throw SheetExportError("INVALID_REQUEST", "Raster DPI must be 72–1200");
    const auto ordered = orderedDrawingSheets(snapshot);
    if (ordered.empty())
        throw SheetExportError("INVALID_REQUEST", "The document has no drawing sheets to export");
    if (options.sheets.empty())
        return ordered;

    const std::set<Id> requested(options.sheets.begin(), options.sheets.end());
    std::vector<Id> selected;
    for (const auto id : ordered)
        if (requested.contains(id))
            selected.push_back(id);
    if (selected.size() != requested.size())
        throw SheetExportError("INVALID_REQUEST", "The sheet selection contains an unknown page");
    return selected;
}

QByteArray encodeJob(const Document &doc, const SheetExportOptions &options,
                     const std::vector<Id> &selected) {
    const std::set<Id> keep(selected.begin(), selected.end());
    QJsonArray ids;
    for (const auto id : selected)
        ids.append(QString::number(id));

    // Reuse validated model records for scene evaluation and associative anchors. Keep
    // sheet headers for original page placement. Vector export never loads asset bytes.
    const auto encoded = encodeDocument(doc, AssetStorage::External);
    auto model = QJsonDocument::fromJson(encoded).object();
    DrawingViewRecords views;
    for (const auto &[id, view] : doc.drawingViews())
        if (keep.contains(view->sheet))
            views.emplace(id, view);
    DrawingItemRecords items;
    for (const auto &[id, item] : doc.drawingItems())
        if (keep.contains(item->sheet))
            items.emplace(id, item);
    model["drawingViews"] = encodeDrawingViews(views);
    model["drawingItems"] = encodeDrawingItems(items);
    if (model.contains("presentation"))
        model["presentation"] = encodePresentation({});

    QJsonArray assets;
    for (const auto asset : model["assets"].toArray()) {
        auto placeholder = asset.toObject();
        placeholder["missing"] = true;
        placeholder["bytes"] = "0";
        assets.append(placeholder);
    }
    model["assets"] = assets;

    const auto json = QJsonDocument(QJsonObject{{"model", model},
                                               {"sheets", ids},
                                               {"allowChanged", options.allowChanged},
                                               {"rasterDpi", options.rasterDpi}})
                          .toJson(QJsonDocument::Compact);
    if (json.size() > inputLimit - 4)
        inputLimitExceeded();
    QByteArray terrain;
    if (model.contains("terrainMesh"))
        terrain = encodeTerrainMesh(doc.bodies());
    if (terrain.size() > inputLimit - 4 - json.size())
        inputLimitExceeded();
    auto job = encodeNumber(json.size());
    job.reserve(4 + json.size() + terrain.size());
    job.append(json);
    job.append(terrain);
    return job;
}

Id validatedId(const QJsonValue &value) {
    const auto text = value.toString();
    const auto id = text.toULongLong();
    if (!id || text != QString::number(id))
        invalidReply();
    return id;
}

std::vector<Id> validatedIds(const QJsonValue &value) {
    if (!value.isArray())
        invalidReply();
    std::vector<Id> ids;
    for (const auto item : value.toArray())
        ids.push_back(validatedId(item));
    return ids;
}

SheetExportFinding validateFinding(const QJsonValue &value) {
    const auto finding = value.toObject();
    const auto severity = finding["severity"].toString();
    const auto code = finding["code"].toString();
    if (finding.size() != 8 || code.isEmpty() || code.size() > 64 ||
        !finding["message"].isString() || !finding["detail"].isObject() ||
        !finding["optedIn"].isBool())
        invalidReply();
    SheetExportFinding result;
    if (severity == "blocking")
        result.severity = SheetExportSeverity::Blocking;
    else if (severity == "warning")
        result.severity = SheetExportSeverity::Warning;
    else if (severity == "info")
        result.severity = SheetExportSeverity::Info;
    else
        invalidReply();
    result.code = code.toStdString();
    result.sheets = validatedIds(finding["sheets"]);
    result.views = validatedIds(finding["views"]);
    result.items = validatedIds(finding["items"]);
    result.message = finding["message"].toString().toStdString();
    result.detail = finding["detail"].toObject();
    result.optedIn = finding["optedIn"].toBool();
    return result;
}

SheetExportPreflight validateReport(const QJsonObject &report, const Document &snapshot,
                                    const std::vector<Id> &selected, bool blocked) {
    const auto pages = report["pages"].toArray();
    if (report["documentId"] != QString::fromStdString(snapshot.identity()) ||
        report["revision"] != QString::number(snapshot.revision()) ||
        pages.size() != qsizetype(selected.size()) || report["pageCount"].toInt() != pages.size() ||
        !report["findings"].isArray())
        invalidReply();

    SheetExportPreflight preflight;
    preflight.documentId = snapshot.identity();
    preflight.revision = snapshot.revision();
    for (qsizetype index = 0; index < pages.size(); ++index) {
        const auto page = pages[index].toObject();
        const auto id = selected[index];
        const auto &expected = *snapshot.drawingSheets().at(id);
        const auto paper = page["paperMm"].toObject();
        if (page["page"].toInt() != index + 1 || validatedId(page["sheet"]) != id ||
            page["number"] != QString::fromStdString(expected.number) ||
            page["name"] != QString::fromStdString(expected.name) ||
            paper["width"].toDouble() != expected.paper.widthMm ||
            paper["height"].toDouble() != expected.paper.heightMm)
            invalidReply();
        preflight.pages.push_back({id, expected.number, expected.name,
                                   expected.paper.widthMm, expected.paper.heightMm});
    }
    for (const auto value : report["findings"].toArray())
        preflight.findings.push_back(validateFinding(value));
    if (preflight.blocked() != blocked || (blocked && report["blocked"] != true))
        invalidReply();
    return preflight;
}

void validatePdf(QByteArrayView bytes) {
    // The writer produces a PDF 1.x with a classic xref table. Validate the envelope
    // without loading child-controlled bytes into a PDF parser in the supervisor.
    if (bytes.size() < 16 || !bytes.startsWith("%PDF-1.") ||
        bytes[7] < '0' || bytes[7] > '9' || bytes[8] != '\n')
        invalidReply();
    auto tail = bytes.last(std::min<qsizetype>(bytes.size(), 128)).trimmed();
    const auto marker = tail.lastIndexOf("startxref");
    if (marker < 0 || !tail.endsWith("%%EOF"))
        invalidReply();
    tail = tail.sliced(marker + 9, tail.size() - marker - 9 - 5).trimmed();
    bool ok = false;
    const auto offset = tail.toByteArray().toULongLong(&ok);
    if (!ok || tail != QByteArray::number(offset) || offset >= quint64(bytes.size()) ||
        !bytes.sliced(offset).startsWith("xref\n"))
        invalidReply();
}
#endif

} // namespace

SheetExport renderCompactSheetPdf(const Document &snapshot, const SheetExportOptions &options,
                                  const std::function<bool()> &canceled) {
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
    QElapsedTimer timer;
    timer.start();
    pollInterval(canceled, timer);
    const auto selected = selectedSheets(snapshot, options);
    const auto executable = pdfExecutable();
    const auto job = encodeJob(snapshot, options, selected);
    pollInterval(canceled, timer);

    QTemporaryDir scratch("/tmp/sketchyup-pdf-XXXXXX");
    if (!scratch.isValid() || !QDir(scratch.path()).mkdir("cache"))
        unavailable("sandbox_unavailable");
    PdfProcess child(canceled, timer);
    child.start(executable, scratch.path());
    child.ready();
    // Qt and font initialization no longer need the directory after the ready frame.
    if (scratch.remove())
        scratch.setAutoRemove(false);
    child.sendJob(job);

    const auto response = child.nextReply();
    if (response.type != Frame::report && response.type != Frame::blocked)
        invalidReply();
    const auto report = QJsonDocument::fromJson(response.payload).object();
    const bool blocked = response.type == Frame::blocked;
    auto preflight = validateReport(report, snapshot, selected, blocked);
    if (blocked) {
        child.requireCleanExit();
        throw SheetExportError("EXPORT_BLOCKED", "Sheet export preflight blocked the job",
                               std::move(preflight));
    }

    auto content = child.readFrame();
    if (content.type != Frame::pdf)
        invalidReply();
    auto bytes = std::move(content.payload);
    child.requireCleanExit();
    const auto digest = bytes.first(digestSize);
    bytes.remove(0, digestSize);
    if (report["format"] != "pdf" || report["bytes"].toInteger(-1) != bytes.size() ||
        report["sha256"] != QString::fromLatin1(digest.toHex()) ||
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != digest)
        invalidReply();
    validatePdf(bytes);
    pollInterval(canceled, timer);
    return {std::move(bytes), report, std::move(preflight)};
#else
    Q_UNUSED(snapshot);
    Q_UNUSED(options);
    Q_UNUSED(canceled);
    unavailable("sandbox_unavailable");
#endif
}

} // namespace sketchy
