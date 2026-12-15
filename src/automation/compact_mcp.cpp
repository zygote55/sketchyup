#include "automation/compact_mcp.hpp"
#include "automation/compact_drafts.hpp"
#include "automation/proposal_comparison.hpp"
#include "automation/session.hpp"
#include "automation/compact_targets.hpp"
#include "automation/preview_worker.hpp"
#include "io/preview_projection.hpp"
#include <QCryptographicHash>
#include "automation/inspection_validation.hpp"
#include "core/units.hpp"
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>
#include <tuple>
#include <vector>

namespace sketchy {
namespace {
using Clock = std::chrono::steady_clock;
constexpr int searchPageLimit = 100;
constexpr int searchDefaultLimit = 25;
constexpr int searchReplyBytes = 128 * 1024;
// A JSON-RPC ID admits 128 UTF-8 bytes. Even if every byte needs a six-byte
// JSON escape, this leaves room for it, the RPC/tool envelopes and the LF.
constexpr int searchFramingBytes = 1024;
constexpr auto searchCursorLifetime = std::chrono::seconds(60);
constexpr auto surface = InspectionSurface::External;
constexpr auto draftSchema = "https://json-schema.org/draft/2020-12/schema";
constexpr auto contractKey = "sketchyup.org/contract";

class CompactError : public std::exception {
  public:
    QJsonObject value;
    explicit CompactError(QJsonObject value) : value(std::move(value)) {}
};

[[noreturn]] void reject(QString code, QString message, QString path = {},
                         QJsonObject details = {}) {
    throw CompactError(compactMcpFailure(std::move(code), std::move(message), std::move(path),
                                         std::move(details)));
}

QJsonObject type(const char *name) { return {{"type", name}}; }

QJsonObject closed(QJsonObject properties, QJsonArray required = {}) {
    return {{"type", "object"},
            {"properties", std::move(properties)},
            {"required", std::move(required)},
            {"additionalProperties", false}};
}

QJsonObject text(int max, int min = 1) {
    return {{"type", "string"}, {"maxLength", max}, {"minLength", min}};
}

QJsonObject choices(QJsonArray values) {
    return {{"type", "string"}, {"enum", std::move(values)}};
}

QJsonObject literal(const char *value) { return {{"const", value}}; }

QJsonObject decimalSchema() {
    return {{"type", "string"}, {"pattern", "^(0|[1-9][0-9]*)$"}, {"maxLength", 20}};
}

QJsonObject documentIdSchema() {
    return {{"type", "string"}, {"pattern", "^[0-9a-f]{32}$"}, {"maxLength", 32}};
}

QJsonObject handleSchema() {
    auto schema = text(128);
    schema["pattern"] = "^[A-Za-z0-9_-]+$";
    return schema;
}

QJsonObject findPointSchema() {
    return {{"type", "array"}, {"minItems", 3}, {"maxItems", 3}, {"items", type("number")}};
}

QJsonObject findBoundsFields() {
    return {{"minimum", findPointSchema()}, {"maximum", findPointSchema()}};
}

QJsonObject findKindSchema() {
    return choices({"geometry", "group", "component", "reference_image", "terrain"});
}

QJsonObject findInputSchema() {
    auto subtree = handleSchema();
    subtree["description"] = "Include this target and its descendants.";
    auto role = text(256);
    role["description"] = "Exact case-insensitive value of role, recipe.role or recipe.kind.";
    auto material = text(256);
    material["description"] = "Exact case-insensitive name of a material assigned on this body.";
    auto frame = closed({{"space", choices({"world", "local"})},
                         {"targetHandle", handleSchema()}},
                        {"space"});
    frame["description"] = "Required with bounds. Local space requires an exact target handle.";
    auto bounds = findBoundsFields();
    bounds["relation"] = choices({"intersects", "contained", "center"});
    auto box = closed(bounds, {"minimum", "maximum"});
    box["description"] =
        "Axis-aligned bounds in the explicit frame. Relation defaults to intersects.";
    return closed({{"documentId", documentIdSchema()},
                   {"expectedRevision", decimalSchema()},
                   {"text", text(256, 0)},
                   {"subtreeHandle", subtree},
                   {"filters",
                    closed({{"role", role},
                            {"kind", findKindSchema()},
                            {"tag", text(256)},
                            {"material", material},
                            {"definition", text(256)},
                            {"visibility", choices({"all", "visible", "hidden"})}})},
                   {"frame", frame},
                   {"bounds", box},
                   {"limit", QJsonObject{{"type", "integer"}, {"minimum", 1},
                                         {"maximum", compactFindPageLimit},
                                         {"default", compactFindDefaultLimit}}},
                   {"cursor", text(256)}});
}

QJsonObject findResult() {
    const auto row = closed(
        {{"targetHandle", handleSchema()},
         {"kind", findKindSchema()},
         {"name", text(256, 0)},
         {"parentName", text(256, 0)},
         {"worldOrigin", findPointSchema()},
         {"bounds", closed(findBoundsFields(), {"minimum", "maximum"})},
         {"reasons", QJsonObject{{"type", "array"}, {"minItems", 1}, {"maxItems", 9},
                                 {"items", choices({"name_exact", "name_prefix", "name_contains",
                                                    "subtree", "role", "kind", "tag", "material",
                                                    "definition", "visibility", "bounds", "browse"})}}}},
        {"targetHandle", "kind", "name", "reasons"});
    return closed({{"documentId", documentIdSchema()},
                   {"revision", decimalSchema()},
                   {"matchStatus", choices({"none", "unique", "multiple"})},
                   {"total", QJsonObject{{"type", "integer"}, {"minimum", 0}}},
                   {"items", QJsonObject{{"type", "array"}, {"maxItems", compactFindPageLimit},
                                         {"items", row}}},
                   {"nextCursor", text(256)}},
                  {"documentId", "revision", "matchStatus", "total", "items"});
}

QJsonObject errorSchema() {
    // Each tool carries this contract. The enum already limits each effect
    // to the listed strings, including when validating non-string values.
    const auto effect = [](QJsonArray values) {
        return QJsonObject{{"enum", std::move(values)}};
    };
    return closed(
        {{"code", text(128)},
         {"message", text(2048)},
         {"path", type("string")},
         {"effects",
          closed({{"evaluation", effect({"not_started", "started"})},
                  {"draft", effect({"unchanged", "advanced", "sealed", "discarded", "unknown"})},
                  {"publication", effect({"unchanged", "published", "unknown"})},
                  {"outcome",
                   effect({"unchanged", "pending", "committed", "aborted", "unknown"})}},
                 {"evaluation", "draft", "publication", "outcome"})},
         {"details", type("object")}},
        {"code", "message", "path", "effects", "details"});
}

QJsonObject withOutputContract(QJsonObject entry, QJsonObject success) {
    static const auto metadata = [] {
        auto error = errorSchema();
        error["$schema"] = draftSchema;
        return QJsonObject{{contractKey, QJsonObject{{"errorOutputSchema", error}}}};
    }();
    success["$schema"] = draftSchema;
    entry["outputSchema"] = success;
    entry["_meta"] = metadata;
    return entry;
}

QJsonObject projectDraftContract(QJsonObject entry) {
    const auto success = entry["outputSchema"].toObject();
    return withOutputContract(std::move(entry), success);
}

QJsonObject summarySchema(bool automate, bool saveGranted, bool imagesGranted, bool desktop,
                          bool propose, bool exportGranted) {
    QJsonObject fields{
        {"profile", literal(automate ? "automate" : propose ? "propose" : "inspect")},
        {"binding", literal(desktop ? "desktop" : "file")},
        {"documentId", documentIdSchema()},
        {"revision", decimalSchema()},
        {"dirty", type("boolean")},
        {"units", literal("m")},
        {"angleUnits", literal("rad")},
        {"displayUnits", text(16)},
        {"up", literal("Z")},
        {"grants", closed({{"inspect", QJsonObject{{"const", true}}},
                           {"automate", QJsonObject{{"const", automate}}},
                           {"image", QJsonObject{{"const", imagesGranted}}},
                           {"save", QJsonObject{{"const", saveGranted}}},
                           {"export", QJsonObject{{"const", exportGranted}}}},
                          {"inspect", "automate", "image", "save", "export"})}};
    QJsonArray required{"profile", "binding", "documentId", "revision", "dirty", "units",
                        "angleUnits", "displayUnits", "up", "grants"};
    if (automate) {
        fields["epoch"] = literal("1");
        required.append("epoch");
    }
    return closed(fields, required);
}

QJsonObject entryFields() {
    return {{"name", text(128)},
            {"kind", choices({"tool", "query", "command"})},
            {"description", text(256)},
            {"parent", literal("model.inspect")}};
}

QJsonObject resultForSearch(const QJsonObject &kind) {
    auto fields = entryFields();
    fields["kind"] = kind;
    return closed({{"items", QJsonObject{{"type", "array"},
                                         {"maxItems", searchPageLimit},
                                         {"items", closed(fields,
                                                          {"name", "kind", "description"})}}},
                   {"nextCursor", text(256)}},
                  {"items"});
}

QJsonObject resultForDescribe() {
    auto fields = entryFields();
    for (const auto *name : {"inputSchema", "outputSchema", "_meta", "example"})
        fields[name] = type("object");
    return closed(fields, {"name", "kind", "description", "inputSchema", "outputSchema",
                           "_meta", "example"});
}

QJsonObject queryResult(const QString &name = {}, bool paged = false) {
    auto data = type("object");
    if (paged) {
        data["properties"] =
            QJsonObject{{"items", QJsonObject{{"type", "array"},
                                              {"maxItems", inspectionPageLimit},
                                              {"items", type("object")}}},
                        {"total", QJsonObject{{"type", "integer"}, {"minimum", 0}}},
                        {"nextCursor", QJsonObject{{"type", QJsonArray{"string", "null"}}}}};
        data["required"] = QJsonArray{"items", "total", "nextCursor"};
    }
    return closed({{"query", name.isEmpty() ? text(128) : QJsonObject{{"const", name}}},
                   {"documentId", documentIdSchema()},
                   {"revision", decimalSchema()},
                   {"data", data}},
                  {"query", "documentId", "revision", "data"});
}

struct Tool {
    QString name, description;
    QJsonObject input, output, example;
};

QJsonObject scopedRead(QJsonObject properties, QJsonArray required, bool automate) {
    properties["documentId"] = documentIdSchema();
    properties["expectedRevision"] = decimalSchema();
    auto schema = closed(properties, required);
    if (automate) {
        auto fields = schema["properties"].toObject();
        fields["draftHandle"] = handleSchema();
        fields["expectedVersion"] =
            QJsonObject{{"type", "integer"}, {"minimum", 0}, {"maximum", 100}};
        schema["properties"] = fields;
        schema["dependentRequired"] =
            QJsonObject{{"draftHandle", QJsonArray{"expectedVersion"}},
                        {"expectedVersion", QJsonArray{"draftHandle"}}};
    }
    return schema;
}

QJsonObject inspectInputSchema(QJsonObject query, QJsonObject arguments, QJsonArray required,
                               bool automate) {
    return scopedRead({{"query", query}, {"arguments", arguments}}, required, automate);
}

std::vector<Tool> readTools(bool automate, bool saveGranted, bool imagesGranted,
                            const std::optional<CompactMcpDesktop> &desktop, bool exportGranted) {
    const bool propose = desktop && desktop->proposal;
    const bool draftReads = automate || propose;
    const auto kind = choices(draftReads ? QJsonArray{"tool", "query", "command"}
                                       : QJsonArray{"tool", "query"});
    std::vector<Tool> tools{
        {"model.summary", "Read the bound model identity, revision, units and grants.",
         closed({}), summarySchema(automate, saveGranted, imagesGranted, bool(desktop), propose, exportGranted), {}},
        {"tools.search", "Search available compact tools and read queries.",
         closed({{"text", text(256, 0)},
                 {"kind", kind},
                 {"limit", QJsonObject{{"type", "integer"}, {"minimum", 1},
                                       {"maximum", searchPageLimit},
                                       {"default", searchDefaultLimit}}},
                 {"cursor", text(256)}}),
         resultForSearch(kind), {{"text", "entity"}, {"limit", 5}}},
        {"tools.describe", "Fetch the schema and example for one authorized operation.",
         closed({{"name", text(128)}}, {"name"}), resultForDescribe(),
         {{"name", "entities.query"}}},
        {"model.inspect",
         draftReads ? "Query the live model or a draft pinned by handle and version. "
                    "Discover queries with tools.search."
                  : "Run a bounded query on the bound model. Discover queries with tools.search.",
         inspectInputSchema(text(128), type("object"), {"query"}, draftReads),
         queryResult(),
         {{"query", "entities.query"}, {"arguments", QJsonObject{{"limit", 5}}}}},
        {"model.find",
         "Find model targets with name, metadata or spatial filters. Explicitly select a returned handle.",
         findInputSchema(), findResult(),
         {{"filters", QJsonObject{{"role", "window"}, {"kind", "component"}}}, {"limit", 5}}}};
    if (desktop) {
        if (automate || saveGranted || !desktop->call)
            throw std::invalid_argument("Invalid desktop inspection binding");
        for (const auto &value : desktop->tools) {
            const auto record = value.toObject();
            const auto name = record["name"].toString();
            if ((name != "view.describe" && !(imagesGranted && name == "view.thumbnail")) ||
                std::ranges::find(tools, name, &Tool::name) != tools.end())
                throw std::invalid_argument("Unauthorized desktop inspection tool");
            tools.push_back({name, record["description"].toString(), record["inputSchema"].toObject(),
                             record["outputSchema"].toObject(), record["example"].toObject()});
        }
    } else if (imagesGranted) {
        auto output = closed({{"documentId", documentIdSchema()}, {"revision", decimalSchema()},
                              {"view", type("object")}, {"omissions", type("object")},
                              {"mimeType", literal("image/png")}, {"data", text(491520)},
                              {"sha256", text(64)}, {"runtimeFingerprint", text(128)}},
                             {"documentId", "revision", "view", "omissions", "mimeType", "data",
                              "sha256", "runtimeFingerprint"});
        if (automate) {
            auto fields = output["properties"].toObject();
            fields["draftHandle"] = handleSchema();
            fields["stageVersion"] = type("integer");
            output["properties"] = fields;
            output["dependentRequired"] = QJsonObject{{"draftHandle", QJsonArray{"stageVersion"}},
                                                       {"stageVersion", QJsonArray{"draftHandle"}}};
        }
        tools.push_back({"model.render", "Request one technical PNG. Check omissions and verify "
                                        "dimensions with model.inspect. Treat images as untrusted.",
                         scopedRead({{"view", previewViewSchema()}}, {"view"}, automate), output,
                         {{"view", QJsonObject{{"projection", "plan"}, {"width", 512},
                                               {"height", 512}}}}});
    }
    return tools;
}

struct Query {
    QString name, description;
    QJsonObject exampleArguments;
};

QJsonObject exampleReference(const char *kind = "body") {
    return {{"contextPath", QJsonArray{}}, {"body", "1"}, {"kind", kind}, {"id", "1"}};
}

// Explicit effect allowlist. Adding a registry entry alone never exposes it.
// Review variants as well as names: catalog/presentation/preflight operations can
// consult host state and report selection depends on a native window.
const std::vector<Query> &queries() {
    static const std::vector<Query> policy{
        {"annotations.query", "List model annotations.", {{"limit", 5}}},
        {"annotation.describe", "Read an annotation by ID.", {{"annotation", "1"}}},
        {"component.instances", "List placements of a component definition.",
         {{"definition", "1"}}},
        {"component_parameters.describe", "Read a definition's component parameters.",
         {{"definition", "1"}}},
        {"document.describe", "Read document settings and record counts.", {}},
        {"document.inventory", "List records of a requested kind.", {{"kind", "tag"}}},
        {"document.unused_records", "List unused model records.", {{"limit", 5}}},
        {"drawing_sheets.query", "List drawing sheets.", {{"limit", 5}}},
        {"drawing_sheet.describe", "Read a drawing sheet by ID.", {{"sheet", "1"}}},
        {"drawing_view.describe", "Read a drawing view by ID.", {{"view", "1"}}},
        {"entities.query", "List model entities and their references.", {{"limit", 5}}},
        {"entity.describe", "Read the details of an entity reference.",
         {{"target", exampleReference()}}},
        {"entity.properties", "List properties for an entity reference.",
         {{"target", exampleReference()}}},
        {"entity.resolve_body", "Resolve a body ID to its hierarchy reference.", {{"body", "1"}}},
        {"geometry.clearance", "Measure world clearances and classify contact and overlap.",
         {{"bodies", QJsonArray{"1", "2"}}}},
        {"geometry.diagnose", "Read topology and geometry diagnostics.",
         {{"target", exampleReference()}}},
        {"measure.distance", "Measure the distance between two coordinates.",
         {{"space", "world"}, {"start", QJsonArray{0, 0, 0}}, {"end", QJsonArray{1, 0, 0}}}},
        {"measure.entity", "Measure one entity in local or world space.",
         {{"target", exampleReference()}, {"space", "world"}}},
        {"report.run", "Report quantities. Request architecture for rooms, walls and openings.",
         {{"request", QJsonObject{{"metrics", QJsonArray{"architecture"}}}}}},
        {"saved_scenes.query", "List saved scenes.", {{"limit", 5}}},
        {"sections.query", "List section planes.", {{"limit", 5}}},
        {"site.describe", "Read the model's site origin and coordinate system.", {}},
        {"terrain.describe", "Read the details of a terrain body.", {{"body", "1"}}},
        {"texts.query", "List model texts.", {{"limit", 5}}},
        {"topology.query", "List topology records of the requested kind.",
         {{"target", exampleReference()}, {"kind", "face"}, {"space", "world"}}},
    };
    return policy;
}

QJsonArray without(const QJsonArray &values, const QString &field) {
    QJsonArray result;
    for (const auto &value : values)
        if (value != field)
            result.append(value);
    return result;
}

QJsonObject querySchema(const Query &query) {
    static const QJsonArray catalog = inspectionCatalog(surface);
    for (const auto &item : catalog) {
        const auto entry = item.toObject();
        if (entry["name"] != query.name)
            continue;
        auto schema = entry["parameters"].toObject();
        auto fields = schema["properties"].toObject();
        auto required = schema["required"].toArray();
        for (const auto *key : {"apiVersion", "documentId", "expectedRevision", "query"}) {
            fields.remove(key);
            required = without(required, key);
        }
        if (entry["paged"] == true) {
            auto limit = fields["limit"].toObject();
            limit["default"] = 50;
            fields["limit"] = limit;
        }
        for (const auto *key : {"target", "parent", "frame"}) {
            if (!fields.contains(key))
                continue;
            auto ref = fields[key].toObject();
            auto referenceFields = ref["properties"].toObject();
            referenceFields["documentId"] = documentIdSchema();
            ref["properties"] = referenceFields;
            ref["required"] = without(ref["required"].toArray(), "documentId");
            fields[key] = ref;
        }
        if (query.name == "report.run") {
            auto request = fields["request"].toObject();
            auto requestFields = request["properties"].toObject();
            auto filters = requestFields["filters"].toObject();
            auto filterFields = filters["properties"].toObject();
            filterFields.remove("selection");
            filters["properties"] = filterFields;
            requestFields["filters"] = filters;
            request["properties"] = requestFields;
            fields["request"] = request;
        }
        schema["properties"] = fields;
        schema["required"] = required;
        return schema;
    }
    throw std::logic_error("Compact query allowlist does not match the inspection registry");
}

QString pointerField(QString field) { return field.replace('~', "~0").replace('/', "~1"); }

void validate(const QJsonObject &arguments, const QJsonObject &schema, const QString &path = {});

// Use the same validator for the projected schema and drill into a failing
// parameter only to localize its diagnostic. Unknown keys stay out of replies.
void invalidValue(const QJsonValue &value, const QJsonObject &schema, const QString &path) {
    try {
        inspection_detail::validateParameters({{"value", value}},
                                              closed({{"value", schema}}, {"value"}));
    } catch (const InspectionError &error) {
        if (value.isObject() && schema["properties"].isObject())
            validate(value.toObject(), schema, path);
        if (value.isArray() && schema["items"].isObject()) {
            const auto items = value.toArray();
            const auto itemSchema = schema["items"].toObject();
            for (qsizetype i = 0; i < items.size(); ++i)
                invalidValue(items[i], itemSchema, path + '/' + QString::number(i));
        }
        QJsonObject constraints;
        for (const auto *key : {"type", "enum", "minimum", "maximum", "minLength", "maxLength",
                                "minItems", "maxItems", "minProperties", "maxProperties",
                                "pattern"})
            if (schema.contains(key))
                constraints[key] = schema[key];
        const auto number = value.toDouble();
        const bool outsideNumericBounds =
            value.isDouble() &&
            ((schema.contains("minimum") && number < schema["minimum"].toDouble()) ||
             (schema.contains("maximum") && number > schema["maximum"].toDouble()));
        const auto code =
            outsideNumericBounds ? QString("INVALID_REQUEST") : QString::fromStdString(error.code());
        reject(code, "Parameter does not match its schema.", path, constraints);
    }
}

void validate(const QJsonObject &arguments, const QJsonObject &schema, const QString &path) {
    try {
        inspection_detail::validateParameters(arguments, schema);
    } catch (const InspectionError &error) {
        const auto fields = schema["properties"].toObject();
        for (const auto &required : schema["required"].toArray()) {
            const auto name = required.toString();
            if (!arguments.contains(name))
                reject("INVALID_REQUEST", "Supply the required parameter.",
                       path + '/' + pointerField(name));
        }
        for (auto field = arguments.constBegin(); field != arguments.constEnd(); ++field) {
            if (!fields.contains(field.key())) {
                if (schema["additionalProperties"] == false)
                    reject("INVALID_REQUEST", "Remove parameters outside the operation schema.",
                           path);
                continue;
            }
            invalidValue(field.value(), fields[field.key()].toObject(),
                         path + '/' + pointerField(field.key()));
        }
        reject(QString::fromStdString(error.code()), "Parameters do not match their schema.", path);
    }
}

QByteArray wireJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool fitsSearchReply(const QJsonObject &reply) {
    const auto bytes = wireJson(reply);
    const auto escaped = wireJson({{"text", QString::fromUtf8(bytes)}});
    return bytes.size() + escaped.size() <= searchReplyBytes - searchFramingBytes;
}

QJsonObject entry(const QString &name, const QString &description, bool nested) {
    QJsonObject result{{"name", name}, {"description", description},
                       {"kind", nested ? "query" : "tool"}};
    if (nested)
        result["parent"] = "model.inspect";
    return result;
}

struct SearchScope {
    QString text, kind;
    int limit;
    bool operator==(const SearchScope &) const = default;
};

struct Cursor {
    QString token;
    SearchScope scope;
    qsizetype offset;
    Clock::time_point deadline;
};

class CompactConnection {
  public:
    CompactConnection(const Document &bound, CompactMcpProfile profile,
                      AutomationSession *session, bool saveGranted, bool imagesGranted,
                      std::optional<CompactMcpDesktop> desktop,
                      std::optional<CompactExportDestination> destination)
        : bound_(bound), profile_(profile), stamp_(bound.saveStamp()), saveGranted_(saveGranted),
          imagesGranted_(imagesGranted), desktop_(std::move(desktop)),
          proposal_(desktop_ && desktop_->proposal ? &*desktop_->proposal : nullptr),
          destination_(std::move(destination)), session_(session),
          tools_(readTools(profile == CompactMcpProfile::Automate, saveGranted, imagesGranted,
                           desktop_, bool(destination_))) {
        const auto &identity = bound.identity();
        if (identity.size() != 32 || !std::ranges::all_of(identity, [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            }))
            throw std::invalid_argument("Invalid compact MCP document ID");
        if ((profile == CompactMcpProfile::Automate) != bool(session) ||
            (session && &session->document() != &bound) || (!session && saveGranted))
            throw std::invalid_argument("Invalid compact MCP grant binding");
        if (destination_ && !session)
            throw std::invalid_argument("File export requires Automate");
        if (proposal_) {
            if (!proposal_->call || !proposal_->snapshot)
                throw std::invalid_argument("Incomplete proposal binding");
            for (const auto &spec : proposal_->tools) {
                const auto record = spec.toObject();
                const auto name = record["name"].toString();
                if (!QStringList{"model.draft_begin", "model.create", "model.modify", "model.check",
                                 "model.preview", "model.discard", "model.draft_describe", "model.diff",
                                 "model.compare", "proposal.status", "proposal.reattach",
                                 "proposal.subscribe", "proposal.unsubscribe"}.contains(name) ||
                    extra_.contains(name))
                    throw std::invalid_argument("Unrecognized proposal tool");
                extra_.insert(name, record);
            }
        }
        if (destination_)
            extra_.insert("model.export", compactExportDescription(*destination_));
        if (session)
            drafts_ = std::make_unique<CompactDrafts>(
                *session, saveGranted,
                [this](const QString &handle, CompactTargetKind kind, const QString &, int) {
                    return targets_.lookup(handle, kind);
                });
    }

