#include "io/preview_projection.hpp"
#include "preview/protocol.hpp"
#include "preview/sandbox_policy.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QLibrary>
#include <QLibraryInfo>
#include <QRawFont>

#include <cerrno>
#include <clocale>
#include <unistd.h>

namespace sketchy::preview {
namespace {

static_assert(inputLimit == previewMaxJobBytes);
static_assert(pngLimit == previewMaxPngBytes);
static_assert(dimensionLimit == previewMaxDimension);

bool writeAll(QByteArrayView bytes) {
    while (!bytes.empty()) {
        const auto written = ::write(STDOUT_FILENO, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
        bytes = bytes.sliced(written);
    }
    return true;
}

bool readAll(char *out, qsizetype remaining) {
    while (remaining > 0) {
        const auto received = ::read(STDIN_FILENO, out, remaining);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            return false;
        out += received;
        remaining -= received;
    }
    return true;
}

bool inputEnded() {
    char extra;
    ssize_t received;
    do {
        received = ::read(STDIN_FILENO, &extra, 1);
    } while (received < 0 && errno == EINTR);
    return received == 0;
}

bool writeFrame(Frame frame, QByteArrayView payload = {}) {
    const char type = static_cast<char>(frame);
    return writeAll(QByteArrayView(&type, 1)) && writeAll(encodeNumber(payload.size())) &&
           writeAll(payload);
}

int refuse(Error error) {
    const char value = static_cast<char>(error);
    return writeFrame(Frame::error, QByteArrayView(&value, 1)) ? 0 : 1;
}

QByteArray fileBytes(const QString &path, qint64 cap) {
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(cap + 1);
    return bytes.size() <= cap ? bytes : QByteArray{};
}

QByteArray sha256(QByteArrayView bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

QByteArray installedBinaryDigest(const QString &path) {
    QFile binary(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!QFileInfo(binary).isFile() || !binary.open(QIODevice::ReadOnly) || !hash.addData(&binary))
        return {};
    return hash.result();
}

bool expectedFont(const QByteArray &fontBytes) {
    // The runtime Qt font database must resolve the approved face from this configuration.
    const QRawFont fromFile(fontBytes, 12, QFont::PreferNoHinting);
    QFont font("DejaVu Sans");
    font.setPixelSize(12);
    const auto fromDatabase = QRawFont::fromFont(font);
    return fromFile.isValid() && fromDatabase.isValid() && fromFile.familyName() == "DejaVu Sans" &&
           fromDatabase.familyName() == fromFile.familyName() &&
           fromDatabase.fontTable("head") == fromFile.fontTable("head") &&
           fromDatabase.fontTable("name") == fromFile.fontTable("name") &&
           fromDatabase.supportsCharacter(U'A');
}

int renderOne(const QByteArray &job) {
    try {
        const auto result = rasterPreview(job);
        if (!validDimensions(result.width, result.height))
            return refuse(Error::dimensions);
        if (result.png.size() > pngLimit)
            return refuse(Error::imageBytes);
        const auto digest = QByteArray::fromHex(result.sha256.toLatin1());
        if (digest.size() != digestSize || result.png.isEmpty())
            return refuse(Error::invalidJob);
        const auto payload =
            encodeNumber(result.width) + encodeNumber(result.height) + digest + result.png;
        return writeFrame(Frame::png, payload) ? 0 : 1;
    } catch (const PreviewError &error) {
        if (error.code == "LIMIT_EXCEEDED" && error.reason == "image_bytes")
            return refuse(Error::imageBytes);
        if (error.code == "LIMIT_EXCEEDED" && error.reason == "image_dimensions")
            return refuse(Error::dimensions);
        return refuse(Error::invalidJob);
    }
}

int run(int argc, char **argv) {
    if (argc != 1 || !writeAll(handshake))
        return 1;

    const QFileInfo executable(QString::fromLocal8Bit(argv[0]));
    const auto executableDir = executable.canonicalPath();
    const auto fontDirectory = executableDir + "/preview-fonts-v1";
    const auto fontPath = fontDirectory + "/DejaVuSans.ttf";
    const auto fontConfig = fontDirectory + "/fonts.conf";
    const auto runtime = QDir::currentPath();
    const auto platforms = QLibraryInfo::path(QLibraryInfo::PluginsPath) + "/platforms";
    const auto offscreen = platforms + "/libqoffscreen.so";

    if (executableDir.isEmpty() || runtime != qEnvironmentVariable("XDG_RUNTIME_DIR"))
        return refuse(Error::sandbox);
    // Load the fixed locale before Landlock removes access to system locale files.
    if (!std::setlocale(LC_ALL, "C.UTF-8"))
        return refuse(Error::offscreen);

    const auto executableDigest = installedBinaryDigest(executable.absoluteFilePath());
    if (executableDigest.isEmpty())
        return 1;
    const auto pluginDigest = installedBinaryDigest(offscreen);
    if (pluginDigest.isEmpty())
        return refuse(Error::offscreen);

    // Load the installed plugin and its dynamic linker dependencies before restricting filesystem
    // access. No job descriptor has been read. Qt is initialized under the sandbox.
    QLibrary plugin(offscreen);
    plugin.setLoadHints(QLibrary::ResolveAllSymbolsHint);
    if (!plugin.load())
        return refuse(Error::offscreen);
    if (!sandboxPreview(platforms, fontDirectory, runtime))
        return refuse(Error::sandbox);

    const auto configBytes = fileBytes(fontConfig, 16 * 1024);
    const auto fontBytes = fileBytes(fontPath, 2 * 1024 * 1024);
    const auto fontDigest = sha256(fontBytes);
    const auto configDigest = sha256(configBytes);
#ifdef SKETCHYUP_PREVIEW_FONT_SHA256
    const QByteArray expectedDigest = SKETCHYUP_PREVIEW_FONT_SHA256;
#else
    const QByteArray expectedDigest;
#endif
    // Keep the versioned configuration closed to additional font paths and includes.
    if (fontBytes.isEmpty() || fontDigest.toHex() != expectedDigest ||
        configDigest.toHex() != "1a0ea598248481e9d27f54bc8b0e80ecf915b8377673a93e0e5ad150aeba291b")
        return refuse(Error::fonts);

    qputenv("QT_QPA_PLATFORM_PLUGIN_PATH", QFile::encodeName(platforms));
    qputenv("FONTCONFIG_PATH", QFile::encodeName(fontDirectory));
    qputenv("FONTCONFIG_FILE", QFile::encodeName(fontConfig));
    QCoreApplication::setLibraryPaths({});
    if (!writeFrame(Frame::qtStarting))
        return 1;
    QGuiApplication app(argc, argv);
    if (app.platformName() != "offscreen")
        return refuse(Error::offscreen);
    if (!writeFrame(Frame::fontsStarting))
        return 1;
    if (!expectedFont(fontBytes))
        return refuse(Error::fonts);

    QCryptographicHash identity(QCryptographicHash::Sha256);
    identity.addData(handshake);
    identity.addData(QByteArrayView(qVersion()));
    identity.addData(executableDigest);
    identity.addData(pluginDigest);
    identity.addData(fontDigest);
    identity.addData(configDigest);
    if (!writeFrame(Frame::ready, identity.result()))
        return 1;

    char lengthBytes[4];
    if (!readAll(lengthBytes, sizeof lengthBytes))
        return refuse(Error::invalidJob);
    const auto length = decodeNumber(lengthBytes);
    if (length == 0 || length > inputLimit)
        return refuse(Error::invalidJob);
    QByteArray job(length, Qt::Uninitialized);
    if (!readAll(job.data(), job.size()) || !inputEnded())
        return refuse(Error::invalidJob);
    return renderOne(job);
}

} // namespace
} // namespace sketchy::preview

int main(int argc, char **argv) { return sketchy::preview::run(argc, argv); }
