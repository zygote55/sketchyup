#include "core/assets.hpp"
#include "core/groups.hpp"
#include "core/materials.hpp"
#include "core/reference_images.hpp"
#include "core/terrain.hpp"
#include "core/wall_commands.hpp"
#include "io/document_io.hpp"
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
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sketchy;
namespace {
void check(bool value, const std::string &message) {
    if (!value)
        throw std::runtime_error(message);
}

template <class F> void rejects(const std::string &test, F operation) {
    try {
        operation();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("Accepted malformed " + test);
}

QByteArray json(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Could not read " + path.toStdString());
    const auto bytes = file.readAll();
    check(file.error() == QFileDevice::NoError, "Could not read all of " + path.toStdString());
    return bytes;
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

struct ContainerParts {
    QByteArray header, tail;
    QJsonObject manifest, root;

    explicit ContainerParts(const QByteArray &bytes) {
        check(bytes.size() >= 16 && bytes.startsWith(QByteArray("SKUPDOC\0", 8)) &&
                  qFromLittleEndian<quint32>(bytes.constData() + 8) == 2,
              "Expected SKUPDOC container version 2");
        header = bytes.left(16);
        const auto manifestSize = qFromLittleEndian<quint32>(bytes.constData() + 12);
        manifest = QJsonDocument::fromJson(bytes.mid(16, manifestSize)).object();
        const auto document = manifest["chunks"].toArray().first().toObject();
        const auto payload = bytes.mid(16 + manifestSize);
        const auto size = document["bytes"].toString().toLongLong();
        check(document["kind"] == "document" && document["offset"] == "0" && size > 0 &&
                  size <= payload.size() && document["sha256"] == digest(payload.left(size)),
              "The first chunk is a checksummed document at offset zero");
        root = QJsonDocument::fromJson(payload.left(size)).object();
        check(!root.isEmpty(), "Document chunk contains a JSON root");
        tail = payload.mid(size);
    }

    // Keep asset and terrain bytes intact and refresh offsets and the document checksum.
    // Semantic corruption tests must reach the reader after integrity checks succeed.
    QByteArray encode() const {
        auto metadata = manifest;
        auto chunks = metadata["chunks"].toArray();
        auto document = chunks[0].toObject();
        const auto oldSize = document["bytes"].toString().toLongLong();
        const auto payload = json(root);
        document["bytes"] = QString::number(payload.size());
        document["sha256"] = digest(payload);
        chunks[0] = document;
        for (qsizetype i = 1; i < chunks.size(); ++i) {
            auto chunk = chunks[i].toObject();
            chunk["offset"] = QString::number(chunk["offset"].toString().toLongLong() +
                                              payload.size() - oldSize);
            chunks[i] = chunk;
        }
        metadata["chunks"] = chunks;
        const auto encoded = json(metadata);
        auto prefix = header;
        qToLittleEndian<quint32>(encoded.size(), prefix.data() + 12);
        return prefix + encoded + payload + tail;
    }
};

template <class F> void changeObject(QJsonObject &parent, const QString &key, F change) {
    auto object = parent[key].toObject();
    change(object);
    parent[key] = object;
}

template <class F> void changeArray(QJsonObject &parent, const QString &key, F change) {
    auto array = parent[key].toArray();
    change(array);
    parent[key] = array;
}

template <class F>
void changeRecord(QJsonObject &parent, const QString &table, const QString &field, Id id, F change) {
    changeArray(parent, table, [&](QJsonArray &array) {
        for (qsizetype i = 0; i < array.size(); ++i) {
            auto row = array[i].toObject();
            if (row[field] == QString::number(id)) {
                change(row);
                array[i] = row;
                return;
            }
        }
        throw std::runtime_error("Test record missing from " + table.toStdString());
    });
}

void removeFeature(QJsonObject &manifest, const QString &feature) {
    changeArray(manifest, "requiredFeatures", [&](QJsonArray &features) {
        for (qsizetype i = 0; i < features.size(); ++i)
            if (features[i] == feature) {
                features.removeAt(i);
                return;
            }
        throw std::runtime_error("Test feature missing from manifest");
    });
}

struct MixedGraph {
    Document document;
    test::WallOpeningFixture components;
    Id host{}, carrier{}, stem{}, corner{};
};

MixedGraph makeMixedGraph() {
    MixedGraph fixture;
    auto &doc = fixture.document;
    fixture.components = test::createWallOpeningFixture(doc);
    fixture.host = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
    setWallOpening(doc, fixture.components.door,
                   {fixture.host, WallSide::Left, WallOpeningKind::Door, 2, 0, 1.2, 2.1});
    setWallOpening(doc, fixture.components.window,
                   {fixture.host, WallSide::Right, WallOpeningKind::Window, 6, 1, 1, 1.2});

    fixture.carrier = createWall(doc, WallPointNode{0, 10}, WallPointNode{8, 10}, .25,
                                 WallJustification::Left);
    fixture.corner = createWall(doc, doc.wallGraph()->walls.at(fixture.carrier).end,
                                WallPointNode{8, 15}, .2, WallJustification::Right);
    fixture.stem = createWall(doc, WallTeeNode{fixture.carrier, 3}, WallPointNode{3, 15}, .2);
    const auto finish = createMaterial(doc, "Wall finish", {.35f, .5f, .7f});
    assignMaterial(doc, fixture.host, std::nullopt, finish);
    return fixture;
}

void checkNumericOrder(const QJsonArray &rows) {
    qulonglong previous{};
    for (const auto &value : rows) {
        const auto id = value.toObject()["id"].toString();
        bool ok{};
        const auto number = id.toULongLong(&ok);
        check(ok && id == QString::number(number) && number > previous,
              "Graph table IDs are canonical and sorted numerically");
        previous = number;
    }
}

void checkRoundTrip(const Document &doc) {
    const auto raw = encodeDocument(doc);
    const auto bytes = encodeContainer(doc);
    const ContainerParts parts(bytes);
    const auto rawRoot = QJsonDocument::fromJson(raw).object();
    const auto graph = rawRoot["wallGraph"].toObject();
    check(rawRoot["version"] == 36 && parts.root["version"] == 36 &&
              parts.root["wallGraph"] == graph &&
              parts.manifest["chunks"].toArray().first().toObject()["encoding"] == "json-v36" &&
              parts.manifest["epoch"] == "1" && parts.manifest["units"] == "m" &&
              parts.manifest["up"] == "Z",
          "Graph content selects the v36 raw and SKUPDOC wire formats");
    check(parts.manifest["allocatorFloors"].toObject()["nextWallNodeId"] == graph["nextNodeId"] &&
              graph["nextNodeId"] == QString::number(doc.nextWallNodeId()),
          "Graph allocator floor is explicit and agrees with the manifest");
    for (const auto *table : {"nodes", "walls", "openings"})
        checkNumericOrder(graph[table].toArray());
    check(encodeDocument(doc) == raw && encodeContainer(doc) == bytes,
          "Repeated raw and container encoding is deterministic");
    for (const auto &reopened : {decodeDocument(raw), decodeContainer(bytes)}) {
        check(reopened.wallGraph() == doc.wallGraph() &&
                  reopened.nextWallNodeId() == doc.nextWallNodeId() &&
                  encodeDocument(reopened) == raw && encodeContainer(reopened) == bytes &&
                  !reopened.dirty() && !reopened.canUndo(),
              "Both readers restore graph, opening references, geometry, poses and canonical bytes");
    }
}

using JsonChange = std::function<void(QJsonObject &)>;

void testInvalidRoots(const MixedGraph &fixture) {
    const auto &doc = fixture.document;
    const ContainerParts canonical(encodeContainer(doc));
    const auto raw = QJsonDocument::fromJson(encodeDocument(doc)).object();
    const auto rejectRoot = [&](const std::string &label, const JsonChange &change) {
        auto broken = raw;
        change(broken);
        rejects(label + " raw JSON", [&] { decodeDocument(json(broken)); });
        auto container = canonical;
        change(container.root);
        const auto bytes = container.encode();
        rejects(label + " checksummed container", [&] { decodeContainer(bytes); });
    };
    const auto rejectGraph = [&](const std::string &label, const JsonChange &change) {
        rejectRoot(label, [&](QJsonObject &root) { changeObject(root, "wallGraph", change); });
    };
    const auto rejectRow = [&](const std::string &label, const QString &table, Id id,
                               const JsonChange &change) {
        rejectGraph(label, [&](QJsonObject &graph) { changeRecord(graph, table, "id", id, change); });
    };
    rejectRoot("missing graph", [](auto &root) { root.remove("wallGraph"); });
    rejectRoot("null graph", [](auto &root) { root["wallGraph"] = QJsonValue::Null; });
    for (const auto version : {26, 31, 32, 33, 34, 35, 37})
        rejectRoot("graph at version " + std::to_string(version),
                   [=](auto &root) { root["version"] = version; });
    rejectGraph("unknown graph field", [](auto &graph) { graph["future"] = true; });
    rejectGraph("zero wall height", [](auto &graph) { graph["height"] = 0; });
    rejectGraph("out-of-range elevation", [](auto &graph) { graph["elevation"] = 1e300; });
    rejectGraph("textual elevation", [](auto &graph) { graph["elevation"] = "0"; });
    rejectGraph("floor on a live node", [&](auto &graph) {
        graph["nextNodeId"] = QString::number(doc.wallGraph()->nodes.rbegin()->first);
    });
    rejectGraph("noncanonical node floor", [](auto &graph) { graph["nextNodeId"] = "000123"; });
    rejectGraph("overflowing node floor",
                [](auto &graph) { graph["nextNodeId"] = "18446744073709551616"; });
    rejectGraph("empty wall table", [](auto &graph) { graph["walls"] = QJsonArray{}; });
    for (const auto *table : {"nodes", "walls", "openings"}) {
        const std::string label(table);
        rejectGraph("missing " + label, [=](auto &graph) { graph.remove(table); });
        rejectGraph("wrong type for " + label, [=](auto &graph) { graph[table] = QJsonObject{}; });
        rejectGraph("duplicate ID in " + label, [=](auto &graph) {
            changeArray(graph, table, [](auto &rows) { rows.append(rows.first()); });
        });
    }
    for (const auto &[table, limit] :
         {std::pair{"nodes", maxWallGraphNodes}, std::pair{"walls", maxWallGraphWalls},
          std::pair{"openings", maxWallGraphOpenings}}) {
        rejectGraph(std::string("oversized ") + table, [=](auto &graph) {
            changeArray(graph, table, [&](auto &rows) {
                auto row = rows.first().toObject();
                for (auto next = rows.size(); next <= qsizetype(limit); ++next) {
                    row["id"] = QString::number(10000 + next);
                    rows.append(row);
                }
            });
        });
    }
    const auto point = doc.wallGraph()->walls.at(fixture.host).start;
    const auto tee = doc.wallGraph()->walls.at(fixture.stem).start;
    const auto &carrier = doc.wallGraph()->walls.at(fixture.carrier);
    const auto carrierEnd = carrier.end;
    rejectGraph("out-of-order numeric node IDs", [](auto &graph) {
        changeArray(graph, "nodes", [](auto &rows) {
            const auto first = rows[0].toObject();
            rows[0] = rows[1].toObject();
            rows[1] = first;
        });
    });
    rejectRow("numeric node ID", "nodes", point, [](auto &row) { row["id"] = 1; });
    rejectRow("unknown node kind", "nodes", point, [](auto &row) { row["kind"] = "arc"; });
    rejectRow("nonfinite-range point", "nodes", point, [](auto &row) { row["x"] = 1e300; });
    rejectGraph("unreferenced point with a valid ID", [&](auto &graph) {
        const auto unused = doc.nextWallNodeId();
        graph["nextNodeId"] = QString::number(unused + 1);
        changeArray(graph, "nodes", [&](auto &rows) {
            rows.append(QJsonObject{{"id", QString::number(unused)}, {"kind", "point"},
                                    {"x", 123}, {"y", 456}});
        });
    });
    rejectRow("missing tee carrier", "nodes", tee,
              [&](auto &row) { row["carrier"] = QString::number(doc.nextId()); });
    rejectRow("self-dependent tee", "nodes", tee,
              [&](auto &row) { row["carrier"] = QString::number(fixture.stem); });
    rejectRow("cyclic tee dependencies", "nodes", carrier.start, [&](auto &row) {
        row = QJsonObject{{"id", QString::number(carrier.start)}, {"kind", "tee"},
                          {"carrier", QString::number(fixture.stem)}, {"station", 2}};
    });
    rejectRow("tee station at trimmed end", "nodes", tee, [](auto &row) { row["station"] = 0; });
    rejectRow("missing endpoint", "walls", fixture.host,
              [&](auto &row) { row["start"] = QString::number(doc.nextWallNodeId()); });
    rejectRow("zero-length wall", "walls", fixture.host, [](auto &row) {
        row["end"] = row["start"].toString();
    });
    rejectRow("overused point node", "walls", fixture.stem,
              [&](auto &row) { row["end"] = QString::number(carrierEnd); });
    rejectRow("missing root body", "walls", fixture.host,
              [&](auto &row) { row["id"] = QString::number(doc.nextId()); });
    rejectRow("invalid wall justification", "walls", fixture.host,
              [](auto &row) { row["justification"] = "outside"; });
    rejectRow("negative thickness", "walls", fixture.host,
              [](auto &row) { row["thickness"] = -.2; });
    rejectRow("missing topology roles", "walls", fixture.host,
              [](auto &row) { row.remove("roles"); });
    for (const auto *kind : {"vertices", "edges", "faces"}) {
        rejectRow(std::string("permuted ") + kind + " role IDs", "walls", fixture.host,
                  [=](auto &row) {
            changeObject(row, "roles", [=](auto &roles) {
                changeObject(roles, kind, [](auto &map) {
                    const auto keys = map.keys();
                    check(keys.size() >= 2, "Expected at least two projection roles");
                    const auto first = map[keys[0]].toString();
                    map[keys[0]] = map[keys[1]].toString();
                    map[keys[1]] = first;
                });
            });
        });
    }
    rejectRow("ordinary placement substituted for door", "openings", fixture.components.door,
              [&](auto &row) { row["id"] = QString::number(fixture.components.sibling); });
    rejectRow("opening bound to missing wall", "openings", fixture.components.window,
              [&](auto &row) { row["wall"] = QString::number(doc.nextId()); });
    rejectRow("bad opening side", "openings", fixture.components.window,
              [](auto &row) { row["side"] = "top"; });
    rejectRow("bad opening kind", "openings", fixture.components.door,
              [](auto &row) { row["kind"] = "arch"; });
    rejectRow("floating door", "openings", fixture.components.door,
              [](auto &row) { row["sill"] = .1; });
    rejectRow("opening straddling cap", "openings", fixture.components.window,
              [](auto &row) { row["station"] = .1; });
    rejectRow("opening overlap", "openings", fixture.components.window,
              [](auto &row) { row["station"] = 2; });
    rejectRow("valid width out of sync with door override", "openings", fixture.components.door,
              [](auto &row) { row["width"] = 1.25; });

    rejectRow("missing floor role edge", "walls", fixture.host, [](auto &row) {
        changeObject(row, "roles", [](auto &roles) {
            changeObject(roles, "edges", [](auto &edges) {
                check(edges.contains("floor/right"), "Expected a floor span");
                edges["unrelated"] = edges.take("floor/right");
            });
        });
    });
    rejectRoot("wall with an unrelated child", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.components.sibling, [&](auto &body) {
            body["parent"] = QString::number(fixture.host);
        });
    });
    rejectRoot("wall body with a valid nonroot parent", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.host, [&](auto &body) {
            body["parent"] = QString::number(fixture.components.sibling);
        });
    });
    rejectRoot("wall body transform", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.host, [](auto &body) {
            changeArray(body, "transform", [](auto &matrix) { matrix[12] = .25; });
        });
    });
    rejectRoot("translated wall cache with otherwise intact topology", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.host, [](auto &body) {
            changeArray(body, "vertices", [](auto &rows) {
                for (qsizetype i = 0; i < rows.size(); ++i) {
                    auto vertex = rows[i].toArray();
                    vertex[1] = vertex[1].toDouble() + .25;
                    rows[i] = vertex;
                }
            });
        });
    });
    rejectRoot("missing stored wall face", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.host, [](auto &body) {
            changeArray(body, "faces", [](auto &faces) { faces.removeLast(); });
        });
    });
    auto drifted = raw;
    const auto window = fixture.components.window;
    changeRecord(drifted, "bodies", "id", window, [](auto &body) {
        changeArray(body, "transform", [](auto &matrix) {
            matrix[12] = matrix[12].toDouble() + 1e-14;
        });
    });
    auto loaded = decodeDocument(json(drifted));
    setEntityState(loaded, window, {}, true);
    const auto locked = loaded.bodies().at(window);
    createWall(loaded, WallPointNode{100, 100}, WallPointNode{102, 100}, .2);
    check(loaded.bodies().at(window) == locked, "Unrelated creation rewrote a locked window");
    rejectRoot("opening placement pose", [&](auto &root) {
        changeRecord(root, "bodies", "id", fixture.components.door, [](auto &body) {
            changeArray(body, "transform", [](auto &matrix) {
                matrix[12] = matrix[12].toDouble() + .25;
            });
        });
    });
}

