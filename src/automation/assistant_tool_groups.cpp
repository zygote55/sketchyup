#include "automation/assistant_tool_groups.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/mcp.hpp"
#include <algorithm>
#include <tuple>
#include <vector>

namespace sketchy {
namespace {
constexpr int maximumGroups = 3;
constexpr int maximumMatches = 24;
const QString core = QStringLiteral("core");

[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}

QJsonObject tool(const QString &name, const QString &description, const QJsonObject &schema) {
    return {{"name", name}, {"description", description}, {"inputSchema", schema}};
}

QJsonObject object(const QJsonObject &properties, const QJsonArray &required = {}) {
    return {{"type", "object"},
            {"properties", properties},
            {"required", required},
            {"additionalProperties", false}};
}

QJsonObject text(int maxLength) {
    return {{"type", "string"}, {"maxLength", maxLength}};
}
QJsonObject withoutReportSelection(QJsonObject schema) {
    auto properties = schema["properties"].toObject();
    auto request = properties["request"].toObject();
    auto fields = request["properties"].toObject();
    auto filters = fields["filters"].toObject();
    auto rules = filters["properties"].toObject();
    rules["selection"] = QJsonObject{{"const", false}};
    filters["properties"] = rules;
    fields["filters"] = filters;
    request["properties"] = fields;
    properties["request"] = request;
    schema["properties"] = properties;
    return schema;
}

QString groupFor(const QString &name, bool command) {
    const auto prefix = name.section('.', 0, 0);
    if (prefix == "report")
        return "quantities";
    if (prefix == "component_parameter" || prefix == "component_parameters")
        return "parameters";
    if (prefix == "assembly")
        return "assembly";
    if (prefix == "component" || prefix == "group")
        return "components";
    if (prefix == "topology" || prefix == "guide" || prefix == "geometry")
        return "geometry";
    if (prefix == "material" || prefix == "asset")
        return "appearance";
    if (prefix == "terrain" || prefix == "site" || prefix == "solar")
        return "site";
    if (prefix == "measure" && name != "measure.entity")
        return "measurements";
    if (!command && (prefix == "document" || prefix == "entity" || prefix == "entities" ||
                     prefix == "selection" || name == "measure.entity"))
        return core;
    if (prefix == "assert")
        return core;
    if (prefix == "entity" || prefix == "scene" || prefix == "document" || prefix == "tag")
        return "model";
    return "presentation";
}

const std::map<QString, QString> &descriptions() {
    static const auto result = [] {
        std::map<QString, QString> result;
        for (const auto &value : mcpToolCatalog()) {
            const auto entry = value.toObject();
            result.emplace(entry["name"].toString(), entry["description"].toString());
        }
        return result;
    }();
    return result;
}
} // namespace

AssistantToolGroups::AssistantToolGroups(const QJsonArray &queries, const QJsonArray &commands,
                                         bool clarification, int taskSeconds,
                                         bool reportSelectionBound)
    : clarification_(clarification), reportSelectionBound_(reportSelectionBound) {
    for (const auto &value : queries) {
        const auto entry = value.toObject();
        const auto name = entry["name"].toString();
        const auto description = name == "report.run"
            ? QStringLiteral("Compute grouped model counts, areas and volumes with document filters. "
                             "Defaults to all metrics. Measurement strings use document display "
                             "units and precision unless overridden.")
            : descriptions().at(name);
        queries_.emplace(name, Entry{groupFor(name, false), description,
                                     entry["parameters"].toObject()});
    }
    for (const auto &value : commands) {
        const auto entry = value.toObject();
        const auto name = entry["name"].toString();
        const auto schema = assistant_detail::commandSchema(entry);
        const auto description = schema["description"].toString(entry["label"].toString(name));
        commands_.emplace(name, Entry{groupFor(name, true), description, schema});
    }
    for (const auto *entries : {&queries_, &commands_})
        for (const auto &[name, entry] : *entries)
            if (entry.group != core && !available_.contains(entry.group))
                available_.append(entry.group);
    available_.sort();

    if (!commands_.empty())
        for (const auto &value : transactionCatalog(std::max(300, taskSeconds))) {
            const auto entry = value.toObject();
            const auto name = entry["name"].toString();
            if (name == "transaction.begin" || name == "transaction.apply" ||
                name == "transaction.describe" || name == "transaction.inspect" ||
                name == "transaction.diff" || name == "transaction.preview")
                review_.append(value);
        }
}

bool AssistantToolGroups::active(const Entry &entry) const {
    return entry.group == core || loaded_.contains(entry.group);
}

QJsonArray AssistantToolGroups::tools() const {
    using namespace assistant_detail;
    QJsonArray result{
        tool(searchTools,
             "Find granted inspection queries and staged commands by name or description. Lists "
             "available groups. Commands run through transaction.apply.",
             object({{"text", text(128)}})),
        tool(loadToolGroups,
             "Replace the active tool groups for the next turn. Use exact group names from "
             "assistant.search_tools. Core tools stay available. Send this call alone.",
             object({{"groups", QJsonObject{{"type", "array"},
                                            {"items", text(32)},
                                            {"maxItems", maximumGroups}}}},
                    {"groups"}))};
    QJsonArray draftQuerySchemas, commandSchemas;
    for (const auto &[name, entry] : queries_)
        if (active(entry)) {
            const auto draftSchema = name == "report.run" ? withoutReportSelection(entry.schema)
                                                          : entry.schema;
            result.append(tool(name, entry.description,
                               reportSelectionBound_ ? entry.schema : draftSchema));
            draftQuerySchemas.append(draftSchema);
        }
    for (const auto &[name, entry] : commands_)
        if (active(entry))
            commandSchemas.append(entry.schema);

    for (const auto &value : review_) {
        const auto entry = value.toObject();
        const auto name = entry["name"].toString();
        auto schema = entry["parameters"].toObject();
        auto properties = schema["properties"].toObject();
        if (name == "transaction.begin")
            properties.remove("history");
        if (name == "transaction.inspect") {
            if (draftQuerySchemas.isEmpty())
                continue;
            properties["request"] = QJsonObject{{"oneOf", draftQuerySchemas}};
        }
        if (name == "transaction.apply") {
            if (commandSchemas.isEmpty())
                continue;
            auto commands = properties["commands"].toObject();
            commands["items"] = QJsonObject{{"oneOf", commandSchemas}};
            properties["commands"] = commands;
        }
        schema["properties"] = properties;
        result.append(tool(name, entry["description"].toString(), schema));
    }
    if (clarification_) {
        const auto entry = clarificationTool();
        result.append(tool(entry["name"].toString(), entry["description"].toString(),
                           entry["parameters"].toObject()));
    }
    return result;
}

QJsonObject AssistantToolGroups::search(const QJsonObject &args) const {
    auto search = args["text"].toString().simplified().toCaseFolded();
    search.replace('_', ' ');
    search.replace('.', ' ');
    const auto terms = search.split(' ', Qt::SkipEmptyParts);
    struct Match {
        int rank;
        QString name, kind;
        const Entry *entry;
    };
    std::vector<Match> matches;
    auto find = [&](const auto &entries, const QString &kind) {
        for (const auto &[name, entry] : entries) {
            auto normalized = name;
            normalized.replace('_', ' ');
            normalized.replace('.', ' ');
            const auto description = entry.description.toCaseFolded();
            if (!std::all_of(terms.begin(), terms.end(), [&](const auto &term) {
                    return normalized.contains(term) || description.contains(term) ||
                           entry.group.contains(term);
                }))
                continue;
            const auto rank = normalized == search             ? 0
                              : normalized.startsWith(search) ? 1
                              : normalized.contains(search)   ? 2
                                                              : 3;
            matches.push_back({rank, name, kind, &entry});
        }
    };
    find(queries_, "query");
    find(commands_, "command");
    std::sort(matches.begin(), matches.end(), [](const auto &a, const auto &b) {
        return std::tie(a.rank, a.name, a.kind) < std::tie(b.rank, b.name, b.kind);
    });
    QJsonArray results;
    for (const auto &match : matches) {
        if (results.size() == maximumMatches)
            break;
        const auto &entry = *match.entry;
        results.append(QJsonObject{{"name", match.name},
                                   {"kind", match.kind},
                                   {"group", entry.group},
                                   {"loaded", active(entry)},
                                   {"description", entry.description.left(320)}});
    }
    return {{"groups", QJsonArray::fromStringList(available_)},
            {"loadedGroups", QJsonArray::fromStringList(loaded_)},
            {"matches", results}, {"truncated", matches.size() > size_t(maximumMatches)}};
}

QJsonObject AssistantToolGroups::load(const QJsonArray &groups) {
    QStringList next;
    for (const auto &value : groups) {
        const auto name = value.toString();
        if (!available_.contains(name))
            fail("UNSUPPORTED_CAPABILITY",
                 "Tool group is outside this assistant task's authorization");
        if (next.contains(name))
            fail("INVALID_REQUEST", "Use distinct exact tool group names");
        next.append(name);
    }
    loaded_ = std::move(next);
    return {{"loadedGroups", QJsonArray::fromStringList(loaded_)}};
}

void AssistantToolGroups::authorizeQuery(const QString &name) const {
    const auto query = queries_.find(name);
    if (query == queries_.end() || !active(query->second))
        fail("UNSUPPORTED_CAPABILITY", "Inspection query is outside the active task tool surface");
}

void AssistantToolGroups::authorizeCommands(const QJsonArray &commands) const {
    authorizeCommands(commands, false);
}

void AssistantToolGroups::authorizeCommands(const QJsonArray &commands, bool nested) const {
    for (const auto &value : commands) {
        const auto command = value.toObject();
        const auto name = command["command"].toString();
        const auto entry = commands_.find(name);
        if (entry == commands_.end() || !active(entry->second) ||
            (nested && name == "component_parameter.override"))
            fail("UNSUPPORTED_CAPABILITY", "Modeling command is outside the active task tool scope");
        if (nested)
            inspection_detail::validateParameters(command, entry->second.schema);
        if (command.contains("commands"))
            authorizeCommands(command["commands"].toArray(), true);
    }
}
} // namespace sketchy
