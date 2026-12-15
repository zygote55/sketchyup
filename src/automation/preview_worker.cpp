#include "automation/preview_worker.hpp"

#include "automation/inspection.hpp"
#include "preview/protocol.hpp"

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace sketchy {
namespace {

[[noreturn]] void previewFailure(const char *code, const char *message, const char *reason) {
    throw InspectionError(code, message, {{"reason", QString::fromLatin1(reason)}});
}

[[noreturn]] void unavailable(const char *reason) {
    previewFailure("RENDER_UNAVAILABLE", "Preview rendering is unavailable", reason);
}

#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
using namespace preview;

constexpr int deadlineMs = 10'000;
constexpr int cancelPollMs = 20;
constexpr int terminateGraceMs = 250;
constexpr qsizetype writeChunk = 64 * 1024;
constexpr int replyLimit =
    sizeof(handshake) - 1 + 4 * frameHeaderSize + digestSize + pngHeaderSize + pngLimit;

[[noreturn]] void invalidReply() {
    previewFailure("RENDER_FAILED", "The preview helper returned an invalid reply",
                   "invalid_helper_reply");
}

[[noreturn]] void childFailure() {
    previewFailure("RENDER_FAILED", "The preview helper exited unexpectedly", "helper_crash");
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
    case Error::invalidJob:
        invalidReply();
    case Error::dimensions:
        previewFailure("LIMIT_EXCEEDED", "Preview dimensions exceed the limit", "image_dimensions");
    case Error::imageBytes:
        previewFailure("LIMIT_EXCEEDED", "The preview PNG exceeds the byte limit", "image_bytes");
    }
    invalidReply();
}

QString previewExecutable() {
    const auto directory = QCoreApplication::applicationDirPath();
    for (const QString &root : {directory, QDir::cleanPath(directory + "/../lib/sketchyup")}) {
        const QFileInfo candidate(root + "/sketchyup-preview-worker");
        if (candidate.isFile() && candidate.isExecutable() && !candidate.isSymLink())
            return candidate.canonicalFilePath();
    }
    unavailable("helper_missing");
}

void limit(QProcess &process, int resource, rlim_t requested) noexcept {
    // If a launcher supplied a stricter limit, preserve it.
    struct rlimit limits {};
    if (::getrlimit(resource, &limits) != 0)
        process.failChildProcessModifier("preview getrlimit", errno);
    limits.rlim_cur = limits.rlim_max = std::min({requested, limits.rlim_cur, limits.rlim_max});
    if (::setrlimit(resource, &limits) != 0)
        process.failChildProcessModifier("preview setrlimit", errno);
}

int pollInterval(const std::function<bool()> &canceled, const QElapsedTimer &timer) {
    if (canceled && canceled())
        previewFailure("RENDER_CANCELED", "Preview rendering was canceled", "canceled");
    const auto remaining = deadlineMs - timer.elapsed();
    if (remaining <= 0)
        previewFailure("RENDER_TIMEOUT", "Preview rendering reached its deadline", "deadline");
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
            process.failChildProcessModifier("preview parent death signal", errno);
        if (::getppid() != parent)
            ::_exit(1);
        limit(process, RLIMIT_CORE, 0);
        limit(process, RLIMIT_CPU, 10);
        limit(process, RLIMIT_AS, 768 * 1024 * 1024);
        limit(process, RLIMIT_FSIZE, 0);
        limit(process, RLIMIT_NOFILE, 64);
    });
}

class PreviewProcess {
  public:
    PreviewProcess(const std::function<bool()> &canceled, const QElapsedTimer &timer)
        : canceled_(canceled), timer_(timer) {
        QObject::connect(&process_, &QProcess::readyReadStandardOutput, &process_,
                         [this] { receive(); });
        QObject::connect(&process_, &QProcess::readyReadStandardError, &process_,
                         [this] { receive(); });
    }

    ~PreviewProcess() {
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
            if (size != 0)
                invalidReply();
            break;
        case Frame::ready:
            if (size != digestSize)
                invalidReply();
            break;
        case Frame::error:
            if (size != 1)
                invalidReply();
            break;
        case Frame::png:
            if (size <= pngHeaderSize || size > pngHeaderSize + pngLimit)
                invalidReply();
            break;
        default:
            invalidReply();
        }
        awaitBytes(frameHeaderSize + size);
        auto payload = output_.mid(frameHeaderSize, size);
        output_.remove(0, frameHeaderSize + size);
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

    QByteArray ready() {
        expect(Frame::qtStarting);
        startupCrashReason_ = "offscreen_unavailable";
        expect(Frame::fontsStarting);
        startupCrashReason_ = "fonts_unavailable";
        auto digest = expect(Frame::ready);
        startupCrashReason_ = nullptr;
        return digest;
    }

    QByteArray expect(Frame expected) {
        auto reply = readFrame();
        if (reply.type == Frame::error) {
            requireCleanExit();
            reportRefusal(reply.payload);
        }
        if (reply.type != expected)
            invalidReply();
        return reply.payload;
    }

  private:
    int waitInterval() const { return pollInterval(canceled_, timer_); }

