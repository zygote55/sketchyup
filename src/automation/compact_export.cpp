#include "automation/compact_export.hpp"

#include "automation/pdf_worker.hpp"
#include "automation/session.hpp"
#include "core/model.hpp"
#include "integrations/glb_export.hpp"
#include "io/preview_projection.hpp"
#include "io/sheet_export.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace sketchy {
namespace {

constexpr int pageRangeChars = 256;

[[noreturn]] void fail(const char *code, const char *message, const char *reason, QString path = {},
                       QJsonObject details = {}) {
    details["reason"] = reason;
    throw CompactExportError(code, message, std::move(path), std::move(details));
}

class Descriptor {
  public:
    explicit Descriptor(int fd = -1) : fd_(fd) {}
    ~Descriptor() { reset(-1); }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    Descriptor(Descriptor &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    int get() const { return fd_; }
    void reset(int fd) {
        if (fd_ >= 0)
            ::close(fd_);
        fd_ = fd;
    }

  private:
    int fd_;
};

// Walk the unnormalized path from the root and refuse symbolic links in every
// component. In particular, a symlink followed by ".." cannot redirect the grant.
Descriptor openDirectory(const QString &path) {
    constexpr int flags = O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    Descriptor dir(::open("/", flags));
    for (const auto &part : path.split('/', Qt::SkipEmptyParts)) {
        if (dir.get() < 0)
            return dir;
        dir.reset(::openat(dir.get(), QFile::encodeName(part).constData(), flags));
    }
    return dir;
}

void requireAbsent(int dir, const QByteArray &name) {
    struct stat entry {};
    if (::fstatat(dir, name.constData(), &entry, AT_SYMLINK_NOFOLLOW) == 0)
        fail("FILE_EXISTS", "Export requires a new destination.", "destination_exists");
    if (errno != ENOENT)
        fail("INVALID_PATH", "Could not verify the export destination.", "destination_invalid");
}

void requireSameDirectory(int bound, const QString &parent) {
    const auto current = openDirectory(parent);
    struct stat original {}, reopened {};
    if (current.get() < 0 || ::fstat(bound, &original) != 0 ||
        ::fstat(current.get(), &reopened) != 0 || original.st_dev != reopened.st_dev ||
        original.st_ino != reopened.st_ino)
        fail("FILE_CHANGED", "The export destination directory changed.", "destination_changed");
}

int syncDescriptor(int fd) {
    int result;
    do {
        result = ::fsync(fd);
    } while (result < 0 && errno == EINTR);
    return result;
}

void checkCanceled(const std::function<bool()> &canceled) {
    if (canceled && canceled())
        fail("RENDER_CANCELED", "Export was canceled.", "canceled");
}

void stageArtifact(int fd, const QByteArray &bytes, const std::function<bool()> &canceled) {
    for (qsizetype offset = 0; offset < bytes.size();) {
        checkCanceled(canceled);
        const auto count = std::min<qsizetype>(bytes.size() - offset, 1024 * 1024);
        const auto written = ::write(fd, bytes.constData() + offset, size_t(count));
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            fail("EXPORT_FAILED", "Could not stage the export artifact.", "destination_write");
        offset += written;
    }
    if (syncDescriptor(fd) != 0)
        fail("EXPORT_FAILED", "Could not stage the export artifact.", "destination_write");
}

void linkArtifact(int fd, int dir, const QByteArray &name) {
    // Unprivileged callers may need the procfs spelling for the same open inode.
    // Both forms link without replacement and address the bound directory by fd.
    int result = ::linkat(fd, "", dir, name.constData(), AT_EMPTY_PATH);
    if (result != 0 && (errno == ENOENT || errno == EPERM || errno == EACCES)) {
        const auto source = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
        result = ::linkat(AT_FDCWD, source.constData(), dir, name.constData(), AT_SYMLINK_FOLLOW);
    }
    if (result == 0)
        return;
    if (errno == EEXIST)
        fail("FILE_EXISTS", "Export requires a new destination.", "destination_exists");
    fail("EXPORT_FAILED", "Could not publish the export artifact.", "destination_write");
}

QJsonObject closedSchema(QJsonObject properties, QJsonArray required) {
    return {{"type", "object"}, {"properties", std::move(properties)},
            {"required", std::move(required)}, {"additionalProperties", false}};
}

QJsonObject stringPattern(const char *pattern, int maxLength) {
    return {{"type", "string"}, {"pattern", pattern}, {"maxLength", maxLength}};
}

constexpr auto documentPattern = "^[0-9a-f]{32}$";

QJsonObject compactFindings(const SheetExportPreflight &preflight, SheetExportSeverity severity) {
    // The PDF includes the full reconciliation report. The receipt gives counts
    // of the shared preflight codes without names or unbounded text.
    static constexpr const char *codes[] = {
        "viewBroken", "viewChanged", "rasterUnavailable", "fontSubstituted", "fontOutlined",
        "missingGlyphs", "itemBroken", "annotationBroken", "sceneReferencesMissing",
        "sourcesOverlap", "sourcesNoRoom"};
    QJsonObject counts;
    for (const auto &finding : preflight.findings) {
        if (finding.severity != severity)
            continue;
        const auto key = QString::fromStdString(finding.code);
        const auto known = std::ranges::any_of(codes, [&](const char *code) { return key == code; });
        const auto name = known ? key : QString("other");
        counts[name] = counts[name].toInt() + 1;
    }
    return counts;
}

struct Artifact {
    QByteArray bytes;
    QString checksum;
    QJsonObject losses;
    int pages{};
};

Artifact exportArtifact(const Document &document, const QString &format, const QString &pageRange,
                        bool allowChanged, const std::function<bool()> &stop) {
    if (format == "glb") {
        auto scene = exportGlb(RenderSnapshot::capture(document));
        const auto checksum = scene.manifest["scene"].toObject()["sha256"].toString();
        return {std::move(scene.glb), checksum, scene.manifest["losses"].toObject()};
    }
    SheetExportOptions options;
    options.allowChanged = allowChanged;
    if (!pageRange.isEmpty())
        options.sheets = resolveSheetPageRange(document, pageRange.toStdString());
    const auto snapshot = document.readSnapshot();
    auto pdf = renderCompactSheetPdf(snapshot, options, stop);
    auto losses = compactFindings(pdf.preflight, SheetExportSeverity::Warning);
    return {std::move(pdf.bytes), pdf.report["sha256"].toString(), std::move(losses),
            int(pdf.preflight.pages.size())};
}

} // namespace

struct CompactExportDestination::State {
    QString format;
    QString parent;
    QByteArray name;
    Descriptor directory;
};

CompactExportError::CompactExportError(const char *code, const char *message, QString path,
                                       QJsonObject details)
    : std::runtime_error(message), code(QString::fromLatin1(code)), path(std::move(path)),
      details(std::move(details)) {}

CompactExportDestination::CompactExportDestination(QString format, QString path,
                                                   const QString &savePath,
                                                   const QString &outcomesDirectory) {
    if (format != "glb" && format != "sheet-pdf")
        fail("INVALID_REQUEST", "Choose a supported launch export format.", "format");
    const auto slash = path.lastIndexOf('/');
    const auto name = path.mid(slash + 1);
    if (name.isEmpty() || name == "." || name == ".." || path.contains(QChar(0)))
        fail("INVALID_PATH", "Choose a new export file.", "destination_invalid");
    if (!path.startsWith('/'))
        path.prepend(QDir::currentPath() + '/');
    const auto parent = path.left(path.lastIndexOf('/') + 1);
    auto directory = openDirectory(parent);
    if (directory.get() < 0)
        fail("INVALID_PATH", "The export directory must exist without symbolic links.",
             "destination_invalid");
    const auto encodedName = QFile::encodeName(name);
    requireAbsent(directory.get(), encodedName);
    const auto canonicalParent = QDir(parent).canonicalPath();
    if (canonicalParent.isEmpty())
        fail("INVALID_PATH", "Could not resolve the export directory.", "destination_invalid");
    const auto target = QDir(canonicalParent).filePath(name);
    QString saveTarget;
    if (!savePath.isEmpty()) {
        const QFileInfo save(savePath);
        saveTarget = save.exists() ? save.canonicalFilePath()
                                    : QDir(save.absoluteDir().canonicalPath()).filePath(save.fileName());
    }
    // Validate before opening an outcome store, even if the launcher supplied
    // a not-yet-created directory beneath a symlinked ancestor.
    QString outcomes;
    if (!outcomesDirectory.isEmpty()) {
        QStringList tail;
        auto ancestor = QFileInfo(outcomesDirectory).absoluteFilePath();
        while (!QFileInfo::exists(ancestor)) {
            const QFileInfo info(ancestor);
            tail.prepend(info.fileName());
            ancestor = info.absolutePath();
        }
        outcomes = QFileInfo(ancestor).canonicalFilePath();
        if (outcomes.isEmpty() || !QFileInfo(outcomes).isDir())
            fail("INVALID_PATH", "Cannot resolve outcome storage.", "destination_invalid");
        for (const auto &part : tail)
            outcomes = QDir(outcomes).filePath(part);
        outcomes = QDir::cleanPath(outcomes);
    }
    if (target == saveTarget || target == saveTarget + ".bak" ||
        target == saveTarget + ".automation.lock" || target == outcomes ||
        (!outcomes.isEmpty() && (outcomes == "/" || target.startsWith(outcomes + '/'))))
        fail("INVALID_PATH", "Export requires a separate artifact destination.",
             "destination_overlap");
    requireSameDirectory(directory.get(), parent);
    state_ = std::make_shared<State>(
        State{std::move(format), parent, encodedName, std::move(directory)});
}

const QString &CompactExportDestination::format() const { return state_->format; }

QJsonObject compactExportSchema(const CompactExportDestination &destination) {
    QJsonObject fields{
        {"format", QJsonObject{{"type", "string"}, {"const", destination.format()}}},
        {"documentId", stringPattern(documentPattern, 32)},
        {"expectedRevision", stringPattern("^(0|[1-9][0-9]*)$", 20)}};
    if (destination.format() == "sheet-pdf") {
        fields["allowChanged"] = QJsonObject{{"type", "boolean"}, {"default", false},
                                              {"description", "Include changed views with warnings."}};
        fields["pageRange"] = QJsonObject{{"type", "string"}, {"minLength", 1},
                                         {"maxLength", pageRangeChars},
                                         {"description", "Page numbers or ranges such as A-101..A-301."}};
    }
    return closedSchema(std::move(fields), {"format", "documentId", "expectedRevision"});
}

QJsonObject compactExportDescription(const CompactExportDestination &destination) {
    const bool pdf = destination.format() == "sheet-pdf";
    QJsonObject fields{
        {"format", QJsonObject{{"type", "string"}, {"const", destination.format()}}},
        {"documentId", stringPattern(documentPattern, 32)},
        {"revision", stringPattern("^(0|[1-9][0-9]*)$", 20)},
        {"artifactId", stringPattern("^sha256:[0-9a-f]{64}$", 71)},
        {"mimeType", QJsonObject{{"const", pdf ? "application/pdf" : "model/gltf-binary"}}},
        {"sha256", stringPattern("^[0-9a-f]{64}$", 64)},
        {"bytes", QJsonObject{{"type", "integer"}, {"minimum", 1}}},
        {"losses", QJsonObject{{"type", "object"},
                                {"additionalProperties", QJsonObject{{"type", "integer"},
                                                                     {"minimum", 0}}}}}};
    QJsonArray required{"format", "documentId", "revision", "artifactId", "mimeType",
                        "sha256", "bytes", "losses"};
    if (pdf) {
        fields["pageCount"] = QJsonObject{{"type", "integer"}, {"minimum", 1}};
        required.append("pageCount");
    }
    return {{"name", "model.export"},
            {"description", pdf ? "Export preflighted sheets at the specified live revision to the "
                                  "launcher-bound PDF file. Review losses and the reconciliation "
                                  "report attached to the PDF."
                                : "Export a GLB at the specified live revision to the launcher-bound "
                                  "file. Review the receipt for any export losses."},
            {"inputSchema", compactExportSchema(destination)},
            {"outputSchema", closedSchema(std::move(fields), std::move(required))},
            {"annotations", QJsonObject{{"readOnlyHint", false}, {"destructiveHint", false},
                                         {"idempotentHint", false}, {"openWorldHint", false}}},
            {"example", QJsonObject{{"format", destination.format()},
                                    {"documentId", QString(32, '0')},
                                    {"expectedRevision", "1"}}}};
}

QJsonObject compactExport(const Document &document, const CompactExportDestination &destination,
                          const QJsonObject &request, const std::function<bool()> &canceled) {
    const auto &bound = *destination.state_;
    const bool pdf = bound.format == "sheet-pdf";
    for (auto field = request.begin(); field != request.end(); ++field)
        if (field.key() != "format" && field.key() != "documentId" &&
            field.key() != "expectedRevision" && !(pdf && (field.key() == "pageRange" || field.key() == "allowChanged")))
            fail("INVALID_REQUEST", "Export accepts only the fields in its tool schema.",
                 "unknown_field");
    if (!request["format"].isString())
        fail("INVALID_REQUEST", "Supply the launch-authorized export format.", "missing_format",
             "/format");
    if (request["format"] != bound.format)
        fail("PERMISSION_DENIED", "The requested export format is outside the launch grant.",
             "format_not_granted", "/format");
    static const QRegularExpression documentId(QString::fromLatin1(documentPattern));
    const auto requestedId = request["documentId"].toString();
    if (requestedId.size() != 32 || !documentId.match(requestedId).hasMatch())
        fail("INVALID_REQUEST", "Supply the document ID from model.summary.", "document_id",
             "/documentId");
    const auto identity = QString::fromStdString(document.identity());
    if (requestedId != identity)
        fail("WRONG_DOCUMENT", "Use the document ID from model.summary.", "source_invalidated",
             "/documentId");
    const auto expected = request["expectedRevision"].toString();
    bool numeric = false;
    const auto revision = expected.toULongLong(&numeric);
    if (!numeric || QString::number(revision) != expected)
        fail("INVALID_REQUEST", "Supply a canonical uint64 revision.", "revision",
             "/expectedRevision");
    if (request.contains("allowChanged") && !request["allowChanged"].isBool())
        fail("INVALID_REQUEST", "Use a boolean for changed views.", "allow_changed", "/allowChanged");
    const auto pageRange = request["pageRange"].toString();
    if (request.contains("pageRange") && (pageRange.isEmpty() || pageRange.size() > pageRangeChars))
        fail("INVALID_REQUEST", "Supply a bounded, nonempty page range.", "page_range", "/pageRange");

    const auto stamp = document.saveStamp();
    auto checkSource = [&] {
        if (document.revision() != revision || !document.isCurrentSnapshot(stamp))
            fail("STALE_SOURCE", "The export source changed. Refresh model.summary.",
                 "source_invalidated", "/expectedRevision");
    };
    auto stop = [&] {
        if (canceled && canceled())
            return true;
        checkSource();
        return false;
    };
    checkCanceled(stop);
    requireSameDirectory(bound.directory.get(), bound.parent);
    requireAbsent(bound.directory.get(), bound.name);
    Artifact artifact;
    try {
        artifact = exportArtifact(document, bound.format, pageRange, request["allowChanged"].toBool(), stop);
    } catch (const SheetExportError &error) {
        if (error.code() == "EXPORT_BLOCKED") {
            QJsonObject findings;
            if (error.preflight())
                findings = compactFindings(*error.preflight(), SheetExportSeverity::Blocking);
            fail("EXPORT_BLOCKED", "Sheet preflight blocked export.", "sheet_preflight", {},
                 {{"findings", findings}});
        }
        if (error.code() == "INVALID_REQUEST")
            fail("INVALID_REQUEST", "The selected sheets cannot be exported.", "page_range",
                 "/pageRange");
        fail("EXPORT_FAILED", "Could not render the export artifact.", "artifact_failed");
    } catch (const PreviewError &error) {
        const auto code = error.code.toLatin1();
        const auto reason = error.reason.toLatin1();
        fail(code.constData(), "Could not render the PDF artifact.", reason.constData());
    } catch (const CompactExportError &) {
        throw;
    } catch (const std::exception &) {
        fail("EXPORT_FAILED", "Could not generate the export artifact.", "artifact_failed");
    }
    checkCanceled(stop);
    QJsonObject receipt{{"format", bound.format},
                        {"documentId", identity},
                        {"revision", expected},
                        {"artifactId", "sha256:" + artifact.checksum},
                        {"mimeType", pdf ? "application/pdf" : "model/gltf-binary"},
                        {"bytes", qint64(artifact.bytes.size())},
                        {"sha256", artifact.checksum},
                        {"losses", artifact.losses}};
    if (pdf)
        receipt["pageCount"] = artifact.pages;
    // The receipt appears as JSON twice, once escaped inside a JSON string. Up
    // to six bytes per encoded byte is conservative. The remaining KiB covers
    // all framing, including the worst-case escaping of a 128-byte JSON-RPC ID.
    const auto receiptBytes = QJsonDocument(receipt).toJson(QJsonDocument::Compact).size();
    if (receiptBytes > (sessionResponseBytes - 1024) / 7)
        fail("LIMIT_EXCEEDED", "Export receipt exceeds the response limit.", "response_bytes");

    const int dir = bound.directory.get();
    Descriptor artifactFile(::openat(dir, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600));
    if (artifactFile.get() < 0)
        fail("EXPORT_FAILED", "Could not create private export staging.", "destination_write");
    Descriptor syncDirectory(::openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (syncDirectory.get() < 0)
        fail("EXPORT_FAILED", "Could not open the export directory.", "destination_write");
    stageArtifact(artifactFile.get(), artifact.bytes, stop);

    checkCanceled(stop);
    requireSameDirectory(dir, bound.parent);
    linkArtifact(artifactFile.get(), dir, bound.name);
    // The link is the publication boundary. A later sync failure cannot undo it.
    (void)syncDescriptor(syncDirectory.get());
    return receipt;
}

} // namespace sketchy