void testInvalidManifests(const ContainerParts &canonical) {
    const auto rejectManifest = [&](const std::string &label, const JsonChange &change) {
        auto broken = canonical;
        change(broken.manifest);
        const auto bytes = broken.encode();
        rejects(label, [&] { decodeContainer(bytes); });
    };
    for (const auto *feature : {"wall-graph-v1", "edge-styles-v1", "hosted-components-v1"})
        rejectManifest(std::string("missing ") + feature,
                       [=](auto &manifest) { removeFeature(manifest, feature); });
    for (const auto *feature : {"wall-graph-v1", "future-wall-graph-v2", "geographic-site-v1",
                                "material-texture-size-v1", "terrain-dem-v1", "reference-geo-v1"})
        rejectManifest(std::string("extraneous ") + feature, [=](auto &manifest) {
            changeArray(manifest, "requiredFeatures", [=](auto &features) { features.append(feature); });
        });

    rejectManifest("missing wall floor", [](auto &manifest) {
        changeObject(manifest, "allocatorFloors", [](auto &floors) { floors.remove("nextWallNodeId"); });
    });
    rejectManifest("mismatched wall floor", [&](auto &manifest) {
        const auto floor = canonical.root["wallGraph"].toObject()["nextNodeId"].toString();
        changeObject(manifest, "allocatorFloors", [&](auto &floors) {
            floors["nextWallNodeId"] = QString::number(floor.toULongLong() + 1);
        });
    });
    rejectManifest("noncanonical wall floor", [](auto &manifest) {
        changeObject(manifest, "allocatorFloors", [](auto &floors) {
            floors["nextWallNodeId"] = "000012";
        });
    });
    rejectManifest("v35 chunk label on v36 data", [](auto &manifest) {
        changeRecord(manifest, "chunks", "offset", 0, [](auto &chunk) {
            chunk["encoding"] = "json-v35";
        });
    });
    auto changedPayload = canonical.encode();
    changedPayload[changedPayload.size() - 1] = ' ';
    rejects("document chunk with stale checksum", [&] { decodeContainer(changedPayload); });
}

