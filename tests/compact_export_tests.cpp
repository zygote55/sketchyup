#include "automation/compact_export.hpp"
#include "core/drawing_sheets.hpp"
#include "core/model.hpp"
#include "core/scenes.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <iostream>
#include <unistd.h>

using namespace sketchy;

namespace {

void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

template <class Operation> CompactExportError rejects(const char *code, Operation operation) {
    try {
        operation();
    } catch (const CompactExportError &error) {
        if (error.code == code)
            return error;
        throw std::runtime_error("Expected " + std::string(code) + ", got " +
                                 error.code.toStdString() + ": " + error.what());
    }
    throw std::runtime_error("Expected a failure: " + std::string(code));
}

QJsonObject request(const Document &document, const char *format = "glb") {
    return {{"format", format},
            {"documentId", QString::fromStdString(document.identity())},
            {"expectedRevision", QString::number(document.revision())}};
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Could not read test artifact");
    return file.readAll();
}

void writeFile(const QString &path, const QByteArray &content) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly | QIODevice::NewOnly), "Could not create racing target");
    check(file.write(content) == content.size() && file.flush(), "Could not write racing target");
}

void checkArtifact(const QJsonObject &receipt, const QJsonObject &source, const QByteArray &bytes) {
    const auto checksum = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    check(receipt["artifactId"] == "sha256:" + checksum && receipt["sha256"] == checksum &&
              receipt["bytes"].toInteger() == bytes.size() &&
              receipt["documentId"] == source["documentId"] &&
              receipt["revision"] == source["expectedRevision"] && receipt["losses"].isObject(),
          "Receipt identifies the complete artifact and exact source");
    check(!receipt.contains("path"), "Artifact receipt keeps the launcher path private");
}

void glbPublication() {
    QTemporaryDir root;
    check(root.isValid(), "Could not create test directory");
    Document document;
    document.addFace({{{0, 0, 0}, {2, 0, 0}, {0, 2, 0}}}, "Triangle");
    const auto source = request(document);
    const auto path = root.filePath("mesh.glb");
    const CompactExportDestination destination("glb", path);

    auto args = source;
    args.remove("documentId");
    rejects("INVALID_REQUEST", [&] { compactExport(document, destination, args); });
    args = source;
    args["expectedRevision"] = "01";
    rejects("INVALID_REQUEST", [&] { compactExport(document, destination, args); });
    args["expectedRevision"] = "18446744073709551616";
    rejects("INVALID_REQUEST", [&] { compactExport(document, destination, args); });
    args["expectedRevision"] = "0";
    rejects("STALE_SOURCE", [&] { compactExport(document, destination, args); });
    args = source;
    args["path"] = root.filePath("ungranted.glb");
    rejects("INVALID_REQUEST", [&] { compactExport(document, destination, args); });
    args = source;
    args["format"] = "sheet-pdf";
    rejects("PERMISSION_DENIED", [&] { compactExport(document, destination, args); });
    const Document another;
    rejects("WRONG_DOCUMENT", [&] { compactExport(another, destination, source); });
    check(!QFileInfo::exists(path), "Refused export leaves no artifact");

    const auto tool = compactExportDescription(destination);
    check(tool["name"] == "model.export" && tool["inputSchema"] == compactExportSchema(destination) &&
              tool["outputSchema"].isObject() && tool["example"].isObject() &&
              !tool["annotations"].toObject()["readOnlyHint"].toBool(true),
          "Discovery includes schemas and identifies the artifact write");
    const auto receipt = compactExport(document, destination, source);
    const auto bytes = readFile(path);
    check(bytes.startsWith("glTF") && receipt["mimeType"] == "model/gltf-binary",
          "The published artifact is a GLB");
    checkArtifact(receipt, source, bytes);
    rejects("FILE_EXISTS", [&] { compactExport(document, destination, source); });
    check(readFile(path) == bytes && request(document) == source && document.dirty(),
          "Repeated export preserves the first artifact and model save state");
}

void launcherDestination() {
    QTemporaryDir root;
    check(root.isValid(), "Could not create test directory");
    QDir dir(root.path());
    check(dir.mkdir("outcomes"), "Could not create outcome directory");
    const auto outcome = root.filePath("outcomes");
    const auto save = root.filePath("model.sketchy");
    rejects("INVALID_PATH", [&] {
        CompactExportDestination destination("glb", root.filePath("./model.sketchy"), save, outcome);
    });
    rejects("INVALID_PATH", [&] {
        CompactExportDestination destination("glb", root.filePath("outcomes/artifact.glb"), save,
                                             outcome);
    });
    const auto alias = QFile::encodeName(root.filePath("parent-alias"));
    check(::symlink(QFile::encodeName(outcome).constData(), alias.constData()) == 0,
          "Could not create a symbolic link to the directory");
    rejects("INVALID_PATH", [&] {
        CompactExportDestination destination("glb", root.filePath("parent-alias/../artifact.glb"));
    });
    const auto dangling = root.filePath("dangling.glb");
    check(::symlink("missing", QFile::encodeName(dangling).constData()) == 0,
          "Could not create a dangling destination link");
    rejects("FILE_EXISTS", [&] { CompactExportDestination destination("glb", dangling); });
}