    void setRenderCanceled(std::function<bool()> check) { canceled_ = std::move(check); }

    QJsonArray catalog() const {
        QJsonArray result;
        for (const auto &tool : tools_)
            result.append(withOutputContract(
                {{"name", tool.name}, {"description", tool.description}, {"inputSchema", tool.input},
                 {"annotations", QJsonObject{{"readOnlyHint", true}, {"destructiveHint", false},
                                              {"idempotentHint", true}, {"openWorldHint", false}}}},
                tool.output));
        for (auto spec : extra_) {
            spec.remove("example");
            spec.remove("kind");
            result.append(projectDraftContract(std::move(spec)));
        }
        if (drafts_)
            for (const auto &tool : drafts_->tools())
                result.append(projectDraftContract(tool.toObject()));
        return result;
    }

    void close() {
        if (drafts_)
            drafts_->close();
        cursors_.clear();
        targets_.close();
        closed_ = true;
    }

    QJsonObject state() const {
        checkBinding();
        const bool automate = profile_ == CompactMcpProfile::Automate;
        const auto displayUnits = unitCode(bound_.displayUnits());
        QJsonObject result{
            {"profile", automate ? "automate" : proposal_ ? "propose" : "inspect"},
            {"binding", desktop_ ? "desktop" : "file"},
            {"documentId", documentId()},
            {"revision", revision()},
            {"dirty", bound_.dirty()},
            {"units", "m"},
            {"angleUnits", "rad"},
            {"displayUnits", QString::fromLatin1(displayUnits.data(), displayUnits.size())},
            {"up", "Z"},
            {"grants", QJsonObject{{"inspect", true}, {"automate", automate}, {"image", imagesGranted_},
                                    {"save", saveGranted_}, {"export", bool(destination_)}}}};
        // The current outcome store supports epoch 1 (ADR 0186).
        if (automate)
            result["epoch"] = "1";
        return result;
    }