void testAllocatorExhaustion(const Document &doc) {
    auto container = ContainerParts(encodeContainer(doc));
    const auto highest = std::numeric_limits<Id>::max();
    const auto floor = QString::number(highest);
    changeObject(container.root, "wallGraph", [&](auto &graph) { graph["nextNodeId"] = floor; });
    changeObject(container.manifest, "allocatorFloors",
                 [&](auto &floors) { floors["nextWallNodeId"] = floor; });
    const auto bytes = container.encode();
    auto exhausted = decodeContainer(bytes);
    check(exhausted.nextWallNodeId() == highest && encodeContainer(exhausted) == bytes,
          "The maximum native ID is a valid exhausted allocator floor");
    rejects("wall node allocation at an exhausted floor", [&] {
        createWall(exhausted, WallPointNode{40, 12}, WallPointNode{45, 12}, .3);
    });
    check(encodeContainer(exhausted) == bytes && !exhausted.canUndo() && !exhausted.dirty(),
          "Allocator exhaustion leaves document bytes, saved state and Undo intact");
}

void testGraphFreeUndo() {
    Document doc;
    createWall(doc, WallPointNode{0, 0}, WallPointNode{5, 0}, .2);
    const auto floor = doc.nextWallNodeId();
    doc.undo();
    const auto bytes = encodeContainer(doc);
    const ContainerParts graphless(bytes);
    check(!doc.wallGraph() && doc.nextWallNodeId() == floor && doc.canRedo() &&
              graphless.root["version"] == 26 && !graphless.root.contains("wallGraph") &&
              !graphless.manifest["requiredFeatures"].toArray().contains("wall-graph-v1") &&
              !graphless.manifest["allocatorFloors"].toObject().contains("nextWallNodeId") &&
              decodeContainer(bytes).nextWallNodeId() == 1,
          "Undo of the first wall restores graph-free encoding and keeps the live floor");
    doc.redo();
    check(doc.wallGraph() && doc.nextWallNodeId() == floor,
          "Redo restores the first graph without allocating new IDs");
}