void publicationRaces() {
    QTemporaryDir root;
    check(root.isValid(), "Could not create test directory");
    QDir dir(root.path());
    check(dir.mkdir("output"), "Could not create original directory");
    Document document;
    document.addFace({{{0, 0, 0}, {2, 0, 0}, {0, 2, 0}}}, "First commit");
    const auto source = request(document);
    const auto path = root.filePath("output/artifact.glb");
    const CompactExportDestination destination("glb", path);

    // The small GLB has one staging write. The fourth probe runs immediately
    // before publication, with the complete file staged privately.
    constexpr int finalProbe = 4;
    int probes = 0;
    rejects("RENDER_CANCELED", [&] {
        compactExport(document, destination, source, [&] { return ++probes == finalProbe; });
    });
    const QDir output(root.filePath("output"));
    check(output.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot) &&
              request(document) == source,
          "Late cancellation leaves no staged or final file and preserves the model revision");

    probes = 0;
    const auto competing = QByteArray("competing writer");
    rejects("FILE_EXISTS", [&] {
        compactExport(document, destination, source, [&] {
            if (++probes == finalProbe)
                writeFile(path, competing);
            return false;
        });
    });
    check(readFile(path) == competing && QFile::remove(path), "Competing writer keeps its artifact");

    probes = 0;
    rejects("FILE_CHANGED", [&] {
        compactExport(document, destination, source, [&] {
            if (++probes == finalProbe)
                check(dir.rename("output", "old") && dir.mkdir("output"),
                      "Could not replace the parent directory");
            return false;
        });
    });
    check(!QFileInfo::exists(path) && !QFileInfo::exists(root.filePath("old/artifact.glb")),
          "Directory replacement leaves both paths unpublished");

    const CompactExportDestination rebound("glb", path);
    probes = 0;
    rejects("STALE_SOURCE", [&] {
        compactExport(document, rebound, source, [&] {
            if (++probes == finalProbe) {
                document.addFace({{{4, 0, 0}, {6, 0, 0}, {4, 2, 0}}}, "Second commit");
                document.undo();
            }
            return false;
        });
    });
    const auto beforeRace = source["expectedRevision"].toString().toULongLong();
    check(!QFileInfo::exists(path) && document.revision() > beforeRace && document.bodies().size() == 1,
          "Restoring the geometry by undo still invalidates the prior revision");
    compactExport(document, rebound, request(document));
    check(QFileInfo::exists(path), "A later request can export the current revision");
}

void sheetPdf() {
    QTemporaryDir root;
    check(root.isValid(), "Could not create test directory");
    Document document;
    const auto page = createDrawingSheet(document, "Plan", {210, 297}, "A-101", 10);
    createDrawingSheet(document, "Second", {420, 297}, "A-102", 10);
    const auto path = root.filePath("sheet.pdf");
    const CompactExportDestination destination("sheet-pdf", path);
    auto args = request(document, "sheet-pdf");
    args["pageRange"] = "missing page";
    rejects("INVALID_REQUEST", [&] { compactExport(document, destination, args); });

    args["pageRange"] = "A-102";
    try {
        const auto receipt = compactExport(document, destination, args);
        const auto bytes = readFile(path);
        check(bytes.startsWith("%PDF-") && receipt["pageCount"] == 1 &&
                  receipt["mimeType"] == "application/pdf",
              "PDF output contains the selected sheet");
        checkArtifact(receipt, args, bytes);
    } catch (const CompactExportError &error) {
        if (error.code != "RENDER_UNAVAILABLE" && error.code != "RENDER_DISABLED")
            throw;
        check(error.details["reason"].isString() && !QFileInfo::exists(path),
              "Unavailable PDF runtime leaves no artifact");
        const auto glbPath = root.filePath("independent.glb");
        const CompactExportDestination glb("glb", glbPath);
        document.addFace({{{0, 0, 0}, {2, 0, 0}, {0, 2, 0}}}, "Triangle");
        compactExport(document, glb, request(document));
        check(readFile(glbPath).startsWith("glTF"), "GLB works without PDF dependencies");
        return;
    }

    SceneSnapshot camera;
    camera.camera = SceneCamera{};
    camera.camera->orthographic = true;
    const auto scene = createScene(document, "Plan", camera);
    DrawingViewRecord view;
    view.name = "Broken view";
    view.sheet = page;
    view.source = {DrawingViewSourceKind::Scene, scene};
    view.frame = {20, 20, 80, 50};
    view.scaleDenominator = 20;
    createDrawingView(document, view);
    eraseScene(document, scene);
    const auto brokenPath = root.filePath("broken.pdf");
    const CompactExportDestination broken("sheet-pdf", brokenPath);
    args = request(document, "sheet-pdf");
    args["pageRange"] = "A-101";
    const auto error = rejects("EXPORT_BLOCKED", [&] { compactExport(document, broken, args); });
    check(error.details["reason"] == "sheet_preflight" &&
              error.details["findings"].toObject()["viewBroken"] == 1 &&
              !QFileInfo::exists(brokenPath),
          "Shared preflight refuses a broken view without publishing");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        glbPublication();
        launcherDestination();
        publicationRaces();
        sheetPdf();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
