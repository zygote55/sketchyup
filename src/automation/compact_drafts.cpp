#include "automation/compact_drafts.hpp"
#include "automation/compact_mcp.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/session.hpp"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <thread>
#include <tuple>
#include <vector>

namespace sketchy {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto epoch = "1";
constexpr int defaultTtlSeconds = 60;

QJsonObject type(const char *value) { return {{"type", value}}; }
QJsonObject literal(const char *value) { return {{"const", value}}; }
QJsonObject text(int maximum, const char *pattern = nullptr) {
    auto schema = type("string");
    schema["maxLength"] = maximum;
    if (pattern)
        // Every registry pattern requires at least one character.
        schema["pattern"] = pattern;
    else
        schema["minLength"] = 1;
    return schema;
}
QJsonObject integer(int minimum, int maximum) {
    return {{"type", "integer"}, {"minimum", minimum}, {"maximum", maximum}};
}
QJsonObject closed(QJsonObject properties, QJsonArray required = {}) {
    return {{"type", "object"}, {"properties", properties}, {"required", required},
            {"additionalProperties", false}};
}
QJsonObject either(QJsonArray alternatives) {
    return {{"type", "object"}, {"oneOf", alternatives}};
}
struct Tool {
    QString name, description;
    QJsonObject input, output, example;
    bool readOnly{}, destructive{}, idempotent{true};
};

const std::vector<Tool> &registry() {
    static const auto tools = [] {
        const auto revision = text(20, "^(0|[1-9][0-9]*)$");
        const auto positive = text(20, "^[1-9][0-9]*$");
        const auto document = text(32, "^[0-9a-f]{32}$");
        const auto hash = text(64, "^[0-9a-f]{64}$");
        const auto token = text(128, "^[A-Za-z0-9_-]+$");
        const auto version = integer(0, 100);
        const auto expires = integer(0, 300000);
        auto ttl = integer(1, 300);
        ttl["default"] = defaultTtlSeconds;
        const auto history = closed({{"label", text(512)}, {"taskId", text(128)},
                                     {"request", QJsonObject{{"type", "string"}, {"maxLength", 4096}}},
                                     {"assistant", type("boolean")}});
        const auto stepInput =
            QJsonObject{{"type", "object"}, {"properties", QJsonObject{{"command", text(128)}}},
                        {"required", QJsonArray{"command"}}};
        const auto steps = QJsonObject{
            {"type", "array"}, {"minItems", 1}, {"maxItems", 100},
            {"items", closed({{"stepId", text(64, "^[A-Za-z0-9_-]+$")}, {"input", stepInput}},
                             {"stepId", "input"})}};
        const auto appendInput =
            closed({{"draftHandle", token}, {"expectedVersion", version}, {"operationId", token},
                    {"steps", steps}},
                   {"draftHandle", "expectedVersion", "operationId", "steps"});
        const auto appendOutput =
            closed({{"status", literal("draft")}, {"draftHandle", token}, {"stageVersion", version},
                    {"operationId", token}, {"currentVersion", version}, {"replayed", type("boolean")}},
                   {"status", "draftHandle", "operationId", "stageVersion", "currentVersion",
                    "replayed"});
        const QJsonObject scope{{"documentId", document}, {"epoch", positive}, {"requestId", positive}};
        auto identity = scope;
        identity["payloadHash"] = hash;
        const QJsonArray identityKeys{"documentId", "epoch", "requestId", "payloadHash"};
        const auto durableInput = closed(identity, identityKeys);
        // Factor the shared identity out of the variants. Keep each state closed
        // so an aborted or pending intent cannot look like a successful commit.
        auto fields = identity;
        fields["baseRevision"] = revision;
        fields["status"] = type("string");
        fields["result"] = type("object");
        auto required = identityKeys;
        required.append("baseRevision");
        required.append("status");
        auto known = closed(fields, required);
        const QJsonObject evidence{
            {"type", "object"},
            {"properties", QJsonObject{{"revision", revision},
                                       {"created", QJsonObject{{"type", "array"}, {"items", positive}}}}},
            {"required", QJsonArray{"revision", "created"}}};
        const auto terminal = [](const char *status, const QJsonObject &result) {
            return QJsonObject{
                {"properties", QJsonObject{{"status", literal(status)}, {"result", result}}},
                {"required", QJsonArray{"result"}}};
        };
        known["oneOf"] = QJsonArray{
            QJsonObject{{"properties", QJsonObject{{"status", literal("pending")}, {"result", false}}}},
            terminal("committed", evidence),
            terminal("aborted", closed({{"reason", text(128)}}, {"reason"}))};
        auto unknownFields = scope;
        unknownFields["status"] = literal("unknown");
        unknownFields["reconciliationRequired"] = QJsonObject{{"const", true}};
        const auto unknown = closed(unknownFields, {"documentId", "epoch", "requestId", "status",
                                                   "reconciliationRequired"});
        const auto durableOutput = either({known, unknown});
        const auto draftInput = closed({{"draftHandle", token}}, {"draftHandle"});
        const auto revisionInput =
            closed({{"documentId", document}, {"expectedRevision", revision}},
                   {"documentId", "expectedRevision"});
        QJsonObject preview = identity;
        preview["status"] = literal("sealed");
        preview["draftHandle"] = token;
        preview["stageVersion"] = version;
        preview["baseRevision"] = revision;
        preview["expiresInMs"] = expires;
        auto previewKeys = identityKeys;
        for (const auto *field : {"status", "draftHandle", "stageVersion", "baseRevision",
                                  "expiresInMs"})
            previewKeys.append(field);

        const QString exampleDocument(32, 'a');
        const QJsonObject revisionExample{{"documentId", exampleDocument}, {"expectedRevision", "0"}};
        const QJsonObject pairExample{{"documentId", exampleDocument}, {"epoch", epoch},
                                      {"requestId", "1"}, {"payloadHash", QString(64, 'b')}};
        const QJsonObject draftExample{{"draftHandle", "d_example"}};
        const auto stepExample = [&](QJsonObject input) {
            return QJsonObject{{"draftHandle", "d_example"}, {"expectedVersion", 0},
                               {"operationId", "example"},
                               {"steps", QJsonArray{QJsonObject{{"stepId", "step"},
                                                                 {"input", input}}}}};
        };
        const QJsonObject target{{"targetHandle", "t_example"}};
        return std::vector<Tool>{
            {"model.draft_begin", "Start a private draft at the current model revision.",
             closed({{"documentId", document}, {"expectedRevision", revision}, {"ttlSeconds", ttl},
                     {"history", history}},
                    {"documentId", "expectedRevision"}),
             closed({{"status", literal("draft")}, {"draftHandle", token}, {"stageVersion", version},
                     {"baseRevision", revision}, {"expiresInMs", expires}},
                    {"status", "draftHandle", "stageVersion", "baseRevision", "expiresInMs"}),
             revisionExample, false, false, false},
            {"model.create", "Append authorized creation steps and optional checks to a draft.",
             appendInput, appendOutput,
             stepExample({{"command", "geometry.face"},
                          {"loops", QJsonArray{QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{1, 0, 0},
                                                        QJsonArray{1, 1, 0}, QJsonArray{0, 1, 0}}}}})},
            {"model.modify", "Append authorized modification steps and optional checks to a draft.",
             appendInput, appendOutput,
             stepExample({{"command", "assembly.window.resize"}, {"body", target}, {"width", 1.4},
                          {"scope", "instance"}})},
            {"model.check", "Append postconditions evaluated against the final private model.",
             appendInput, appendOutput,
             stepExample({{"command", "assert.measurement"}, {"body", target}, {"space", "world"},
                          {"metric", "dimensions"}, {"expected", QJsonArray{1.4, 1, 0.2}},
                          {"tolerance", .001}})},
            {"model.preview", "Seal a prepared draft and return its durable publication identity.",
             closed({{"draftHandle", token}, {"expectedVersion", version}},
                    {"draftHandle", "expectedVersion"}),
             closed(preview, previewKeys), {{"draftHandle", "d_example"}, {"expectedVersion", 1}}},
            {"model.discard", "Discard an owned draft or cancel an identified pending publication.",
             either({draftInput, durableInput}),
             either({closed({{"draftHandle", token}, {"status", literal("discarded")}},
                            {"draftHandle", "status"}),
                     known, unknown}),
             draftExample, false, true},
            {"model.commit", "Publish an identified sealed draft once.",
             durableInput, durableOutput, pairExample, false, true},
            {"model.status", "Observe the outcome for one durable publication identity.",
             durableInput, durableOutput, pairExample, true},
            {"model.reconcile", "Resolve uncertainty for one verified publication identity.",
             durableInput, durableOutput, pairExample, false, true},
            {"model.save", "Save the current revision to the authorized native destination.",
             revisionInput,
             closed({{"status", literal("saved")}, {"documentId", document}, {"revision", revision},
                     {"dirty", type("boolean")}, {"sha256", hash}},
                    {"status", "documentId", "revision", "dirty", "sha256"}),
             revisionExample, false, true}};
    }();
    return tools;
}