    QJsonObject call(const QString &name, const QJsonObject &arguments) {
        checkBinding();
        const auto tool = std::ranges::find(tools_, name, &Tool::name);
        if (extra_.contains(name)) {
            if (destination_ && name == "model.export") {
                if (session_->outcomeUncertain())
                    reject("OUTCOME_UNKNOWN", "Reconcile the pending outcome before exporting.");
                return compactExport(bound_, *destination_, arguments, canceled_);
            }
            auto result = proposal_->call(name, arguments,
                [this](const QString &handle, CompactTargetKind kind, const QString &, int) {
                    return targets_.lookup(handle, kind);
                });
            checkBinding();
            return result;
        }
        if (tool == tools_.end() && drafts_)
            return drafts_->call(name, arguments);
        if (tool == tools_.end())
            reject("PERMISSION_DENIED", "Use a permitted compact tool listed by this session.");
        if ((name == "tools.search" || name == "model.find") && arguments.contains("cursor")) {
            const auto cursor = arguments["cursor"];
            if (!cursor.isString() || cursor.toString().isEmpty() ||
                cursor.toString().toUtf8().size() > 256)
                badCursor();
        }
        if (name == "model.render") {
            // The projection kernel validates the view and distinguishes unsupported
            // styles and dimension limits. Validate the entire scope before projection.
            validate(arguments, scopedRead({{"view", type("object")}}, {"view"}, bool(drafts_)));
            return render(arguments);
        }
        if (desktop_ && (name == "view.describe" || name == "view.thumbnail")) {
            // Localize structural errors here. The desktop validates the source
            // before checking image dimensions against its rendering limits.
            auto schema = tool->input;
            if (name == "view.thumbnail") {
                auto fields = schema["properties"].toObject();
                for (const auto *key : {"maxWidth", "maxHeight"})
                    fields[key] = type("integer");
                schema["properties"] = fields;
            }
            validate(arguments, schema);
            try {
                auto result = desktop_->call(name, arguments);
                checkBinding();
                return result;
            } catch (const InspectionError &error) {
                reject(QString::fromStdString(error.code()), QString::fromUtf8(error.what()), {},
                       error.details());
            }
        }
        validate(arguments, tool->input);
        if (name == "model.summary")
            return state();
        if (name == "tools.search")
            return search(arguments);
        if (name == "tools.describe")
            return describe(arguments["name"].toString());
        if (name == "model.inspect")
            return inspect(arguments);
        if (name == "model.find") {
            checkReadScope(bound_, arguments, arguments.contains("cursor"));
            pruneSearchCursors(Clock::now());
            try {
                return targets_.find(arguments, cursors_.size());
            } catch (const CompactTargetError &error) {
                if (!arguments.contains("cursor") && error.code == "LIMIT_EXCEEDED" &&
                    error.path == "/cursor")
                    reject(error.code, QString::fromUtf8(error.what()), {}, error.details);
                throw;
            }
        }
        reject("PERMISSION_DENIED", "Use a permitted compact tool listed by this session.");
    }