    void receive() {
        const auto bytes = process_.readAllStandardOutput();
        diagnosticsBytes_ += process_.readAllStandardError().size();
        if (overflow_ || diagnosticsBytes_ > diagnosticsLimit ||
            bytes.size() > replyLimit - output_.size()) {
            overflow_ = true;
            process_.kill();
            return;
        }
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
    qsizetype diagnosticsBytes_ = 0;
    const char *startupCrashReason_ = nullptr;
    bool overflow_ = false;
    QProcess process_;
};

quint32 pngCrc(QByteArrayView bytes) {
    quint32 crc = 0xffffffffU;
    for (const auto byte : bytes) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

void validatePng(QByteArrayView png, quint32 width, quint32 height) {
    // Check the PNG envelope without initializing a GUI or decoding a child-controlled raster.
    static constexpr QByteArrayView signature("\x89PNG\r\n\x1a\n", 8);
    if (!png.startsWith(signature))
        invalidReply();
    auto chunks = png.sliced(signature.size());
    bool first = true;
    bool hasData = false;
    bool endedData = false;
    bool hasColorProfile = false;
    while (chunks.size() >= 12) {
        const auto length = decodeNumber(chunks.data());
        if (length > static_cast<quint32>(chunks.size() - 12))
            invalidReply();
        const auto type = chunks.sliced(4, 4);
        const auto content = chunks.sliced(8, length);
        if (decodeNumber(chunks.data() + 8 + length) != pngCrc(chunks.sliced(4, 4 + length)))
            invalidReply();
        chunks = chunks.sliced(12 + length);
        if (first) {
            if (type != "IHDR" || length != 13 || decodeNumber(content.data()) != width ||
                decodeNumber(content.data() + 4) != height ||
                content.sliced(8) != QByteArrayView("\x08\x02\x00\x00\x00", 5))
                invalidReply();
            first = false;
        } else if (type == "IEND") {
            if (length == 0 && hasData && hasColorProfile && chunks.empty())
                return;
            invalidReply();
        } else if (type == "IDAT") {
            if (endedData)
                invalidReply();
            hasData |= length > 0;
        } else {
            if (type == "sRGB" || type == "iCCP") {
                if (hasColorProfile || hasData)
                    invalidReply();
                if (type == "sRGB" ? (length != 1 || static_cast<uchar>(content.front()) > 3)
                                   : (length == 0 || length > 4096))
                    invalidReply();
                hasColorProfile = true;
            } else if (type != "pHYs" && type != "gAMA" && type != "cHRM") {
                invalidReply();
            }
            endedData |= hasData;
        }
    }
    invalidReply();
}

QByteArray validateResult(const QByteArray &payload, QSize expectedDimensions) {
    const auto width = decodeNumber(payload.constData());
    const auto height = decodeNumber(payload.constData() + 4);
    if (!validDimensions(width, height) ||
        (expectedDimensions != QSize{} &&
         expectedDimensions != QSize(static_cast<int>(width), static_cast<int>(height))))
        invalidReply();
    auto png = payload.mid(pngHeaderSize);
    if (QCryptographicHash::hash(png, QCryptographicHash::Sha256) != payload.mid(8, digestSize))
        invalidReply();
    validatePng(png, width, height);
    return png;
}
#endif

} // namespace

QByteArray renderPreviewJob(const QByteArray &job, const std::function<bool()> &canceled,
                            QString *runtimeFingerprint, QSize expectedDimensions) {
#if defined(__linux__) && defined(__x86_64__) && !defined(__ILP32__)
    QElapsedTimer timer;
    timer.start();
    pollInterval(canceled, timer);
    if (job.isEmpty() || job.size() > preview::inputLimit)
        invalidReply();
    if (expectedDimensions != QSize{} &&
        !preview::validDimensions(expectedDimensions.width(), expectedDimensions.height()))
        previewFailure("LIMIT_EXCEEDED", "Preview dimensions exceed the limit", "image_dimensions");

    const auto executable = previewExecutable();
    QTemporaryDir scratch(QDir::tempPath() + "/sketchyup-preview-XXXXXX");
    if (!scratch.isValid() || !QDir(scratch.path()).mkdir("cache"))
        unavailable("sandbox_unavailable");

    const auto runtime = QDir(scratch.path()).canonicalPath();
    if (runtime.isEmpty())
        unavailable("sandbox_unavailable");
    PreviewProcess child(canceled, timer);
    child.start(executable, runtime);
    const auto identity = child.ready();
    // Startup has finished using the private runtime. The raster job uses pipes and memory.
    if (scratch.remove())
        scratch.setAutoRemove(false);
    child.sendJob(job);
    const auto reply = child.expect(preview::Frame::png);
    child.requireCleanExit();
    auto png = validateResult(reply, expectedDimensions);
    pollInterval(canceled, timer);
    if (runtimeFingerprint)
        *runtimeFingerprint = QString::fromLatin1(identity.toHex());
    return png;
#else
    Q_UNUSED(job);
    Q_UNUSED(canceled);
    Q_UNUSED(runtimeFingerprint);
    Q_UNUSED(expectedDimensions);
    unavailable("sandbox_unavailable");
#endif
}

} // namespace sketchy