QByteArray wire(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

[[noreturn]] void reject(QString code, QString message, QString path = {},
                         QJsonObject details = {}, bool evaluated = false,
                         bool outcomeUncertain = false, bool publicationUncertain = false,
                         bool draftUncertain = false) {
    auto reply = compactMcpFailure(std::move(code), std::move(message), path.left(1024),
                                   wire(details).size() <= 4096 ? details : QJsonObject{});
    auto effects = reply["effects"].toObject();
    if (evaluated)
        effects["evaluation"] = "started";
    if (outcomeUncertain)
        effects["outcome"] = "unknown";
    if (publicationUncertain)
        effects["publication"] = "unknown";
    if (draftUncertain)
        effects["draft"] = "unknown";
    reply["effects"] = effects;
    throw CompactDraftError(std::move(reply));
}

void validate(const QJsonObject &arguments, const QJsonObject &schema) {
    try {
        inspection_detail::validateWithPaths(arguments, schema);
    } catch (const InspectionError &error) {
        const auto message = QString::fromUtf8(error.what());
        const auto at = message.indexOf(" at /");
        auto path = at < 0 ? QString{} : message.mid(at + 4).section(" (", 0, 0);
        // Registry errors contain only schema paths. Do not forward raw diagnostics.
        if (path.contains(QChar::LineFeed) || path.contains(QChar::CarriageReturn))
            path.clear();
        // Numeric wrapper fields are top-level version and TTL values. An invalid
        // value is a request error, while byte and step budgets keep LIMIT_EXCEEDED.
        const auto numeric = path.startsWith('/') && arguments.value(path.mid(1)).isDouble();
        reject(numeric ? QStringLiteral("INVALID_REQUEST") : QString::fromStdString(error.code()),
               "Parameters do not match the tool schema.", path);
    }
}

QString identifier(const QJsonObject &arguments, const char *key) {
    const auto value = arguments[key].toString();
    const auto path = '/' + QString(key);
    bool valid = false;
    const auto number = value.toULongLong(&valid);
    if (!valid || QString::number(number) != value)
        reject("INVALID_REQUEST", "Supply a canonical uint64 decimal string.", path);
    return value;
}

QString opaqueToken(const QJsonObject &arguments, const char *key) {
    static const QRegularExpression syntax("\\A[A-Za-z0-9_-]{1,128}\\z");
    const auto value = arguments[key].toString();
    if (!syntax.match(value).hasMatch())
        reject("INVALID_REQUEST", "Supply an ASCII token matching the tool schema.", '/' + QString(key));
    return value;
}

QJsonObject projected(const QJsonObject &source, std::initializer_list<const char *> names) {
    QJsonObject result;
    for (const auto *name : names)
        if (source.contains(name))
            result[name] = source[name];
    return result;
}

QJsonObject catalogEntry(const Tool &tool) {
    return {{"name", tool.name}, {"description", tool.description}, {"inputSchema", tool.input},
            {"outputSchema", tool.output}};
}

struct Replay {
    QByteArray digest;
    qsizetype start{}, end{};
    int stageVersion{};
};

struct TargetKey {
    qsizetype stepIndex{};
    QString handle;
    CompactTargetKind kind{};
    bool operator<(const TargetKey &other) const {
        return std::tie(stepIndex, handle, kind) < std::tie(other.stepIndex, other.handle, other.kind);
    }
};

struct Target {
    CompactDraftTarget resolve;
    QString path;
};

struct Draft {
    QString transactionId, baseRevision;
    Document::SaveStamp base;
    Clock::time_point deadline;
    int version{};
    QJsonArray steps;
    std::map<QString, Replay> replays;
    std::map<TargetKey, Target> targets;
    QJsonObject pair;
    bool terminal{};
};

bool isAppend(const QString &name) {
    return name == "model.create" || name == "model.modify" || name == "model.check";
}

QJsonObject appendReceipt(const QString &handle, const QString &operation, int version, int current,
                          bool replayed) {
    return {{"status", "draft"}, {"draftHandle", handle}, {"operationId", operation},
            {"stageVersion", version}, {"currentVersion", current}, {"replayed", replayed}};
}

QJsonArray stepRange(const QJsonArray &steps, qsizetype from, qsizetype end) {
    QJsonArray range;
    for (auto index = from; index < end; ++index)
        range.append(steps[index]);
    return range;
}

QByteArray appendDigest(const QString &name, int version, const CompactStepBatch &batch) {
    return QCryptographicHash::hash(
        wire({{"wrapper", name}, {"expectedVersion", version},
              {"steps", stepRange(batch.steps, batch.incomingOffset, batch.steps.size())}}),
        QCryptographicHash::Sha256);
}

[[noreturn]] void preserveBackendFailure(const std::exception &error, const QString &operation,
                                         const Draft *draft = nullptr) {
    if (const auto *compact = dynamic_cast<const CompactDraftError *>(&error))
        throw *compact;
    if (const auto *step = dynamic_cast<const CompactStepError *>(&error)) {
        auto details = step->details();
        if (draft)
            details["currentVersion"] = draft->version;
        reject(QString::fromStdString(step->code()), QString::fromUtf8(step->what()), step->path(),
               details, step->evaluationStarted());
    }

    const auto failure = automationFailure(error);
    const auto code = failure["code"].toString();
    if (code == "REQUEST_CONFLICT" || code == "STALE_STAGE_VERSION") {
        const auto field = code == "STALE_STAGE_VERSION" ? "/expectedVersion"
                           : isAppend(operation)       ? "/operationId"
                                                        : "/payloadHash";
        reject(code, code == "STALE_STAGE_VERSION" ? "Use the current draft version."
                                                   : "The identity is already bound to another payload.",
               field, draft && code == "STALE_STAGE_VERSION"
                          ? QJsonObject{{"currentVersion", draft->version}}
                          : QJsonObject{});
    }
    // v1 text may contain paths or raw model metadata. Use scoped messages here.
    if (code == "OUTCOME_UNKNOWN" ||
        (operation == "model.reconcile" && (code == "IO_FAILURE" || code == "CORRUPT_OUTCOMES"))) {
        const auto seal = operation == "model.preview";
        const auto publish = operation == "model.commit" || operation == "model.reconcile";
        const auto cancel = operation == "model.discard";
        reject(code, "The durable state is uncertain. Use the original publication identity or "
                     "trusted recovery.",
               {}, {}, false, true, publish, seal || cancel);
    }
    if (code == "SAVE_OUTCOME_UNKNOWN")
        reject(code, "Reopen and inspect the bound save destination before continuing.");
    if (code == "FILE_CHANGED")
        reject(code, "The bound save destination changed outside this session.");
    if (code == "STAGE_UNAVAILABLE")
        reject("TRANSACTION_EXPIRED", "The private draft has expired or is unavailable.", "/draftHandle");
    if (code == "LIMIT_EXCEEDED" || code == "STAGE_LIMIT" || code == "OUTCOME_LIMIT")
        reject(code, "The operation exceeds its staging, size or outcome capacity.");
    if (code == "PERMISSION_DENIED")
        reject(code, "The current connection does not authorize this effect.");
    if (code == "EMPTY_TRANSACTION" || code == "SEALED_TRANSACTION" ||
        code == "TRANSACTION_EXPIRED" || code == "STALE_REVISION" || code == "INVALID_REQUEST")
        reject(code, "The request could not be applied to the current model or draft.");
    if (code == "INVALID_OPERATION" || code.isEmpty()) {
        const auto compact = compactMcpFailure(error);
        if (compact["code"] != "INTERNAL_ERROR")
            throw CompactDraftError(compact);
    }
    reject(code.isEmpty() ? "INTERNAL_ERROR" : code,
           "The compact service could not complete this operation.");
}
} // namespace

