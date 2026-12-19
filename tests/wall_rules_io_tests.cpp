#include "core/assets.hpp"
#include "core/materials.hpp"
#include "core/reference_images.hpp"
#include "core/terrain.hpp"
#include "core/wall_commands.hpp"
#include "io/native_format.hpp"
#include "io/recovery.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtEndian>
#include <iostream>
#include <stdexcept>

using namespace sketchy;
namespace {
void check(bool condition, const std::string &label) {
    if (!condition)
        throw std::runtime_error(label);
}

template <class F> void rejects(const std::string &label, F read) {
    try {
        read();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("Accepted malformed " + label);
}

QByteArray json(const QJsonObject &root) {
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Could not read " + path.toStdString());
    const auto bytes = file.readAll();
    check(file.error() == QFileDevice::NoError, "Could not finish reading " + path.toStdString());
    return bytes;
}

void writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
              file.write(bytes) == bytes.size() && file.flush(),
          "Could not write " + path.toStdString());
}

QByteArray retained(const QString &name) {
#ifdef SOURCE_DIR
    const QDir tests(QString::fromUtf8(SOURCE_DIR) + "/tests");
#else
    const auto tests = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir();
#endif
    return readFile(tests.filePath("fixtures/" + name));
}

QString digest(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

struct Container {
    QByteArray prefix, tail;
    QJsonObject manifest, root;

    explicit Container(const QByteArray &bytes) {
        check(bytes.size() >= 16 && bytes.startsWith(QByteArray("SKUPDOC\0", 8)) &&
                  qFromLittleEndian<quint32>(bytes.constData() + 8) == 2,
              "Expected SKUPDOC container version 2");
        prefix = bytes.left(16);
        const auto manifestSize = qFromLittleEndian<quint32>(bytes.constData() + 12);
        manifest = QJsonDocument::fromJson(bytes.mid(16, manifestSize)).object();
        const auto chunk = manifest["chunks"].toArray().first().toObject();
        const auto size = chunk["bytes"].toString().toLongLong();
        const auto payload = bytes.mid(16 + manifestSize);
        check(chunk["offset"] == "0" && chunk["kind"] == "document" &&
                  size > 0 && size <= payload.size() && chunk["sha256"] == digest(payload.left(size)),
              "Expected a checksummed document chunk at offset zero");
        root = QJsonDocument::fromJson(payload.left(size)).object();
        tail = payload.mid(size);
    }

    QByteArray encode() const {
        // Repair integrity metadata so malformed model records reach the model reader.
        auto metadata = manifest;
        auto chunks = metadata["chunks"].toArray();
        auto first = chunks.first().toObject();
        const auto payload = json(root);
        const auto delta = payload.size() - first["bytes"].toString().toLongLong();
        first["bytes"] = QString::number(payload.size());
        first["sha256"] = digest(payload);
        chunks[0] = first;
        for (qsizetype i = 1; i < chunks.size(); ++i) {
            auto chunk = chunks[i].toObject();
            chunk["offset"] = QString::number(chunk["offset"].toString().toLongLong() + delta);
            chunks[i] = chunk;
        }
        metadata["chunks"] = chunks;
        const auto encoded = json(metadata);
        auto header = prefix;
        qToLittleEndian<quint32>(encoded.size(), header.data() + 12);
        return header + encoded + payload + tail;
    }
};

template <class F> void changeObject(QJsonObject &parent, const char *key, F change) {
    auto object = parent[key].toObject();
    change(object);
    parent[key] = object;
}

template <class F> void changeArray(QJsonObject &parent, const char *key, F change) {
    auto array = parent[key].toArray();
    change(array);
    parent[key] = array;
}

void removeFeature(QJsonObject &manifest, const QString &feature) {
    changeArray(manifest, "requiredFeatures", [&](auto &features) {
        for (qsizetype i = 0; i < features.size(); ++i) {
            if (features[i] == feature) {
                features.removeAt(i);
                return;
            }
        }
        throw std::runtime_error("Test fixture is missing feature " + feature.toStdString());
    });
}

struct Fixture {
    Id fixedWall, spacedWall, door, follower, first, last;
};

Fixture addOpenings(Document &doc) {
    const auto components = test::createWallOpeningFixture(doc);
    const auto extra = placeComponent(doc, doc.instances().at(components.window)->definition,
                                      Transform::translation({40, 0, 0})).instance;
    const auto fixed = createWall(doc, WallPointNode{40, 40}, WallPointNode{70, 40}, .2);
    const auto spaced = createWall(doc, WallPointNode{40, 60}, WallPointNode{58, 60}, .2);
    setWallOpening(doc, components.door,
                   {fixed, WallSide::Left, WallOpeningKind::Door, 3, 0, 1.2, 2.1});
    setWallOpening(doc, components.sibling,
                   {fixed, WallSide::Left, WallOpeningKind::Door, 9, 0, 1.2, 2.1});
    setWallOpening(doc, extra,
                   {spaced, WallSide::Left, WallOpeningKind::Window, 4, 1, 1, 1.2});
    setWallOpening(doc, components.window,
                   {spaced, WallSide::Left, WallOpeningKind::Window, 12, 1, 1, 1.2});
    return {fixed, spaced, components.door, components.sibling, extra, components.window};
}

void addRules(Document &doc, const Fixture &fixture) {
    // Author in a different order than the wire and use descending member IDs.
    setWallRule(doc, fixture.first,
                WallEqualSpacing{fixture.spacedWall, {fixture.first, fixture.last}, 1, 2});
    setWallRule(doc, fixture.follower,
                WallFixedOffset{fixture.fixedWall, WallRuleAnchor::Opening, fixture.door, 6});
    setWallRule(doc, fixture.door, WallFixedOffset{fixture.fixedWall, WallRuleAnchor::End, 0, -27});
}

void checkRoundTrip(const Document &doc, int version) {
    const auto raw = encodeDocument(doc);
    const auto bytes = encodeContainer(doc);
    const Container container(bytes);
    const auto root = QJsonDocument::fromJson(raw).object();
    const auto graph = root["wallGraph"].toObject();
    check(root["version"] == version && container.root["version"] == version &&
              container.root["wallGraph"] == graph &&
              container.manifest["chunks"].toArray().first().toObject()["encoding"] ==
                  QString("json-v%1").arg(version),
          "Raw and container writers must select the same schema and wall graph");
    const auto features = container.manifest["requiredFeatures"].toArray();
    check(graph.contains("rules") == (version == 37) &&
              features.contains("wall-rules-v1") == (version == 37) &&
              features.contains("wall-graph-v1") == (version >= 36),
          "Wall features must match the stored graph and rules");
    for (const auto &loaded : {decodeDocument(raw), decodeContainer(bytes)})
        check(loaded.wallGraph() == doc.wallGraph() && !loaded.dirty() && !loaded.canUndo() &&
                  encodeDocument(loaded) == raw && encodeContainer(loaded) == bytes,
              "Reader must restore the graph and reproduce canonical bytes");
}

void checkRuleRows(const Document &doc, const Fixture &fixture) {
    const auto root = QJsonDocument::fromJson(encodeDocument(doc)).object();
    const auto id = [](Id value) { return QString::number(value); };
    const QJsonArray expected{
        QJsonObject{{"id", id(fixture.door)}, {"kind", "fixed-offset"},
                    {"wall", id(fixture.fixedWall)}, {"anchor", "end"},
                    {"driver", "0"}, {"offset", -27}},
        QJsonObject{{"id", id(fixture.follower)}, {"kind", "fixed-offset"},
                    {"wall", id(fixture.fixedWall)}, {"anchor", "opening"},
                    {"driver", id(fixture.door)}, {"offset", 6}},
        QJsonObject{{"id", id(fixture.first)}, {"kind", "equal-spacing"},
                    {"wall", id(fixture.spacedWall)},
                    {"members", QJsonArray{id(fixture.first), id(fixture.last)}},
                    {"startMargin", 1}, {"endMargin", 2}}};
    check(fixture.first > fixture.last &&
              root["wallGraph"].toObject()["rules"].toArray() == expected,
          "Expected exact rule fields, ascending numeric keys and authored member order");
}

void testCorruption(const Document &doc, const Fixture &fixture) {
    const Container current(encodeContainer(doc));
    const auto raw = QJsonDocument::fromJson(encodeDocument(doc)).object();
    const auto rejectRoot = [&](const std::string &label, auto change) {
        auto brokenRoot = raw;
        change(brokenRoot);
        rejects("raw " + label, [&] { decodeDocument(json(brokenRoot)); });
        auto brokenContainer = current;
        change(brokenContainer.root);
        rejects("container " + label, [&] { decodeContainer(brokenContainer.encode()); });
    };
    const auto rejectGraph = [&](const std::string &label, auto change) {
        rejectRoot(label, [&](auto &root) { changeObject(root, "wallGraph", change); });
    };
    const auto rejectRules = [&](const std::string &label, auto change) {
        rejectGraph(label, [&](auto &graph) { changeArray(graph, "rules", change); });
    };
    const auto rejectRow = [&](const std::string &label, qsizetype index, auto change) {
        rejectRules(label, [&](auto &rules) {
            auto row = rules[index].toObject();
            change(row);
            rules[index] = row;
        });
    };

    rejectRoot("schema 37 without wall graph", [](auto &root) { root.remove("wallGraph"); });
    rejectRoot("schema 36 with rules", [](auto &root) { root["version"] = 36; });
    rejectGraph("missing rules", [](auto &graph) { graph.remove("rules"); });
    rejectGraph("rules object", [](auto &graph) { graph["rules"] = QJsonObject{}; });
    rejectGraph("empty rules", [](auto &graph) { graph["rules"] = QJsonArray{}; });
    rejectRules("excess rule records", [](auto &rules) {
        const auto row = rules.first().toObject();
        while (rules.size() <= qsizetype(maxWallGraphRules))
            rules.append(row);
    });
    rejectRules("duplicate rule key", [](auto &rules) { rules.insert(0, rules.first().toObject()); });
    rejectRules("unordered rule keys", [](auto &rules) {
        const auto first = rules[0].toObject();
        rules[0] = rules[1].toObject();
        rules[1] = first;
    });
    rejectRow("unknown rule kind", 0, [](auto &row) { row["kind"] = "parallel"; });
    rejectRow("unknown rule field", 0, [](auto &row) { row["target"] = "1"; });
    rejectRow("noncanonical key", 0,
              [](auto &row) { row["id"] = "0" + row["id"].toString(); });
    rejectRow("invalid rule anchor", 0, [](auto &row) { row["anchor"] = "middle"; });
    rejectRow("endpoint anchor with a driver", 0,
              [&](auto &row) { row["driver"] = QString::number(fixture.follower); });
    rejectRow("opening anchor with zero driver", 1, [](auto &row) { row["driver"] = "0"; });
    rejectRow("opening anchor missing the driver field", 1, [](auto &row) { row.remove("driver"); });
    rejectRow("offset encoded as a string", 0, [](auto &row) { row["offset"] = "-27"; });
    rejectRow("offset contradicting the stored station", 0, [](auto &row) { row["offset"] = -28; });
    rejectRow("rule on the wrong host", 0,
              [&](auto &row) { row["wall"] = QString::number(fixture.spacedWall); });
    rejectRow("opening driven by itself", 1,
              [&](auto &row) { row["driver"] = QString::number(fixture.follower); });
    rejectRow("spacing missing a margin", 2, [](auto &row) { row.remove("startMargin"); });
    rejectRow("negative spacing margin", 2, [](auto &row) { row["endMargin"] = -1; });
    rejectRow("fewer than two members", 2, [&](auto &row) {
        row["members"] = QJsonArray{QString::number(fixture.first)};
    });
    rejectRow("excess rule members", 2, [](auto &row) {
        auto members = row["members"].toArray();
        while (members.size() <= qsizetype(maxWallRuleMembers))
            members.append("1");
        row["members"] = members;
    });
    rejectRow("duplicate rule member", 2, [](auto &row) {
        auto members = row["members"].toArray();
        members[1] = members[0].toString();
        row["members"] = members;
    });
    rejectRow("rule key differs from first member", 2, [&](auto &row) {
        row["members"] = QJsonArray{QString::number(fixture.last), QString::number(fixture.first)};
    });

    for (const auto *feature : {"wall-rules-v1", "wall-graph-v1", "edge-styles-v1"}) {
        auto broken = current;
        removeFeature(broken.manifest, feature);
        rejects(std::string("container missing ") + feature,
                [&] { decodeContainer(broken.encode()); });
    }
    auto duplicate = current;
    changeArray(duplicate.manifest, "requiredFeatures",
                [](auto &features) { features.append("wall-rules-v1"); });
    rejects("container duplicate rules token", [&] { decodeContainer(duplicate.encode()); });
    auto wrongEncoding = current;
    changeArray(wrongEncoding.manifest, "chunks", [](auto &chunks) {
        auto document = chunks[0].toObject();
        document["encoding"] = "json-v36";
        chunks[0] = document;
    });
    rejects("container v36 chunk label", [&] { decodeContainer(wrongEncoding.encode()); });
    auto downgraded = wrongEncoding;
    downgraded.root["version"] = 36;
    removeFeature(downgraded.manifest, "wall-rules-v1");
    rejects("container v36 wall graph with rules", [&] { decodeContainer(downgraded.encode()); });
    auto staleChecksum = encodeContainer(doc);
    staleChecksum[staleChecksum.size() - 1] = ' ';
    rejects("container stale document checksum", [&] { decodeContainer(staleChecksum); });
}

void testCompatibility(const Document &graphOnly) {
    checkRoundTrip(graphOnly, 36);
    auto patched = Container(encodeContainer(graphOnly));
    changeArray(patched.manifest, "requiredFeatures",
                [](auto &features) { features.append("wall-rules-v1"); });
    rejects("v36 container with the rules token", [&] { decodeContainer(patched.encode()); });

    for (const auto &[file, version] : {
             std::pair{"release-1.0.0-v26.sketchyup", 26},
             std::pair{"reference-geo-v35.sketchyup", 35}}) {
        const auto original = retained(file);
        auto prior = Container(original);
        const auto migrated = decodeContainer(original);
        checkRoundTrip(migrated, version);
        const auto fresh = encodeContainer(migrated);
        prior.manifest["writer"] = Container(fresh).manifest["writer"];
        check(!migrated.wallGraph() && prior.encode() == fresh,
              "Graph-free container bytes must match the retained format apart from writer metadata");
    }
}

void testFeatureComposition() {
    auto doc = decodeContainer(retained("terrain-dem-v34.sketchyup"));
    check(doc.site() && doc.site()->geographic, "Expected a geographic DEM fixture");
    const auto texture = decodeContainer(retained("material-texture-size-v33.sketchyup"));
    const auto &material = *texture.materials().begin()->second;
    createMaterial(doc, material.name, material.color, material.opacity, 0, material.textureSize);
    const auto reference = decodeContainer(retained("reference-geo-v35.sketchyup"));
    const auto &body = *reference.bodies().begin()->second;
    auto image = *body.referenceImage;
    const auto &asset = *reference.assets().at(image.asset);
    image.asset = createAsset(doc, asset.name, asset.mediaType, asset.payload);
    createReferenceImage(doc, image, body.transform);
    const auto wall = addOpenings(doc);
    const auto before = Container(encodeContainer(doc)).manifest["requiredFeatures"].toArray();
    check(before.size() == 35, "Fixture must combine every schema 36 additive feature");
    addRules(doc, wall);
    checkRoundTrip(doc, 37);
    const Container mixed(encodeContainer(doc));
    auto expected = before;
    expected.append("wall-rules-v1");
    check(mixed.manifest["requiredFeatures"] == expected, "Rule token must compose with older tokens");
    for (const auto *feature : {"geographic-site-v1", "material-texture-size-v1",
                                "terrain-dem-v1", "reference-geo-v1"}) {
        auto broken = mixed;
        removeFeature(broken.manifest, feature);
        rejects(std::string("mixed container missing ") + feature,
                [&] { decodeContainer(broken.encode()); });
    }
}

void testSaveMigrationAndRecovery(Document &doc, const Fixture &fixture) {
    QTemporaryDir directory;
    check(directory.isValid(), "Could not create a test directory");
    const auto rawPath = directory.filePath("rules.json");
    const auto migration = directory.filePath("migrated.sketchyup");
    const auto savePath = directory.filePath("saved.sketchyup");
    const auto raw = encodeDocument(doc);
    const auto saved = captureSave(doc);
    const auto graph = doc.wallGraph();
    writeFile(rawPath, raw);
    const auto inspected = inspectNativeFile(rawPath);
    const auto migrated = migrateNativeFile(rawPath, migration);
    check(inspected["documentVersion"] == 37 && inspected["currentDocumentVersion"] == 37 &&
              inspected["migrationNeeded"] == true && migrated["outputDocumentVersion"] == 37 &&
              migrated["sourceUnmodified"] == true && readFile(rawPath) == raw &&
              readFile(migration) == saved.bytes() && !inspectNativeFile(migration)["migrationNeeded"].toBool(),
          "Native migration must wrap schema 37 raw JSON without altering its source");

    const auto checkpoint = captureRecovery(doc);
    setWallRule(doc, fixture.door, WallFixedOffset{fixture.fixedWall, WallRuleAnchor::Start, 0, 5});
    const auto autosave = captureRecovery(doc);
    const auto draftBytes = encodeContainer(doc);
    saveSnapshot(doc, saved, savePath);
    check(readFile(savePath) == saved.bytes() && loadDocument(savePath).wallGraph() == graph &&
              doc.dirty() && doc.wallGraph() != graph,
          "A save snapshot must keep the captured rule and leave the newer revision dirty");

    QString key;
    const auto recoveryPath = directory.filePath("recovery");
    {
        RecoveryWriter writer(recoveryPath, QString::fromStdString(doc.identity()));
        key = writer.key();
        writer.write(checkpoint);
        writer.write(autosave);
    }
    const auto recovered = readRecovery(recoveryPath, key);
    check(recovered.verified && recovered.document && recovered.document->dirty() &&
              recovered.info.revision == autosave.info().revision &&
              recovered.document->wallGraph() == doc.wallGraph() &&
              encodeContainer(*recovered.document) == draftBytes,
          "Recovery must restore the latest rules, opening stations and canonical bytes");

    releaseWallRule(doc, fixture.door);
    releaseWallRule(doc, fixture.follower);
    releaseWallRule(doc, fixture.first);
    check(doc.wallGraph()->rules.empty(), "Releasing the final rule must empty the table");
    checkRoundTrip(doc, 36);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    try {
        const auto args = application.arguments();
        if (args.size() != 1 && (args.size() != 3 || args[1] != "--write-fixtures"))
            throw std::runtime_error("Usage: wall_rules_io_tests [--write-fixtures DIRECTORY]");
        Document doc;
        const auto fixture = addOpenings(doc);
        if (args.size() == 1)
            testCompatibility(doc);
        addRules(doc, fixture);
        checkRoundTrip(doc, 37);
        checkRuleRows(doc, fixture);
        if (args.size() == 3) {
            check(QDir().mkpath(args[2]), "Could not create fixture directory");
            const QDir directory(args[2]);
            writeFile(directory.filePath("wall-rules-v37.json"), encodeDocument(doc));
            writeFile(directory.filePath("wall-rules-v37.sketchyup"), encodeContainer(doc));
            return 0;
        }
        testCorruption(doc, fixture);
        testFeatureComposition();
        testSaveMigrationAndRecovery(doc, fixture);
        std::cout << "Wall rules v37 round-trip, corruption, compatibility and recovery passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