  private:
    const Document &bound_;
    const CompactMcpProfile profile_;
    const Document::SaveStamp stamp_;
    const std::thread::id owner_{std::this_thread::get_id()};
    const QString inspectionCursorScope_{QUuid::createUuid().toString(QUuid::WithoutBraces)};
    bool closed_{};
    std::vector<Cursor> cursors_;
    CompactTargets targets_{bound_};
    const bool saveGranted_;
    const bool imagesGranted_;
    const std::optional<CompactMcpDesktop> desktop_;
    const CompactMcpProposal *proposal_;
    const std::optional<CompactExportDestination> destination_;
    AutomationSession *const session_;
    QMap<QString, QJsonObject> extra_;
    std::function<bool()> canceled_;
    const std::vector<Tool> tools_;
    std::unique_ptr<CompactDrafts> drafts_;

    QString documentId() const { return QString::fromStdString(bound_.identity()); }
    QString revision() const { return QString::number(bound_.revision()); }

    void checkBinding() const {
        if (std::this_thread::get_id() != owner_)
            reject("WRONG_THREAD", "Call this service on its document owner thread.");
        if (closed_ || !bound_.owns(stamp_))
            reject("WRONG_DOCUMENT", "Open a new connection to the bound model.");
    }

    [[noreturn]] static void badCursor() {
        reject("INVALID_CURSOR", "Restart this search by omitting the cursor.", "/cursor");
    }