void testGraphFreeParity() {
    for (const auto &[file, version] : {
             std::pair{"release-1.0.0-v26.sketchyup", 26},
             std::pair{"edge-styles-v31.sketchyup", 31},
             std::pair{"geographic-site-v32.sketchyup", 32},
             std::pair{"material-texture-size-v33.sketchyup", 33},
             std::pair{"terrain-dem-v34.sketchyup", 34},
             std::pair{"reference-geo-v35.sketchyup", 35}}) {
        const auto original = retained(file);
        const auto doc = decodeContainer(original);
        const ContainerParts expected(original);
        const ContainerParts current(encodeContainer(doc));
        auto baseline = expected;
        baseline.manifest["writer"] = current.manifest["writer"];
        check(!doc.wallGraph() && current.root["version"] == version &&
                  !current.root.contains("wallGraph") &&
                  !current.manifest["allocatorFloors"].toObject().contains("nextWallNodeId") &&
                  baseline.encode() == encodeContainer(doc),
              std::string("Graph-free output is byte-identical apart from writer identification for ") +
                  file);
        check(encodeDocument(decodeDocument(encodeDocument(doc))) == encodeDocument(doc),
              "Graph-free raw JSON retains its canonical encoding");
    }
    auto graphless = ContainerParts(retained("reference-geo-v35.sketchyup"));
    changeObject(graphless.manifest, "allocatorFloors",
                 [](auto &floors) { floors["nextWallNodeId"] = "1"; });
    const auto broken = graphless.encode();
    rejects("v35 container with a wall floor", [&] { decodeContainer(broken); });
}

