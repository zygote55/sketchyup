#include "core/component_parameters.hpp"
#include "core/groups.hpp"
#include "io/document_io.hpp"
#include "io/native_format.hpp"
#include "core/terrain_records.hpp"
#include "sketchyup/version.hpp"
#include "core/wall_commands.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <functional>
#include <future>
#include <iostream>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
QByteArray read(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Read fixture");
    return file.readAll();
}
void write(const QString &path, const QByteArray &data) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Write fixture");
}
template <class F> void rejects(F op) {
    bool failed = false;
    try {
        op();
    } catch (const std::exception &) {
        failed = true;
    }
    check(failed, "Unsafe native operation must fail");
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        check(QJsonDocument::fromJson(read(QString(SOURCE_DIR) + "/docs/api/native-format-v1.json"))
                      .object() == nativeFormatCapabilities(),
              "Shipped public format contract matches implementation");
        QTemporaryDir files;
        check(files.isValid(), "Migration fixture directory");
        {
            // R107.b2 (ADR 0181, R107.b2 design "The record (schema 35)"): a georeferenced reference image is
            // schema 35 with reference-geo-v1. The retained fixture reopens bit for bit, and a file that names
            // a feature this build does not know is refused.
            const auto fixture = read(QString(SOURCE_DIR) + "/tests/fixtures/reference-geo-v35.sketchyup");
            const auto opened = decodeContainer(fixture);
            bool georeferenced = false;
            for (const auto &[id, body] : opened.bodies())
                georeferenced = georeferenced || (body->referenceImage && body->referenceImage->georeference);
            check(nativeDocumentVersionFor(opened) == 35 && nativeReferenceGeoDocumentVersion == 35 && georeferenced,
                  "The schema-35 fixture holds a georeferenced reference image");
            check(fixture.contains("reference-geo-v1") && fixture.contains("json-v35"),
                  "Schema 35 names reference-geo-v1 and is encoded as json-v35");
            check(encodeContainer(opened) == fixture, "The schema-35 fixture re-encodes bit for bit");
            auto unknown = fixture;
            unknown.replace("reference-geo-v1", "reference-geo-v2");
            bool refused = false;
            try {
                decodeContainer(unknown);
            } catch (const std::exception &) {
                refused = true;
            }
            check(refused, "A container that names an unknown required feature is refused");
            const auto prior = qEnvironmentVariable("SKETCHYUP_PRIOR_CLI");
            if (!prior.isEmpty()) {
                // The prior release (1.7.0) reads schemas 1 to 35: it must open this file and leave it unchanged.
                const auto path = files.filePath("prior-reference-geo.sketchyup");
                write(path, fixture);
                QProcess process;
                process.start(prior, {"--validate-native", path});
                check(process.waitForFinished(30000) && process.exitCode() == 0 && read(path) == fixture,
                      "The prior release opens a schema-35 file unchanged");
                std::cout << "prior release check: "
                          << process.readAllStandardError().trimmed().toStdString() << '\n';
            }
        }
        {
            // R093.c: component parameters are stored in schema 28; a parameter-free model
            // keeps the lowest schema its content needs.
            Document model;
            const auto face = model.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
            const auto component = createComponent(model, face, "Panel");
            const auto plain = encodeContainer(model);
            ComponentParameterSpec width;
            width.name = "width";
            width.label = "Width";
            width.expression = "1 m";
            defineComponentParameter(model, component.definition, width);
            const auto parametric = encodeContainer(model);
            check(nativeDocumentVersionFor(model) == nativeTerrainFreeDocumentVersion &&
                      encodeContainer(decodeContainer(parametric)) == parametric &&
                      decodeDocument(encodeDocument(model))
                              .definitions()
                              .at(component.definition)
                              ->parameters,
                  "The writer stores component parameters in schema 28");
            model.undo();
            check(nativeDocumentVersionFor(model) == nativeSheetFreeDocumentVersion,
                  "Removing the parameters returns to schema 26");
            check(!plain.isEmpty() && !encodeContainer(model).isEmpty(),
                  "A parameter-free model still saves");
        }
        {
            // D-075: an explode that drops the only placement's definition saves and reopens
            // without that definition, and the file keeps its geometry.
            Document model;
            const auto face = model.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
            const auto component = createComponent(model, face, "Panel");
            explodeGroup(model, component.instance);
            check(model.definitions().empty(), "The explode drops the orphaned definition");
            const auto container = encodeContainer(model);
            const auto reopened = decodeContainer(container);
            check(reopened.definitions().empty() && reopened.instances().empty() &&
                      encodeDocument(reopened) == encodeDocument(model),
                  "A document saved after a dropped definition reopens unchanged");
        }
        {
            Document model;
            model.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 3, 0}, {0, 3, 0}}});
            const auto container = encodeContainer(model);
            const auto length = qFromLittleEndian<quint32>(container.constData() + 12);
            const auto manifest = QJsonDocument::fromJson(container.mid(16, length)).object();
            const auto payload = container.mid(16 + length);
            check(manifest["writer"] == QStringLiteral(SKETCHYUP_WRITER),
                  "Fresh saves name the current release as their writer");
            check(encodeDocument(decodeDocument(payload)) ==
                      encodeDocument(decodeContainer(container)),
                  "Raw and packaged paths apply the same native record decoder");
            auto repack = [&](const QByteArray &replacement) {
                auto updated = manifest;
                auto chunks = updated["chunks"].toArray();
                auto chunk = chunks[0].toObject();
                chunk["bytes"] = QString::number(replacement.size());
                chunk["sha256"] = QString::fromLatin1(
                    QCryptographicHash::hash(replacement, QCryptographicHash::Sha256).toHex());
                chunks[0] = chunk;
                updated["chunks"] = chunks;
                const auto encoded = QJsonDocument(updated).toJson(QJsonDocument::Compact);
                auto header = container.first(16);
                qToLittleEndian<quint32>(encoded.size(), header.data() + 12);
                return header + encoded + replacement;
            };
            for (int invalid = 0; invalid < 6; ++invalid) {
                auto root = QJsonDocument::fromJson(payload).object();
                if (invalid == 0)
                    root["unknownRequiredRecord"] = true;
                else if (invalid == 1)
                    root["nextId"] = "1";
                else if (invalid == 2) {
                    auto bodies = root["bodies"].toArray();
                    auto body = bodies[0].toObject();
                    auto vertices = body["vertices"].toArray();
                    auto vertex = vertices[0].toArray();
                    vertex[1] = "invalid coordinate";
                    vertices[0] = vertex;
                    body["vertices"] = vertices;
                    bodies[0] = body;
                    root["bodies"] = bodies;
                } else {
                    auto bodies = root["bodies"].toArray();
                    auto body = bodies[0].toObject();
                    auto edges = body["edges"].toArray();
                    if (invalid == 3)
                        edges.removeLast();
                    else if (invalid == 4)
                        body["nextEdgeId"] = "1";
                    else {
                        auto edge = edges[0].toArray();
                        edge[2] = "999999";
                        edges[0] = edge;
                    }
                    body["edges"] = edges;
                    bodies[0] = body;
                    root["bodies"] = bodies;
                }
                const auto rejected = QJsonDocument(root).toJson(QJsonDocument::Compact);
                rejects([&] { decodeDocument(rejected); });
                rejects([&] { decodeContainer(repack(rejected)); });
            }
            rejects([&] { decodeContainer(repack("{")); });
        }
        {
            auto legacy = QJsonDocument::fromJson(
                              read(QString(SOURCE_DIR) + "/tests/fixtures/raw-scene-v1.json"))
                              .object();
            auto bodies = legacy["bodies"].toArray();
            auto body = bodies[0].toObject();
            body["wires"] = QJsonArray{QJsonArray{"1", "1"}};
            bodies[0] = body;
            legacy["bodies"] = bodies;
            rejects([&] { decodeDocument(QJsonDocument(legacy).toJson()); });

            auto components =
                QJsonDocument::fromJson(
                    encodeDocument(loadDocument(
                        QString(SOURCE_DIR) + "/tests/fixtures/container-components-v8.sketchyup")))
                    .object();
            auto definitions = components["definitions"].toArray();
            bool corrupted = false;
            for (qsizetype index = 0; index < definitions.size() && !corrupted; ++index) {
                auto definition = definitions[index].toObject();
                auto members = definition["members"].toArray();
                for (qsizetype member = 0; member < members.size(); ++member) {
                    auto record = members[member].toObject();
                    auto edges = record["edges"].toArray();
                    if (edges.isEmpty())
                        continue;
                    edges.removeLast();
                    record["edges"] = edges;
                    members[member] = record;
                    definition["members"] = members;
                    definitions[index] = definition;
                    corrupted = true;
                    break;
                }
            }
            check(corrupted, "Component fixture includes explicit member topology");
            components["definitions"] = definitions;
            rejects([&] { decodeDocument(QJsonDocument(components).toJson()); });
        }
        QDir fixtures(QString(SOURCE_DIR) + "/tests/fixtures");
        const auto names =
            fixtures.entryList({"*.sketchyup", "raw-*.json"}, QDir::Files, QDir::Name);
        check(names.size() >= 20, "Historical fixture corpus present");
        int migrated{};
        for (const auto &name : names) {
            const auto source = fixtures.filePath(name),
                       output = files.filePath(name + ".current.sketchyup");
            const auto before = read(source), model = encodeDocument(loadDocument(source));
            const auto inspected = inspectNativeFile(source);
            check(inspected["valid"] == true && inspected["documentVersion"].toInt() >= 1,
                  "Historical file fully validates");
            const auto report = migrateNativeFile(source, output);
            // The writer emits the lowest schema the content needs (ADR 0163 decision 2,
            // ADR 0165 §5).
            const auto loaded = loadDocument(source);
            bool parametric = false;
            for (const auto &[id, definition] : loaded.definitions())
                parametric = parametric || definition->parameters;
            const auto sheets = !loaded.drawingSheets().empty();
            const auto presentation = !loaded.cameraPaths().empty() || !loaded.renderPresets().empty();
            const auto edgeStroke = bool(loaded.style().edgeStroke);
            const auto textureSized = std::any_of(
                loaded.materials().begin(), loaded.materials().end(),
                [](const auto &entry) { return entry.second->textureSize.has_value(); });
            const auto geographic = bool(loaded.site() && loaded.site()->geographic);
            // Schema 34 (ADR 0181 §3.2): a terrain from a GeoTIFF elevation file carries its source record.
            const auto demTerrain = std::any_of(
                loaded.bodies().begin(), loaded.bodies().end(), [](const auto &entry) {
                    return entry.second->terrain && entry.second->terrain->provenance.dem;
                });
            const auto referenceGeo = std::any_of(
                loaded.bodies().begin(), loaded.bodies().end(), [](const auto &entry) {
                    return entry.second->referenceImage && entry.second->referenceImage->georeference;
                });
            check(report["sourceUnmodified"] == true &&
                      report["outputDocumentVersion"] ==
                          (referenceGeo  ? nativeReferenceGeoDocumentVersion
                           : demTerrain     ? nativeDemTerrainDocumentVersion
                           : textureSized ? nativeMaterialTextureSizeDocumentVersion
                           : geographic   ? nativeGeographicSiteDocumentVersion
                           : edgeStroke   ? nativeEdgeStylesDocumentVersion
                           : presentation ? nativePresentationDocumentVersion
                           : parametric   ? nativeTerrainFreeDocumentVersion
                           : sheets       ? nativeParameterFreeDocumentVersion
                                          : nativeSheetFreeDocumentVersion),
                  "Migration report identifies public schema");
            check(read(source) == before && encodeDocument(loadDocument(output)) == model,
                  "Migration preserves source bytes and all model records");
            check(!inspectNativeFile(output)["migrationNeeded"].toBool(),
                  "Current container requires no migration");
            rejects([&] { migrateNativeFile(source, output); });
            check(encodeDocument(loadDocument(output)) == model,
                  "Existing migration destination is not replaced");
            ++migrated;
        }
        // Exercise every accepted raw schema version, including versions with no
        // surviving feature-rich binary fixture in the repository.
        for (int version = 1; version <= nativeDocumentVersion; ++version) {
            auto tree = QJsonDocument::fromJson(encodeDocument(Document{})).object();
            tree["version"] = version;
            for (const auto &[introduced, fields] : std::vector<std::pair<int, QStringList>>{
                     {8, {"definitions", "instances", "nextDefinitionId"}},
                     {9, {"tags", "nextTagId"}},
                     {10, {"materials", "nextMaterialId"}},
                     {11, {"assets", "nextAssetId", "assetStorage"}},
                     {12, {"displayUnits"}},
                     {15, {"hosted"}},
                     {17, {"style"}},
                     {18, {"scenes", "nextSceneId"}},
                     {19, {"sections", "nextSectionId", "activeSections"}},
                     {21, {"annotations", "nextAnnotationId"}},
                     {23, {"solar"}},
                     {25, {"displayPrecision"}},
                     {30, {"presentation"}}})
                if (version < introduced)
                    for (const auto &field : fields)
                        tree.remove(field);
            if (version >= 27) {
                tree["drawingSheets"] = QJsonArray{};
                tree["nextDrawingSheetId"] = "1";
                tree["drawingViews"] = QJsonArray{};
                tree["nextDrawingViewId"] = "1";
                tree["drawingItems"] = QJsonArray{};
                tree["nextDrawingItemId"] = "1";
            }
            if (version >= 28) {
                tree["componentParameters"] = QJsonArray{};
                tree["componentParameterOverrides"] = QJsonArray{};
                tree["nextComponentDriverId"] = "1";
            }
            if (version >= 29) {
                tree["site"] = QJsonValue::Null;
                tree["terrainMesh"] = QJsonValue::Null;
            }
            if (version >= 30)
                tree["presentation"] = QJsonObject{{"cameraPaths", QJsonArray{}},
                                                  {"nextCameraPathId", "1"},
                                                  {"renderPresets", QJsonArray{}},
                                                  {"nextRenderPresetId", "1"}};
            if (version == 1)
                tree.remove("revision");
            if (version == nativeWallGraphDocumentVersion) {
                Document graph;
                createWall(graph, WallPointNode{0, 0}, WallPointNode{4, 0}, .2);
                tree = QJsonDocument::fromJson(encodeDocument(graph)).object();
            } else if (version == nativeWallRulesDocumentVersion) {
                const auto plan = loadDocument(QString(SOURCE_DIR) + "/examples/architecture-plan.sketchyup");
                tree = QJsonDocument::fromJson(encodeDocument(plan)).object();
            }
            const auto source = files.filePath(QString("raw-v%1.json").arg(version));
            const auto destination = source + ".sketchyup";
            const auto original = QJsonDocument(tree).toJson();
            write(source, original);
            const auto report = migrateNativeFile(source, destination);
            check(report["documentVersion"] == version && read(source) == original &&
                      encodeDocument(loadDocument(source)) ==
                          encodeDocument(loadDocument(destination)),
                  "Every supported raw document version migrates on a copy");
        }
        const auto valid = fixtures.filePath("m4-complete-v11.sketchyup"),
                   bad = files.filePath("bad.sketchyup"),
                   out = files.filePath("rejected.sketchyup");
        auto mutateManifest = [&](const std::function<void(QJsonObject &)> &mutate) {
            auto bytes = read(valid);
            const auto length = qFromLittleEndian<quint32>(bytes.constData() + 12);
            auto manifest = QJsonDocument::fromJson(bytes.mid(16, length)).object();
            mutate(manifest);
            const auto encoded = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
            auto header = bytes.first(16);
            qToLittleEndian<quint32>(encoded.size(), header.data() + 12);
            write(bad, header + encoded + bytes.mid(16 + length));
            rejects([&] { migrateNativeFile(bad, out); });
            check(!QFileInfo::exists(out), "Unknown required records cannot publish output");
        };
        mutateManifest([](QJsonObject &manifest) {
            auto features = manifest["requiredFeatures"].toArray();
            features.append("unknown-required-v1");
            manifest["requiredFeatures"] = features;
        });
        mutateManifest([](QJsonObject &manifest) {
            auto chunks = manifest["chunks"].toArray();
            auto chunk = chunks[0].toObject();
            chunk["kind"] = "unknown";
            chunks[0] = chunk;
            manifest["chunks"] = chunks;
        });
        {
            // The writer string is informational: documents from other releases still open.
            auto bytes = read(valid);
            const auto length = qFromLittleEndian<quint32>(bytes.constData() + 12);
            auto manifest = QJsonDocument::fromJson(bytes.mid(16, length)).object();
            check(manifest["writer"].isString() &&
                      manifest["writer"] != QStringLiteral(SKETCHYUP_WRITER),
                  "Retained fixture records an earlier writer");
            manifest["writer"] = "AnotherWriter/9.9.9";
            const auto encoded = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
            auto header = bytes.first(16);
            qToLittleEndian<quint32>(encoded.size(), header.data() + 12);
            const auto foreign = files.filePath("foreign-writer.sketchyup");
            write(foreign, header + encoded + bytes.mid(16 + length));
            check(encodeDocument(loadDocument(foreign)) == encodeDocument(loadDocument(valid)),
                  "Readers accept any writer string");
        }
        auto bytes = read(valid);
        qToLittleEndian<quint32>(999, bytes.data() + 8);
        write(bad, bytes);
        rejects([&] { inspectNativeFile(bad); });
        rejects([&] { migrateNativeFile(bad, out); });
        check(!QFileInfo::exists(out), "Future container cannot publish a migration");
        bytes = read(valid);
        bytes[bytes.size() - 1] ^= 1;
        write(bad, bytes);
        rejects([&] { migrateNativeFile(bad, out); });
        auto tree = QJsonDocument::fromJson(encodeDocument(loadDocument(valid))).object();
        tree["unknownRequiredRecord"] = true;
        write(bad, QJsonDocument(tree).toJson());
        rejects([&] { migrateNativeFile(bad, out); });
        tree.remove("unknownRequiredRecord");
        tree["version"] = nativeDocumentVersion + 1;
        write(bad, QJsonDocument(tree).toJson());
        rejects([&] { inspectNativeFile(bad); });
        const auto original = read(valid);
        rejects([&] { migrateNativeFile(valid, valid); });
        check(read(valid) == original, "In-place migration rejected");
        const auto link = files.filePath("symlink.sketchyup");
        check(QFile::link(valid, link), "Create destination link");
        rejects([&] { migrateNativeFile(valid, link); });
        check(read(valid) == original, "Symlink cannot redirect migration into source");
        const auto racing = files.filePath("race.sketchyup");
        auto attempt = [&] {
            try {
                migrateNativeFile(valid, racing);
                return true;
            } catch (const std::exception &) {
                return false;
            }
        };
        auto a = std::async(std::launch::async, attempt),
             b = std::async(std::launch::async, attempt);
        check(int(a.get()) + int(b.get()) == 1,
              "Concurrent publication admits exactly one writer without replacement");
        check(encodeDocument(loadDocument(racing)) == encodeDocument(loadDocument(valid)),
              "Racing publication is a complete verified container");
