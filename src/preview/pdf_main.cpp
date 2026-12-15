#include "io/document_decode_p.hpp"
#include "io/sheet_export.hpp"
#include "preview/pdf_protocol.hpp"
#include "preview/sandbox_policy.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibrary>
#include <QLibraryInfo>
#include <QRawFont>

#include <cerrno>
#include <clocale>
#include <set>
#include <unistd.h>

namespace sketchy::pdf_worker {
namespace {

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

struct Job {
    Document snapshot;
    SheetExportOptions options;
};

Job decodeJob(const QByteArray &bytes) {
    if (bytes.size() <= 4)
        throw std::runtime_error("Missing PDF job");
    const auto jsonSize = decodeNumber(bytes.constData());
    if (jsonSize == 0 || jsonSize > bytes.size() - 4)
        throw std::runtime_error("Invalid PDF job length");
    const auto json = QJsonDocument::fromJson(bytes.mid(4, jsonSize));
    const auto job = json.object();
    const auto model = job["model"].toObject();
    const auto sheets = job["sheets"].toArray();
    const int dpi = job["rasterDpi"].toInt();
    if (!json.isObject() || job.size() != 4 || model.isEmpty() ||
        model["assetStorage"] != "external" || !job["sheets"].isArray() || sheets.isEmpty() ||
        sheets.size() > qsizetype(drawingSheetCountLimit) || !job["allowChanged"].isBool() ||
        dpi < 72 || dpi > 1200)
        throw std::runtime_error("Invalid PDF job");

    const auto terrain = bytes.mid(4 + jsonSize);
    auto doc = document_io_detail::decodeParsedDocument(model, jsonSize, {},
                                                        terrain.isEmpty() ? nullptr : &terrain);
    SheetExportOptions options;
    options.allowChanged = job["allowChanged"].toBool();
    options.rasterDpi = dpi;
    std::set<Id> seen;
    for (const auto value : sheets) {
        const auto text = value.toString();
        const auto id = text.toULongLong();
        if (!id || text != QString::number(id) || !doc.drawingSheets().contains(id) ||
            !seen.insert(id).second)
            throw std::runtime_error("Invalid PDF page selection");
        options.sheets.push_back(id);
    }
    return {std::move(doc), std::move(options)};
}

int writeReport(Frame type, const QJsonObject &report) {
    const auto bytes = QJsonDocument(report).toJson(QJsonDocument::Compact);
    if (bytes.size() > reportLimit)
        return refuse(Error::reportBytes);
    return writeFrame(type, bytes) ? 0 : 1;
}

int renderOne(const Job &job) {
    try {
        const auto result = renderSheetsPdf(job.snapshot, job.options, pdfLimit);
        const auto report = QJsonDocument(result.report).toJson(QJsonDocument::Compact);
        if (report.size() > reportLimit)
            return refuse(Error::reportBytes);
        if (result.bytes.size() > pdfLimit)
            return refuse(Error::pdfBytes);
        const auto digest = QByteArray::fromHex(result.report["sha256"].toString().toLatin1());
        if (digest.size() != digestSize || result.bytes.isEmpty())
            return refuse(Error::rendering);

        const char type = static_cast<char>(Frame::pdf);
        return writeFrame(Frame::report, report) && writeAll(QByteArrayView(&type, 1)) &&
                       writeAll(encodeNumber(digest.size() + result.bytes.size())) &&
                       writeAll(digest) && writeAll(result.bytes)
                   ? 0
                   : 1;
    } catch (const SheetExportError &error) {
        if (error.code() == "PDF_BYTES_EXCEEDED")
            return refuse(Error::pdfBytes);
        if (error.code() == "EXPORT_BLOCKED" && error.preflight())
            return writeReport(Frame::blocked, sheetExportPreflightJson(*error.preflight()));
        return refuse(Error::rendering);
    } catch (const std::exception &) {
        return refuse(Error::rendering);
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

    // Load the installed plugin and its dynamic linker dependencies before restricting filesystem
    // access. No job descriptor has been read. Qt is initialized under the sandbox.
    QLibrary plugin(offscreen);
    plugin.setLoadHints(QLibrary::ResolveAllSymbolsHint);
    if (!plugin.load())
        return refuse(Error::offscreen);
    if (!preview::sandboxPreview(platforms, fontDirectory, runtime))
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

    if (!writeFrame(Frame::ready))
        return 1;

    char lengthBytes[4];
    if (!readAll(lengthBytes, sizeof lengthBytes))
        return refuse(Error::invalidJob);
    const auto length = decodeNumber(lengthBytes);
    if (length == 0 || length > inputLimit)
        return refuse(Error::invalidJob);
    QByteArray bytes(length, Qt::Uninitialized);
    if (!readAll(bytes.data(), bytes.size()) || !inputEnded())
        return refuse(Error::invalidJob);
    try {
        return renderOne(decodeJob(bytes));
    } catch (const std::exception &) {
        return refuse(Error::invalidJob);
    }
}

} // namespace
} // namespace sketchy::pdf_worker

int main(int argc, char **argv) { return sketchy::pdf_worker::run(argc, argv); }