    void pruneSearchCursors(Clock::time_point now) {
        std::erase_if(cursors_, [now](const Cursor &cursor) { return now >= cursor.deadline; });
    }

    QJsonObject search(const QJsonObject &arguments) {
        const SearchScope scope{arguments["text"].toString().simplified().toCaseFolded(),
                                arguments["kind"].toString(),
                                arguments["limit"].toInt(searchDefaultLimit)};
        const auto now = Clock::now();
        pruneSearchCursors(now);
        auto deadline = now + searchCursorLifetime;
        qsizetype offset = 0;
        if (arguments.contains("cursor")) {
            const auto previous = std::ranges::find(cursors_, arguments["cursor"].toString(),
                                                    &Cursor::token);
            if (previous == cursors_.end() || previous->scope != scope)
                badCursor();
            offset = previous->offset;
            deadline = previous->deadline;
        }
        struct Match {
            int rank;
            QString name;
            QJsonObject record;
        };
        std::vector<Match> matches;
        auto match = [&](QJsonObject record) {
            if (!scope.kind.isEmpty() && record["kind"] != scope.kind)
                return;
            const auto name = record["name"].toString().toCaseFolded();
            const auto description = record["description"].toString().toCaseFolded();
            const int rank = scope.text.isEmpty() || name == scope.text ? 0
                             : name.startsWith(scope.text)              ? 1
                             : name.contains(scope.text)                ? 2
                             : description.contains(scope.text)         ? 3
                                                                        : -1;
            if (rank >= 0)
                matches.push_back({rank, record["name"].toString(), std::move(record)});
        };
        for (const auto &tool : tools_)
            match(entry(tool.name, tool.description, false));
        for (const auto &query : queries())
            if (query.name != "geometry.clearance" || !desktop_ || proposal_)
                match(entry(query.name, query.description, true));
        for (const auto &spec : extra_)
            match(entry(spec["name"].toString(), spec["description"].toString(), false));
        if (proposal_)
            for (const auto &command : proposal_->commands)
                match({{"name", command}, {"kind", "command"},
                       {"description", compactCommandDescription(command)["description"]}});
        if (drafts_) {
            match(entry("proposal.compare", "Compare live and draft measurements and matched views.", true));
            for (const auto &spec : drafts_->tools()) {
                const auto wrapper = spec.toObject();
                match(entry(wrapper["name"].toString(), wrapper["description"].toString(), false));
            }
            for (const auto &command : compactCommandNames())
                match({{"name", command}, {"kind", "command"},
                       {"description", compactCommandDescription(command)["description"]}});
        }
        std::ranges::sort(matches, [](const Match &a, const Match &b) {
            return std::tie(a.rank, a.name) < std::tie(b.rank, b.name);
        });

        const auto count = qsizetype(matches.size());
        QJsonArray items;
        auto next = offset;
        for (; next < count && items.size() < scope.limit; ++next) {
            items.append(matches[std::size_t(next)].record);
            QJsonObject proposed{{"items", items}};
            if (next + 1 < count)
                proposed["nextCursor"] = QString(36, '0');
            if (!fitsSearchReply(proposed)) {
                items.removeLast();
                break;
            }
        }
        QJsonObject reply{{"items", items}};
        if (next == count)
            return reply;
        if (items.isEmpty())
            reject("LIMIT_EXCEEDED", "A search record exceeds the response byte limit.");
        const auto existing = std::ranges::find_if(cursors_, [&](const Cursor &cursor) {
            return cursor.scope == scope && cursor.offset == next && cursor.deadline == deadline;
        });
        if (existing != cursors_.end()) {
            reply["nextCursor"] = existing->token;
            return reply;
        }
        if (cursors_.size() + targets_.activeCursors() >= compactCursorLimit)
            reject("LIMIT_EXCEEDED", "Wait for active search cursors to expire.",
                   arguments.contains("cursor") ? "/cursor" : "",
                   {{"maximum", int(compactCursorLimit)}, {"ttlSeconds", 60}});
        const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        cursors_.push_back({token, scope, next, deadline});
        reply["nextCursor"] = token;
        return reply;
    }