void addReference(Document &doc, const Document &reference) {
    const auto &body = *reference.bodies().begin()->second;
    auto image = *body.referenceImage;
    const auto &asset = *reference.assets().at(image.asset);
    image.asset = createAsset(doc, asset.name, asset.mediaType, asset.payload);
    createReferenceImage(doc, image, body.transform);
}

void testFeatureMatrix() {
    const auto geographic = decodeContainer(retained("geographic-site-v32.sketchyup"));
    const auto terrain = decodeContainer(retained("terrain-dem-v34.sketchyup"));
    const auto reference = decodeContainer(retained("reference-geo-v35.sketchyup"));
    const auto texture = decodeContainer(retained("material-texture-size-v33.sketchyup"));
    const auto &material = *texture.materials().begin()->second;
    const ContainerParts baseline(retained("edge-styles-v31.sketchyup"));
    const QStringList additions{"geographic-site-v1", "material-texture-size-v1", "terrain-dem-v1",
                                "reference-geo-v1"};
    const auto baseFeatures = baseline.manifest["requiredFeatures"].toArray();
    for (unsigned mask = 0; mask < 16; ++mask) {
        auto doc = mask & 4 ? terrain.readSnapshot() : Document{};
        if ((mask & 4) && !(mask & 1))
            setSiteGeographic(doc, std::nullopt);
        if (!(mask & 4) && (mask & 1))
            setSiteOrigin(doc, *geographic.site());
        if (mask & 2)
            createMaterial(doc, material.name, material.color, material.opacity, 0,
                           material.textureSize);
        if (mask & 8)
            addReference(doc, reference);
        createWall(doc, WallPointNode{1000, 1000}, WallPointNode{1006, 1000}, .25,
                   WallJustification::Right, 3.25, .5);

        checkRoundTrip(doc);
        const ContainerParts encoded(encodeContainer(doc));
        auto features = encoded.manifest["requiredFeatures"].toArray();
        QJsonArray expected = baseFeatures;
        for (qsizetype i = 0; i < additions.size(); ++i)
            if (mask & (1u << i))
                expected.append(additions[i]);
        expected.append("wall-graph-v1");
        check(features == expected, "Exact required feature matrix for mask " + std::to_string(mask));
        for (qsizetype i = 0; i < additions.size(); ++i) {
            if (!(mask & (1u << i)))
                continue;
            auto missing = encoded;
            removeFeature(missing.manifest, additions[i]);
            const auto bytes = missing.encode();
            rejects("mixed graph missing token " + additions[i].toStdString(),
                    [&] { decodeContainer(bytes); });
        }
    }
}