#ifdef CLI_PATH
        auto cli = [&](const QStringList &arguments, bool success = true) {
            QProcess process;
            process.start(CLI_PATH, arguments);
            check(process.waitForFinished(15000) && process.exitStatus() == QProcess::NormalExit &&
                      (process.exitCode() == 0) == success,
                  "Native format CLI exit status");
            const auto bytes =
                success ? process.readAllStandardOutput() : process.readAllStandardError();
            const auto object = QJsonDocument::fromJson(bytes).object();
            check(!object.empty(), "Native CLI reports structured JSON");
            return object;
        };
        {
            QProcess version;
            version.start(CLI_PATH, {"--version"});
            check(version.waitForFinished(15000) && version.exitStatus() == QProcess::NormalExit &&
                      version.exitCode() == 0 &&
                      version.readAllStandardOutput() == "sketchyup-cli " SKETCHYUP_VERSION "\n",
                  "CLI --version prints exactly \"sketchyup-cli VERSION\" (D-088)");
        }
        check(cli({"--format-capabilities"}) == nativeFormatCapabilities(),
              "CLI describes exact format contract");
        check(cli({"--inspect-native", valid})["documentVersion"] == 11 &&
                  cli({"--validate-native", valid})["valid"] == true,
              "CLI validates historical input");
        const auto cliOutput = files.filePath("cli.sketchyup");
        check(cli({"--migrate-native", valid, "--output", cliOutput})["status"] == "migrated",
              "CLI publishes migration copy");
        cli({"--migrate-native", valid, "--output", cliOutput}, false);
        cli({"--migrate-native", valid, "--output", valid}, false);
        cli({"--inspect-native", valid, "--output", cliOutput}, false);
        cli({"--format-capabilities", "--input", valid}, false);
        cli({"--inspect-native", valid, "--validate-native", valid}, false);
        cli({"--migrate-native", valid}, false);
        check(read(valid) == original, "CLI never overwrites its input");
#endif
        std::cout << migrated
                  << " historical native fixtures validate and migrate without source mutation\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