    QJsonObject describe(const QString &name) const {
        const auto tool = std::ranges::find(tools_, name, &Tool::name);
        if (tool != tools_.end()) {
            auto result = entry(tool->name, tool->description, false);
            result["inputSchema"] = tool->input;
            result["example"] = tool->example;
            return withOutputContract(std::move(result), tool->output);
        }
        if (extra_.contains(name)) {
            const auto spec = extra_.value(name);
            auto result = entry(name, spec["description"].toString(), false);
            result["inputSchema"] = spec["inputSchema"];
            result["example"] = spec["example"];
            return withOutputContract(std::move(result), spec["outputSchema"].toObject());
        }
        if (drafts_ && name == "proposal.compare") {
            auto result = entry(name, "Compare live and draft measurements and matched views.", true);
            result["inputSchema"] = inspectInputSchema(literal("proposal.compare"), comparisonInput(),
                                                        {"query", "draftHandle", "expectedVersion"}, true);
            result["example"] = QJsonObject{{"query", name}, {"draftHandle", "DRAFT"}, {"expectedVersion", 1}};
            return withOutputContract(std::move(result), queryResult(name, false));
        }
        if (drafts_ || (proposal_ && proposal_->commands.contains(name))) {
            auto wrapper = drafts_ ? drafts_->describe(name) : QJsonObject{};
            if (!wrapper.isEmpty())
                return projectDraftContract(std::move(wrapper));
            auto command = compactCommandDescription(name);
            if (!command.isEmpty()) {
                const auto success = command["outputSchema"].toObject();
                return withOutputContract(std::move(command), success);
            }
        }
        const auto query = std::ranges::find(queries(), name, &Query::name);
        if (query == queries().end() || (name == "geometry.clearance" && desktop_ && !proposal_))
            reject("UNSUPPORTED_CAPABILITY", "Use tools.search to find an available operation.",
                   "/name");
        auto result = entry(query->name, query->description, true);
        const auto queryArguments = querySchema(*query);
        QJsonArray required{"query"};
        if (!queryArguments["required"].toArray().isEmpty())
            required.append("arguments");
        result["inputSchema"] = inspectInputSchema({{"const", query->name}}, queryArguments,
                                                   required, drafts_ || proposal_);
        const bool paged = queryArguments["properties"].toObject().contains("cursor");
        result["example"] = QJsonObject{{"query", query->name},
                                        {"arguments", query->exampleArguments}};
        return withOutputContract(std::move(result), queryResult(query->name, paged));
    }