struct CompactDrafts::State {
    AutomationSession &session;
    bool saveGranted;
    CompactDraftTargetLookup lookup;
    const Document::SaveStamp binding;
    const std::thread::id owner = std::this_thread::get_id();
    std::map<QString, Draft> drafts;
    bool closed{}, active{};

    State(AutomationSession &session, bool saveGranted, CompactDraftTargetLookup lookup)
        : session(session), saveGranted(saveGranted), lookup(std::move(lookup)),
          binding(session.document().saveStamp()) {}

    const Document &document() const { return session.document(); }
    QString documentId() const { return QString::fromStdString(document().identity()); }

    void checkBinding() const {
        if (std::this_thread::get_id() != owner)
            reject("WRONG_THREAD", "Call this service on its document owner thread.");
        if (closed || !document().owns(binding))
            reject("WRONG_DOCUMENT", "Open a new connection to the bound model.");
    }

    bool isCurrent(const Draft &draft) const {
        return document().isCurrentSnapshot(draft.base) &&
               QString::number(document().revision()) == draft.baseRevision;
    }

    void checkDocument(const QJsonObject &arguments) const {
        if (arguments["documentId"] != documentId())
            reject("WRONG_DOCUMENT", "Use the document ID from model.summary.", "/documentId");
    }

    QJsonObject request(const QString &operation, QJsonObject fields = {}) const {
        fields["apiVersion"] = 1;
        fields["documentId"] = documentId();
        fields["operation"] = operation;
        return fields;
    }