void testSaveAndRecovery(MixedGraph &fixture) {
    auto &doc = fixture.document;
    const auto originalGraph = *doc.wallGraph();
    QTemporaryDir directory;
    check(directory.isValid(), "Could not create test directory");
    const auto path = directory.filePath("mixed.sketchyup");
    const auto recoveryDir = directory.filePath("recovery");
    const auto save = captureSave(doc);
    const auto checkpoint = captureRecovery(doc);
    const auto extra = createWall(doc, WallPointNode{40, 12}, WallPointNode{45, 12}, .3);
    const auto grownGraph = *doc.wallGraph();
    check(grownGraph.nextNodeId == originalGraph.nextNodeId + 2 && grownGraph.walls.contains(extra),
          "Adding a wall allocates two fresh nodes");
    doc.undo();
    auto undone = originalGraph;
    undone.nextNodeId = grownGraph.nextNodeId;
    check(doc.wallGraph() == undone && doc.nextWallNodeId() == grownGraph.nextNodeId,
          "Undo restores the previous graph and retains the allocator high-water mark");
    doc.redo();
    check(doc.wallGraph() == grownGraph, "Redo restores the new wall with the same IDs");
    doc.undo();
    const auto autosave = captureRecovery(doc);
    const auto autosaveBytes = encodeContainer(doc);
    saveSnapshot(doc, save, path);
    const auto reopened = loadDocument(path);
    check(doc.dirty() && readFile(path) == save.bytes() && reopened.wallGraph() == originalGraph &&
              !reopened.dirty() && !reopened.canUndo(),
          "Saving the captured revision leaves the newer graph dirty and reopens the captured graph");

    const auto history = doc.history();
    check(history.position && !history.entries.at(history.position - 1).saved,
          "History marked an older allocator floor as saved");
    auto fromDisk = loadDocument(path);
    check(fromDisk.history().baseSaved, "Reopened base should be saved");
    createWall(fromDisk, WallPointNode{40, 12}, WallPointNode{45, 12}, .3);
    fromDisk.undo();
    check(fromDisk.dirty() && !fromDisk.history().baseSaved, "Undo lost the dirty allocator floor");
    fromDisk.markSaved();
    check(!fromDisk.dirty() && fromDisk.history().baseSaved, "Freshly saved floor should match");

    QString key;
    {
        RecoveryWriter writer(recoveryDir, QString::fromStdString(doc.identity()));
        key = writer.key();
        writer.write(checkpoint);
        writer.write(autosave);
    }
    auto recovered = readRecovery(recoveryDir, key);
    check(recovered.verified && recovered.document && recovered.document->dirty() &&
              recovered.info.revision == autosave.info().revision &&
              recovered.document->wallGraph() == undone &&
              recovered.document->nextWallNodeId() == grownGraph.nextNodeId &&
              encodeContainer(*recovered.document) == autosaveBytes,
          "Recovery replays the latest autosave with mixed openings and the retained node floor");
    auto &draft = *recovered.document;
    const auto next = createWall(draft, WallPointNode{40, 12}, WallPointNode{45, 12}, .3);
    check(draft.wallGraph()->walls.at(next).start == grownGraph.nextNodeId,
          "The next allocation after recovery skips previously issued node IDs");
}