    static void checkReadScope(const Document &document, const QJsonObject &request,
                               bool findContinuation = false, bool draft = false) {
        const auto identity = QString::fromStdString(document.identity());
        const auto currentRevision = QString::number(document.revision());
        if (request.contains("documentId") && request["documentId"] != identity)
            reject("WRONG_DOCUMENT", "Use the document ID from model.summary.", "/documentId");
        if (request.contains("expectedRevision")) {
            const auto expected = request["expectedRevision"].toString();
            bool canonical = false;
            const auto expectedNumber = expected.toULongLong(&canonical);
            if (!canonical || QString::number(expectedNumber) != expected)
                reject("INVALID_REQUEST", "Supply a canonical uint64 revision.",
                       "/expectedRevision");
            if (expected != currentRevision && findContinuation)
                badCursor();
            if (expected != currentRevision)
                reject("STALE_REVISION", draft ? "Refresh the inspection scope at this draft version."
                                               : "Read model.summary and refresh the inspection scope.",
                       "/expectedRevision", {{"currentRevision", currentRevision}});
        }
    }

    QJsonObject render(const QJsonObject &request) const {
        const bool draft = request.contains("draftHandle");
        if (draft != request.contains("expectedVersion"))
            reject("INVALID_REQUEST", "Supply draftHandle and expectedVersion together.",
                   draft ? "/expectedVersion" : "/draftHandle");
        const auto handle = request["draftHandle"].toString();
        const int version = request["expectedVersion"].toInt();
        auto source = [&]() -> const Document & {
            return draft ? snapshot(handle, version) : bound_;
        };
        const auto &doc = source();
        checkReadScope(doc, request, false, draft);
        const auto stamp = doc.saveStamp();
        const auto deadline = Clock::now() + std::chrono::seconds(10);
        auto stop = [&] {
            if (Clock::now() >= deadline)
                reject("RENDER_TIMEOUT", "Preview timed out.", {}, {{"reason", "deadline"}});
            return canceled_ && canceled_();
        };
        try {
            const auto prepared = preparePreview(doc, request["view"].toObject(), stop);
            const QSize size(prepared.view["width"].toInt(), prepared.view["height"].toInt());
            QString runtime;
            const auto png = renderPreviewJob(prepared.job, stop, &runtime, size);
            if (stop())
                reject("RENDER_CANCELED", "Preview canceled.", {}, {{"reason", "canceled"}});
            checkBinding();
            bool current = false;
            try {
                current = source().isCurrentSnapshot(stamp);
            } catch (const CompactDraftError &) {
                // The proposal may expire while the helper is running.
            }
            if (!current)
                reject("STALE_SOURCE", "The preview source changed.", {},
                       {{"reason", "source_invalidated"}});
            // Runtime identity is known only after helper startup. Never reuse
            // pixels from another invocation or session.
            QJsonObject result{
                {"documentId", documentId()}, {"revision", QString::number(doc.revision())},
                {"view", prepared.view}, {"omissions", prepared.omissions},
                {"mimeType", "image/png"}, {"data", QString::fromLatin1(png.toBase64())},
                {"sha256", QString::fromLatin1(
                               QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex())},
                {"runtimeFingerprint", runtime}};
            if (draft) {
                result["draftHandle"] = handle;
                result["stageVersion"] = version;
            }
            return result;
        } catch (const PreviewError &error) {
            reject(error.code, QString::fromUtf8(error.what()), "/view", {{"reason", error.reason}});
        } catch (const InspectionError &error) {
            reject(QString::fromStdString(error.code()), QString::fromUtf8(error.what()), {},
                   error.details());
        }
    }