    Draft &get(const QString &handle, bool allowTerminal = false) {
        return const_cast<Draft &>(std::as_const(*this).get(handle, allowTerminal));
    }

    const Draft &get(const QString &handle, bool allowTerminal = false) const {
        auto found = drafts.find(handle);
        if (found == drafts.end())
            reject("INVALID_HANDLE", "Use a draft handle issued to this connection.", "/draftHandle");
        auto &draft = found->second;
        if (Clock::now() >= draft.deadline)
            reject("TRANSACTION_EXPIRED", "The private draft has expired.", "/draftHandle");
        if (!isCurrent(draft) && !(allowTerminal && !draft.pair.isEmpty()))
            reject("STALE_REVISION", "The model changed after this draft began.", "/draftHandle");
        if (draft.terminal && !allowTerminal)
            reject("INVALID_HANDLE", "The draft has reached a terminal outcome.", "/draftHandle");
        return draft;
    }

    QJsonObject begin(const QJsonObject &arguments) {
        checkDocument(arguments);
        const auto revision = identifier(arguments, "expectedRevision");
        if (revision != QString::number(document().revision()))
            reject("STALE_REVISION", "Begin requires the current revision.", "/expectedRevision");
        if (arguments["history"].toObject()["assistant"] == true)
            reject("PERMISSION_DENIED", "Only the assistant host may supply assistant history.",
                   "/history/assistant");
        const auto base = document().saveStamp();
        const auto before = Clock::now();
        QString handle;
        do {
            handle = "d_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        } while (drafts.contains(handle));

        const auto reply = session.execute(request(
            "transaction.begin", projected(arguments, {"expectedRevision", "ttlSeconds", "history"})));
        std::erase_if(drafts, [&](const auto &entry) {
            return entry.second.terminal || before >= entry.second.deadline ||
                   !isCurrent(entry.second);
        });
        const auto deadline = before + std::chrono::seconds(arguments["ttlSeconds"].toInt(defaultTtlSeconds));
        Draft draft;
        draft.transactionId = reply["transactionId"].toString();
        draft.baseRevision = revision;
        draft.base = base;
        draft.deadline = deadline;
        drafts.emplace(handle, std::move(draft));
        auto result = projected(reply, {"status", "baseRevision", "stageVersion", "expiresInMs"});
        result["draftHandle"] = handle;
        return result;
    }

    static QString targetFailureCode(const std::exception &error) {
        if (const auto *typed = dynamic_cast<const InspectionError *>(&error))
            return QString::fromStdString(typed->code());
        if (const auto *compact = dynamic_cast<const CompactDraftError *>(&error))
            return compact->response()["code"].toString();
        return compactMcpFailure(error)["code"].toString();
    }

    [[noreturn]] static void rejectTarget(const std::exception &error, const QString &path) {
        auto code = targetFailureCode(error);
        if (code == "CONTEXT_MISMATCH")
            code = "INVALID_HANDLE";
        if (code == "PERMISSION_DENIED")
            reject(code, "This target is outside the current grant.", path);
        if (code == "INVALID_HANDLE" || code == "INVALID_STEP_REFERENCE" || code == "STALE_REVISION")
            reject(code, "The target no longer resolves in the authorized model scope.", path);
        reject("INTERNAL_ERROR", "The service could not verify the target.", path);
    }

    CompactDraftTarget pin(const TargetKey &key, const QString &path, const QString &draftHandle,
                           int currentVersion) const {
        try {
            if (lookup)
                if (auto target = lookup(key.handle, key.kind, draftHandle, currentVersion))
                    return target;
        } catch (const std::exception &error) {
            rejectTarget(error, path);
        }
        reject("INVALID_HANDLE", "Use a current target handle of the required kind.", path);
    }

    void pinTargets(const QJsonObject &command, qsizetype stepIndex, const QString &path,
                    const QString &handle, int version, std::map<TargetKey, Target> &targets) const {
        for (const auto &target : compactStepHandles(command)) {
            const TargetKey key{stepIndex, target.token, target.kind};
            if (!targets.contains(key)) {
                const auto targetPath = path + target.fieldPath;
                targets.emplace(key, Target{pin(key, targetPath, handle, version), targetPath});
            }
        }
    }

    void reauthorize(const std::map<TargetKey, Target> &targets, qsizetype start,
                     qsizetype end) const {
        for (const auto &[key, target] : targets) {
            if (key.stepIndex < start || key.stepIndex >= end)
                continue;
            try {
                const auto &live = document();
                if (!matchesCompactTargetKind(live, target.resolve(live), key.kind))
                    reject("INVALID_HANDLE", "The target is no longer available.", target.path);
            } catch (const CompactDraftError &) {
                throw;
            } catch (const std::exception &error) {
                rejectTarget(error, target.path);
            }
        }
    }

    QJsonObject append(const QString &name, const QJsonObject &arguments, const QString &handle,
                       Draft &draft) {
        const auto expected = arguments["expectedVersion"].toInt();
        const auto operationId = opaqueToken(arguments, "operationId");
        const auto previous = draft.replays.find(operationId);
        const auto replay = previous != draft.replays.end();
        const auto wrapper = name == "model.create" ? CompactStepClass::Create
                             : name == "model.modify" ? CompactStepClass::Modify
                                                      : CompactStepClass::Check;
        // Use the original prefix on replay. Reusing an operation ID must not
        // see its own accepted steps as duplicate IDs or use later outputs.
        const auto prefix = replay ? stepRange(draft.steps, 0, previous->second.start) : draft.steps;
        const auto incoming = arguments["steps"].toArray();
        CompactStepBatch batch;
        try {
            batch = compileCompactSteps(prefix, incoming, wrapper);
        } catch (const CompactStepError &error) {
            // A different append can depend on an output added since this
            // operation ID was accepted. Validate and authorize that use at
            // the current prefix before reporting a conflict. Never execute it.
            if (!replay || (error.code() != "INVALID_STEP_REFERENCE" &&
                            error.code() != "EMPTY_TRANSACTION"))
                throw;
            batch = compileCompactSteps(draft.steps, incoming, wrapper);
        }
        if (wire({{"steps", batch.steps}}).size() > transactionRequestBytes)
            reject("LIMIT_EXCEEDED", "The normalized cumulative draft exceeds 64 KiB.", "/steps");
        const auto digest = appendDigest(name, expected, batch);
        auto conflict = [&] {
            reject("REQUEST_CONFLICT", "Operation ID is already bound to different append arguments.",
                   "/operationId", {{"currentVersion", draft.version}});
        };
        if (replay) {
            const auto &receipt = previous->second;
            if (digest == receipt.digest) {
                reauthorize(draft.targets, receipt.start, receipt.end);
                return appendReceipt(handle, operationId, receipt.stageVersion, draft.version, true);
            }
            if (stepRange(batch.steps, batch.incomingOffset, batch.steps.size()) ==
                stepRange(draft.steps, receipt.start, receipt.end)) {
                reauthorize(draft.targets, receipt.start, receipt.end);
                conflict();
            }
        }

        auto targets = draft.targets;
        if (replay)
            std::erase_if(targets, [&](const auto &entry) {
                return entry.first.stepIndex >= batch.incomingOffset;
            });
        for (auto index = batch.incomingOffset; index < batch.steps.size(); ++index)
            pinTargets(batch.steps[index].toObject()["input"].toObject(), index,
                       "/steps/" + QString::number(index - batch.incomingOffset) + "/input",
                       handle, draft.version, targets);
        if (replay)
            conflict();
        if (!draft.pair.isEmpty())
            reject("SEALED_TRANSACTION", "Start a new draft to change a sealed payload.", "/draftHandle");
        if (expected != draft.version)
            reject("STALE_STAGE_VERSION", "Use the current draft version.", "/expectedVersion",
                   {{"currentVersion", draft.version}});

        const CompactTargetResolver resolve = [&](const QString &token, CompactTargetKind kind,
                                                   const Document &candidate, qsizetype index) -> Id {
            const auto entry = targets.find(TargetKey{index, token, kind});
            if (entry == targets.end())
                throw InspectionError("INVALID_HANDLE", "The target was not verified for this step.");
            try {
                return entry->second.resolve(candidate);
            } catch (const std::exception &error) {
                const auto code = targetFailureCode(error);
                throw InspectionError(code.toStdString(),
                                      "The target no longer resolves in the authorized model scope.");
            }
        };
        auto replays = draft.replays;
        replays.emplace(operationId, Replay{digest, batch.incomingOffset, batch.steps.size(),
                                           draft.version + 1});
        const auto reply = session.applyCompact(
            request("transaction.apply", {{"transactionId", draft.transactionId},
                                          {"expectedVersion", expected}, {"operationId", operationId}}),
            batch, resolve);
        draft.version = reply["stageVersion"].toInt();
        draft.steps = batch.steps;
        draft.targets = std::move(targets);
        draft.replays = std::move(replays);
        return appendReceipt(handle, operationId, draft.version, draft.version, false);
    }

    QJsonObject preview(const QJsonObject &arguments, const QString &handle, Draft &draft) {
        if (arguments["expectedVersion"].toInt() != draft.version)
            reject("STALE_STAGE_VERSION", "Use the current draft version.", "/expectedVersion",
                   {{"currentVersion", draft.version}});
        if (draft.steps.isEmpty())
            reject("EMPTY_TRANSACTION", "Append a modeling edit before preview.", "/draftHandle");
        reauthorize(draft.targets, 0, draft.steps.size());
        const auto before = Clock::now();
        if (draft.pair.isEmpty()) {
            if (draft.deadline - before < std::chrono::seconds(1))
                reject("TRANSACTION_EXPIRED", "The draft has less than one second left to seal.",
                       "/draftHandle");
            const auto reply = session.execute(
                request("transaction.preview", {{"transactionId", draft.transactionId},
                                                {"expectedVersion", draft.version}}));
            draft.pair = projected(reply, {"requestId", "payloadHash"});
            draft.deadline = std::min(draft.deadline,
                                      before + std::chrono::milliseconds(reply["expiresInMs"].toInt()));
        }
        auto result = draft.pair;
        result["documentId"] = documentId();
        result["epoch"] = epoch;
        result["status"] = "sealed";
        result["draftHandle"] = handle;
        result["stageVersion"] = draft.version;
        result["baseRevision"] = draft.baseRevision;
        result["expiresInMs"] = qint64(std::max(
            std::chrono::milliseconds::zero(),
            std::chrono::duration_cast<std::chrono::milliseconds>(draft.deadline - Clock::now())).count());
        return result;
    }

    QJsonObject durable(const QString &name, const QJsonObject &arguments) {
        checkDocument(arguments);
        if (identifier(arguments, "epoch") != epoch)
            reject("WRONG_EPOCH", "Use the epoch from the bound model.", "/epoch");
        const auto id = identifier(arguments, "requestId");
        const auto hash = arguments["payloadHash"].toString();
        auto reply = name == "model.status"      ? session.statusCompact(id, hash)
                     : name == "model.commit"    ? session.commitCompact(id, hash)
                     : name == "model.reconcile" ? session.reconcileCompact(id, hash)
                                                 : session.cancelCompact(id, hash);
        const auto status = reply["status"].toString();
        QJsonObject outcome{{"status", status}, {"documentId", documentId()}, {"epoch", epoch},
                            {"requestId", id}};
        if (status == "unknown") {
            outcome["reconciliationRequired"] = true;
            return outcome;
        }
        outcome["payloadHash"] = hash;
        outcome["baseRevision"] = reply["baseRevision"];
        if (status == "committed" || status == "aborted") {
            outcome["result"] = reply["result"];
            // Keep the handle's small identity until its deadline for late
            // cancellation, while releasing the retired draft's transcript.
            if (name != "model.status")
                for (auto &[handle, draft] : drafts)
                    if (!draft.terminal && draft.pair["requestId"] == id &&
                        draft.pair["payloadHash"] == hash) {
                        draft.terminal = true;
                        draft.steps = {};
                        draft.replays.clear();
                        draft.targets.clear();
                    }
        }

        // The engine caps the stored result at 256 KiB before publication.
        // The transport duplicates the object as JSON text and can at most
        // double the encoded text size when escaping it again.
        static_assert(3 * transactionResponseBytes + 1024 < sessionResponseBytes);
        return outcome;
    }

    QJsonObject run(const QString &name, const QJsonObject &arguments) {
        if (name == "model.draft_begin")
            return begin(arguments);
        if (name == "model.save") {
            checkDocument(arguments);
            identifier(arguments, "expectedRevision");
            return projected(session.execute(request("document.save",
                                                    projected(arguments, {"expectedRevision"}))),
                             {"status", "documentId", "revision", "dirty", "sha256"});
        }
        if (!arguments.contains("draftHandle"))
            return durable(name, arguments);

        const auto handle = opaqueToken(arguments, "draftHandle");
        auto &draft = get(handle, name == "model.discard");
        try {
            if (isAppend(name))
                return append(name, arguments, handle, draft);
            if (name == "model.preview")
                return preview(arguments, handle, draft);
            if (!draft.pair.isEmpty()) {
                auto pair = draft.pair;
                pair["documentId"] = documentId();
                pair["epoch"] = epoch;
                return durable("model.discard", pair);
            }
            QJsonObject receipt{{"status", "discarded"}, {"draftHandle", handle}};
            session.execute(request("transaction.abort", {{"transactionId", draft.transactionId}}));
            drafts.erase(handle);
            return receipt;
        } catch (const std::exception &error) {
            preserveBackendFailure(error, name, &draft);
        }
    }
};

CompactDrafts::CompactDrafts(AutomationSession &session, bool saveGranted, CompactDraftTargetLookup lookup)
    : state_(std::make_unique<State>(session, saveGranted, std::move(lookup))) {}

CompactDrafts::~CompactDrafts() = default;

QJsonArray CompactDrafts::tools() const {
    QJsonArray result;
    for (const auto &tool : registry()) {
        if (tool.name == "model.save" && !state_->saveGranted)
            continue;
        auto entry = catalogEntry(tool);
        entry["annotations"] = QJsonObject{{"readOnlyHint", tool.readOnly},
                                           {"destructiveHint", tool.destructive},
                                           {"idempotentHint", tool.idempotent},
                                           {"openWorldHint", false}};
        result.append(entry);
    }
    return result;
}

QJsonObject CompactDrafts::describe(const QString &name) const {
    const auto entry = std::ranges::find(registry(), name, &Tool::name);
    if (entry == registry().end() || (name == "model.save" && !state_->saveGranted))
        return {};
    auto result = catalogEntry(*entry);
    result["kind"] = "tool";
    result["example"] = entry->example;
    return result;
}

const Document &CompactDrafts::snapshot(const QString &draftHandle, int expectedVersion) const {
    state_->checkBinding();
    if (state_->active)
        reject("REENTRANT_TRANSACTION", "A compact draft call is already active.");
    const auto &draft = std::as_const(*state_).get(draftHandle);
    if (expectedVersion != draft.version)
        reject("STALE_STAGE_VERSION", "Use the current draft version.", "/expectedVersion",
               {{"currentVersion", draft.version}});
    try {
        return state_->session.compactSnapshot(draft.transactionId, expectedVersion);
    } catch (const InspectionError &error) {
        const auto code = QString::fromStdString(error.code());
        if (code == "TRANSACTION_UNAVAILABLE")
            reject("INVALID_HANDLE", "The draft is unavailable.", "/draftHandle");
        if (code == "STAGE_UNAVAILABLE" || code == "TRANSACTION_EXPIRED")
            reject("TRANSACTION_EXPIRED", "The private draft has expired.", "/draftHandle");
        if (code == "STALE_PROPOSAL" || code == "STALE_REVISION")
            reject("STALE_REVISION", "The model changed after this draft began.", "/draftHandle");
        if (code == "OUTCOME_UNKNOWN")
            reject(code, "Reconcile the uncertain transaction before inspecting its draft.");
        preserveBackendFailure(error, "model.inspect", &draft);
    }
}

QJsonObject CompactDrafts::call(const QString &name, const QJsonObject &arguments) {
    state_->checkBinding();
    if (state_->active)
        reject("REENTRANT_TRANSACTION", "A compact draft call is already active.");
    struct Guard {
        bool &active;
        ~Guard() { active = false; }
    } guard{state_->active};
    state_->active = true;
    const auto entry = std::ranges::find(registry(), name, &Tool::name);
    if (entry == registry().end() || (name == "model.save" && !state_->saveGranted))
        reject("PERMISSION_DENIED", "Use a permitted compact tool listed by this session.");
    const auto bytes = wire(arguments);
    if (bytes.size() > transactionRequestBytes)
        reject("LIMIT_EXCEEDED", "Compact arguments exceed 64 KiB.");
    try {
        checkAutomationDepth(bytes);
        validate(arguments, entry->input);
        return state_->run(name, arguments);
    } catch (const std::exception &error) {
        preserveBackendFailure(error, name);
    }
}

void CompactDrafts::close() {
    if (std::this_thread::get_id() != state_->owner || state_->closed || state_->active)
        return;
    state_->closed = true;
    for (const auto &[handle, draft] : state_->drafts) {
        if (!draft.pair.isEmpty() || !state_->isCurrent(draft) || Clock::now() >= draft.deadline)
            continue;
        try {
            state_->session.execute(
                state_->request("transaction.abort", {{"transactionId", draft.transactionId}}));
        } catch (const std::exception &) {
            // The session owns cleanup when the connection or store is unavailable.
        }
    }
    state_->drafts.clear();
}
} // namespace sketchy