void writeFixtures(const QString &path, const Document &graph) {
    check(QDir().mkpath(path), "Could not create fixture directory");
    const QDir directory(path);
    const auto write = [&](const QString &name, const QByteArray &bytes) {
        QFile file(directory.filePath(name));
        check(file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size() &&
                  file.flush(),
              "Could not write " + file.fileName().toStdString());
    };
    write("wall-graph-v36.sketchyup", encodeContainer(graph));
    write("wall-graph-v36.json", encodeDocument(graph));
    for (const auto *name : {"release-1.0.0-v26.sketchyup", "reference-geo-v35.sketchyup",
                            "raw-topology-v3.json"})
        write(name, retained(name));
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    try {
        const auto arguments = application.arguments();
        if (arguments.size() != 1 &&
            (arguments.size() != 3 || arguments[1] != "--write-fixtures"))
            throw std::runtime_error("Usage: wall_graph_io_tests [--write-fixtures DIRECTORY]");
        auto fixture = makeMixedGraph();
        check(fixture.document.wallGraph()->openings.size() == 2 &&
                  fixture.document.wallGraph()->walls.size() == 4,
              "Fixture must exercise a native door, window, L and tee");
        checkRoundTrip(fixture.document);
        if (arguments.size() == 3) {
            writeFixtures(arguments[2], fixture.document);
            return 0;
        }
        testInvalidRoots(fixture);
        testInvalidManifests(ContainerParts(encodeContainer(fixture.document)));
        testAllocatorExhaustion(fixture.document);
        testGraphFreeUndo();
        testGraphFreeParity();
        testFeatureMatrix();
        testSaveAndRecovery(fixture);
        std::cout << "Wall graph v36 round-trip, validation, compatibility and recovery passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