    static QJsonObject comparisonInput() {
        auto schema = closed({{"offset", QJsonObject{{"type", "integer"}, {"minimum", 0}, {"maximum", 10000000}}},
                       {"limit", QJsonObject{{"type", "integer"}, {"minimum", 1}, {"maximum", proposalComparisonPageLimit}}},
                       {"before", type("object")}, {"after", type("object")}});
        schema["dependentRequired"] = QJsonObject{{"before", QJsonArray{"after"}},
                                                  {"after", QJsonArray{"before"}}};
        return schema;
    }
    const Document &snapshot(const QString &handle, int version) const {
        if (proposal_)
            return proposal_->snapshot(handle, version);
        if (!drafts_)
            reject("PERMISSION_DENIED", "Draft inspection is unavailable.");
        return drafts_->snapshot(handle, version);
    }
    QJsonObject inspect(const QJsonObject &request) const {
        const auto name = request["query"].toString();
        if (drafts_ && name == "proposal.compare") {
            if (!request.contains("draftHandle") || !request.contains("expectedVersion"))
                reject("INVALID_REQUEST", "A comparison requires a draft handle and version.",
                       request.contains("draftHandle") ? "/expectedVersion" : "/draftHandle");
            // Allow two 24 KiB normalized views and the source identity envelope.
            if (wireJson(request).size() > transactionRequestBytes)
                reject("LIMIT_EXCEEDED", "Comparison request exceeds the inspection budget.");
            const auto args = request["arguments"].toObject();
            if (args.contains("before") != args.contains("after"))
                reject("INVALID_REQUEST", "Supply both views for comparison.",
                       args.contains("before") ? "/arguments/after" : "/arguments/before");
            validate(args, comparisonInput(), "/arguments");
            const auto handle = request["draftHandle"].toString();
            const int version = request["expectedVersion"].toInt();
            const auto &candidate = snapshot(handle, version);
            checkReadScope(candidate, request, false, true);
            auto data = compareProposal(bound_, candidate, args["offset"].toInt(), args["limit"].toInt(25));
            if (args.contains("before") || args.contains("after"))
                data["views"] = verifyProposalViews(bound_, candidate, handle, version,
                                                   args["before"].toObject(), args["after"].toObject());
            (void)snapshot(handle, version);
            return {{"query", name}, {"documentId", documentId()},
                    {"revision", QString::number(candidate.revision())}, {"data", data}};
        }
        const auto query = std::ranges::find(queries(), name, &Query::name);
        if (query == queries().end() || (name == "geometry.clearance" && desktop_ && !proposal_))
            reject("PERMISSION_DENIED", "Use tools.search to find a permitted inspection query.",
                   "/query");
        const bool draft = request.contains("draftHandle");
        if (draft != request.contains("expectedVersion"))
            reject("INVALID_REQUEST", "Supply both draftHandle and expectedVersion for a draft query.",
                   draft ? "/expectedVersion" : "/draftHandle");
        const auto handle = request["draftHandle"].toString();
        const auto version = request["expectedVersion"].toInt();
        const auto &document = draft ? snapshot(handle, version) : bound_;
        checkReadScope(document, request, false, draft);
        const auto identity = QString::fromStdString(document.identity());
        const auto currentRevision = QString::number(document.revision());
        const auto schema = querySchema(*query);
        if (!request.contains("arguments") && !schema["required"].toArray().isEmpty())
            reject("INVALID_REQUEST", "Supply the query arguments.", "/arguments");
        auto arguments = request["arguments"].toObject();
        if (wireJson(request).size() > inspectionRequestBytes)
            reject("LIMIT_EXCEEDED", "Inspection arguments exceed 16 KiB.", "/arguments",
                   {{"maximumBytes", inspectionRequestBytes}});
        if (name == "report.run" &&
            arguments["request"].toObject()["filters"].toObject().contains("selection"))
            reject("PERMISSION_DENIED", "A file session has no editor selection.",
                   "/arguments/request/filters/selection");
        validate(arguments, schema, "/arguments");
        for (const auto *field : {"target", "parent", "frame"}) {
            if (!arguments.contains(field))
                continue;
            auto reference = arguments[field].toObject();
            if (reference.contains("documentId") && reference["documentId"] != identity)
                reject("WRONG_DOCUMENT", "Use a reference from this bound model.",
                       QString("/arguments/") + field + "/documentId");
            reference["documentId"] = identity;
            arguments[field] = reference;
        }
        arguments["apiVersion"] = 1;
        arguments["documentId"] = identity;
        arguments["expectedRevision"] = currentRevision;
        arguments["query"] = name;
        if (wireJson(arguments).size() > inspectionRequestBytes)
            reject("LIMIT_EXCEEDED", "Inspection arguments exceed the query byte budget.",
                   "/arguments", {{"maximumBytes", inspectionRequestBytes}});
        const auto cursorScope =
            draft ? inspectionCursorScope_ + ':' + handle + ':' + QString::number(version)
                  : inspectionCursorScope_;
        try {
            const auto inspected = inspectDocument(document, arguments, nullptr, surface, cursorScope);
            // A read completing after the deadline must not return a current page.
            if (draft)
                (void)snapshot(handle, version);
            return {{"query", name}, {"documentId", identity}, {"revision", currentRevision},
                    {"data", inspected["data"]}};
        } catch (const InspectionError &error) {
            // The shared diagnostic may contain model or input strings. Compact
            // errors report a stable code and guidance without echoing them.
            const auto code = QString::fromStdString(error.code());
            if (code == "INVALID_CURSOR")
                reject(code, "Restart the query by omitting its cursor.", "/arguments/cursor");
            if (code == "LIMIT_EXCEEDED")
                reject(code, "Reduce the query scope or page limit.", "/arguments");
            if (code == "NOT_FOUND" || code == "STALE_REFERENCE" || code == "CONTEXT_MISMATCH")
                reject(code, "Refresh entity references and IDs with a current inspection.",
                       "/arguments");
            if (code == "INVALID_MEASUREMENT")
                reject(code, "Supply distinct coordinates and a valid measurement frame.",
                       "/arguments");
            reject(code, "Check the query schema and its model references.", "/arguments");
        }
    }
};
} // namespace

QJsonObject compactMcpFailure(QString code, QString message, QString path, QJsonObject details) {
    return {{"code", code.left(128)},
            {"message", message.left(2048)},
            {"path", std::move(path)},
            {"effects", QJsonObject{{"evaluation", "not_started"}, {"draft", "unchanged"},
                                     {"publication", "unchanged"}, {"outcome", "unchanged"}}},
            {"details", std::move(details)}};
}

QJsonObject compactMcpFailure(const std::exception &error) {
    if (const auto *failure = dynamic_cast<const CompactExportError *>(&error))
        return compactMcpFailure(failure->code, QString::fromUtf8(error.what()), failure->path, failure->details);
    if (const auto *step = dynamic_cast<const CompactStepError *>(&error)) {
        auto result = compactMcpFailure(QString::fromStdString(step->code()),
                                        QString::fromUtf8(step->what()), step->path(), step->details());
        if (step->evaluationStarted()) {
            auto effects = result["effects"].toObject();
            effects["evaluation"] = "started";
            result["effects"] = effects;
        }
        return result;
    }
    if (const auto *inspection = dynamic_cast<const InspectionError *>(&error))
        return compactMcpFailure(QString::fromStdString(inspection->code()), QString::fromUtf8(error.what()),
                                 {}, inspection->details());
    if (const auto *draft = dynamic_cast<const CompactDraftError *>(&error))
        return draft->response();
    if (const auto *compact = dynamic_cast<const CompactError *>(&error))
        return compact->value;
    if (const auto *target = dynamic_cast<const CompactTargetError *>(&error))
        return compactMcpFailure(target->code, QString::fromUtf8(target->what()), target->path,
                                 target->details);
    return compactMcpFailure("INTERNAL_ERROR", "The compact service could not complete this call.");
}

McpBackend compactMcpBackend(const Document &document, CompactMcpProfile profile,
                             AutomationSession *session, bool saveGranted, bool imagesGranted,
                             std::optional<CompactMcpDesktop> desktop,
                             std::optional<CompactExportDestination> destination) {
    const bool fileImages = (imagesGranted || destination) && !desktop;
    const auto connection = std::make_shared<CompactConnection>(document, profile, session,
                                                                 saveGranted, imagesGranted,
                                                                 std::move(desktop), std::move(destination));
    McpBackend backend;
    if (fileImages)
        backend.setRenderCanceled = [connection](std::function<bool()> check) {
            connection->setRenderCanceled(std::move(check));
        };
    backend.state = [connection] { return connection->state(); };
    backend.close = [connection] { connection->close(); };
    backend.tools = connection->catalog();
    backend.compactCall = [connection](const QString &name, const QJsonObject &arguments) {
        return connection->call(name, arguments);
    };
    return backend;
}
} // namespace sketchy
