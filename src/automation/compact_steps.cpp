#include "automation/compact_steps.hpp"
#include "automation/commands.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/measurement_assertions.hpp"
#include "core/component_parameter_records.hpp"
#include "core/component_records.hpp"
#include "core/groups.hpp"
#include "core/locked_entity_error.hpp"
#include <QJsonDocument>
#include <algorithm>
#include <set>
#include <span>

namespace sketchy {
namespace {
enum class TargetForm { Single, List, Frame };

struct TargetField {
    const char *name;
    CompactTargetKind kind;
    TargetForm form{TargetForm::Single};
};

struct Command {
    QString name;
    CompactStepClass stepClass;
    std::optional<CompactTargetKind> target;
    QStringList bodyOutputs;
    QJsonObject exampleFields;
    std::span<const TargetField> fields{};
};

std::span<const Command> registry() {
    using Kind = CompactTargetKind;
    static constexpr TargetField slideFields[]{{"wall", Kind::Wall}};
    static constexpr TargetField openingFields[]{{"placement", Kind::Instance}, {"wall", Kind::Wall}};
    static constexpr TargetField layoutFields[]{{"placements", Kind::Placement, TargetForm::List},
                                                {"frame", Kind::Context, TargetForm::Frame},
                                                {"start", Kind::Placement}, {"end", Kind::Placement}};
    static const QJsonObject wall{{"targetHandle", "t_wall"}};
    static const QJsonObject opening{{"targetHandle", "t_opening"}};
    static const QJsonObject start{{"targetHandle", "t_start"}};
    static const QJsonObject middle{{"targetHandle", "t_middle"}};
    static const QJsonObject end{{"targetHandle", "t_end"}};
    static const Command commands[]{
        {"geometry.face", CompactStepClass::Create, {}, {"body"},
         {{"loops", QJsonArray{QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{1, 0, 0},
                                         QJsonArray{1, 1, 0}, QJsonArray{0, 1, 0}}}}}},
        {"geometry.translate", CompactStepClass::Modify, CompactTargetKind::Body, {},
         {{"body", QJsonObject{{"stepId", "panel"}, {"output", "body"}}},
          {"delta", QJsonArray{2, 0, 0}}}},
        {"assembly.window.resize", CompactStepClass::Modify, CompactTargetKind::Instance, {"body", "glass"},
         {{"body", QJsonObject{{"targetHandle", "t_window"}}},
          {"width", 1.4}, {"scope", "instance"}}},
        {"wall.slide", CompactStepClass::Modify, {}, {},
         {{"wall", wall}, {"distance", -1}}, slideFields},
        {"wall.opening.set", CompactStepClass::Modify, {}, {},
         {{"placement", opening}, {"wall", wall}, {"side", "left"}, {"kind", "door"},
          {"station", 1.5}, {"sill", 0}, {"width", .9}, {"height", 2.1}}, openingFields},
        {"layout.distribute", CompactStepClass::Modify, {}, {},
         {{"placements", QJsonArray{start, middle, end}}, {"frame", "world"}, {"axis", "x"},
          {"start", start}, {"end", end}}, layoutFields},
        {"material.create", CompactStepClass::Create, {}, {},
         {{"name", "Example swatch"}, {"color", QJsonArray{0.2, 0.4, 0.6}}}},
        {"assert.measurement", CompactStepClass::Check, CompactTargetKind::Body, {},
         {{"body", QJsonObject{{"stepId", "panel"}, {"output", "body"}}},
          {"space", "world"}, {"metric", "area"}, {"expected", 1}, {"tolerance", .001}}},
    };
    return commands;
}

const Command *findCommand(const QString &name) {
    const auto commands = registry();
    const auto found = std::ranges::find(commands, name, &Command::name);
    return found == commands.end() ? nullptr : &*found;
}

QJsonObject token(int maximum) {
    return {{"type", "string"}, {"pattern", "^[A-Za-z0-9_-]+$(?![\\s\\S])"},
            {"minLength", 1}, {"maxLength", maximum}};
}

QJsonObject closed(QJsonObject properties, QJsonArray required) {
    return {{"type", "object"}, {"properties", properties}, {"required", required},
            {"additionalProperties", false}};
}

QJsonObject targetSchema(CompactTargetKind kind) {
    auto handle = closed({{"targetHandle", token(128)}}, {"targetHandle"});
    switch (kind) {
    case CompactTargetKind::Body:
        break;
    case CompactTargetKind::Instance:
        handle["description"] = "An authored component placement handle";
        return handle;
    case CompactTargetKind::Wall:
        handle["description"] = "A connected wall handle";
        return handle;
    case CompactTargetKind::Placement:
        handle["description"] = "A whole placement handle";
        return handle;
    case CompactTargetKind::Context:
        handle["description"] = "A fixed local coordinate frame handle";
        return handle;
    }
    const auto reference = closed({{"stepId", token(64)}, {"output", token(64)}},
                                  {"stepId", "output"});
    return {{"oneOf", QJsonArray{handle, reference}}};
}

QJsonObject inputSchema(const Command &command) {
    auto schema = commandDescription(command.name)["parameters"].toObject();
    auto properties = schema["properties"].toObject();
    if (command.target)
        properties["body"] = targetSchema(*command.target);
    for (const auto &field : command.fields) {
        auto handle = targetSchema(field.kind);
        if (field.form == TargetForm::List) {
            auto list = properties[field.name].toObject();
            list["items"] = handle;
            properties[field.name] = list;
        } else if (field.form == TargetForm::Frame) {
            properties[field.name] = QJsonObject{{"oneOf", QJsonArray{
                QJsonObject{{"type", "string"}, {"const", "world"}}, handle}}};
        } else {
            properties[field.name] = handle;
        }
    }
    if (command.name == "geometry.face") {
        auto name = properties["name"].toObject();
        name["default"] = "Face";
        properties["name"] = name;
    }
    if (command.name == "material.create") {
        properties.remove("asset");
        properties.remove("textureSize");
    }
    schema["properties"] = properties;
    return schema;
}

QString stepPath(qsizetype index) { return "/steps/" + QString::number(index); }

void validateValue(const QJsonValue &value, const QJsonObject &schema) {
    inspection_detail::validateParameters({{"value", value}},
                                          closed({{"value", schema}}, {"value"}));
}

// The shared validator's scalar errors omit paths. Identify the failing schema
// location while leaving all accepted types and bounds to that validator.
QString valuePath(const QJsonValue &value, const QJsonObject &schema) {
    const auto items = schema["items"].toObject();
    if (!value.isArray() || items.isEmpty())
        return {};
    const auto values = value.toArray();
    if ((schema.contains("minItems") && values.size() < schema["minItems"].toInt()) ||
        (schema.contains("maxItems") && values.size() > schema["maxItems"].toInt()))
        return {};
    for (qsizetype index = 0; index < values.size(); ++index) {
        try {
            validateValue(values[index], items);
        } catch (const InspectionError &) {
            return '/' + QString::number(index) + valuePath(values[index], items);
        }
    }
    return {};
}

void validate(const QJsonObject &object, const QJsonObject &schema, const QString &prefix) {
    const auto properties = schema["properties"].toObject();
    for (auto it = object.begin(); it != object.end(); ++it)
        if (!properties.contains(it.key()))
            throw CompactStepError("INVALID_REQUEST", "Unknown parameter", prefix);
    for (const auto &required : schema["required"].toArray())
        if (!object.contains(required.toString()))
            throw CompactStepError("INVALID_REQUEST", "Missing required parameter",
                                   prefix + '/' + required.toString());
    for (auto it = object.begin(); it != object.end(); ++it) {
        const auto property = properties[it.key()].toObject();
        try {
            validateValue(it.value(), property);
        } catch (const InspectionError &error) {
            const auto path = prefix + '/' + it.key() + valuePath(it.value(), property);
            if (it.key() == "width" && error.code() == "LIMIT_EXCEEDED")
                throw CompactStepError("INVALID_REQUEST", "Width is outside the supported range.",
                                       path, false, {{"minimum", property["minimum"]},
                                                     {"maximum", property["maximum"]},
                                                     {"unit", "m"}});
            const auto message = QString::fromUtf8(error.what());
            throw CompactStepError(error.code(),
                                   message.contains(" at /value")
                                       ? "Parameter does not match its compact schema"
                                       : error.what(),
                                   path, false, error.details());
        }
    }
}

bool boundsMetric(const QJsonValue &metric) {
    return metric == "dimensions" || metric == "minimum" || metric == "maximum";
}
bool canUseBodyOutput(const Command &consumer, const QString &slot) {
    return consumer.target == CompactTargetKind::Body &&
           (slot != "glass" || consumer.name == "assert.measurement");
}

Id windowGlass(const Document &doc, Id placement) {
    const auto instance = doc.instances().find(placement);
    if (instance == doc.instances().end())
        return 0;
    Id glass{};
    for (const auto &[_, id] : instance->second->members) {
        const auto member = doc.bodies().find(id);
        if (member == doc.bodies().end() || member->second->parent != placement ||
            member->second->kind != BodyKind::Geometry)
            continue;
        const auto role = member->second->properties.find("recipe.role");
        const auto text = role == member->second->properties.end()
                              ? nullptr
                              : std::get_if<std::string>(&role->second);
        if (text && *text == "glass") {
            if (glass)
                return 0;
            glass = id;
        }
    }
    return glass;
}
} // namespace

bool matchesCompactTargetKind(const Document &document, Id id, CompactTargetKind kind) {
    const auto body = document.bodies().find(id);
    if (!id || body == document.bodies().end())
        return false;
    switch (kind) {
    case CompactTargetKind::Instance:
        return document.instances().contains(id);
    case CompactTargetKind::Wall:
        return document.wallGraph() && document.wallGraph()->walls.contains(id);
    case CompactTargetKind::Placement:
        return !body->second->terrainTile;
    case CompactTargetKind::Body:
    case CompactTargetKind::Context:
        return true;
    }
    return false;
}

std::vector<CompactStepHandle> compactStepHandles(const QJsonObject &input) {
    std::vector<CompactStepHandle> handles;
    const auto *command = findCommand(input["command"].toString());
    if (!command)
        return handles;
    const auto add = [&](const QJsonValue &value, CompactTargetKind kind, QString fieldPath) {
        const auto token = value.toObject()["targetHandle"].toString();
        if (!token.isEmpty())
            handles.push_back({token, kind, std::move(fieldPath)});
    };
    if (command->target)
        add(input["body"], *command->target, "/body");
    for (const auto &field : command->fields) {
        const auto value = input[field.name];
        const auto path = QString("/") + field.name;
        if (field.form == TargetForm::List) {
            const auto list = value.toArray();
            for (qsizetype index = 0; index < list.size(); ++index)
                add(list[index], field.kind, path + '/' + QString::number(index));
        } else {
            add(value, field.kind, path);
        }
    }
    return handles;
}

QStringList compactCommandNames() {
    QStringList names;
    for (const auto &command : registry())
        names.append(command.name);
    return names;
}

QJsonObject compactCommandDescription(const QString &name) {
    const auto *command = findCommand(name);
    if (!command)
        return {};
    QJsonObject outputs;
    QJsonArray required;
    for (const auto &slot : command->bodyOutputs) {
        outputs[slot] =
            QJsonObject{{"type", "string"}, {"const", "body"},
                        {"description", slot == "glass"
                                            ? "Resized window glass for assert.measurement"
                                            : "Single body referenceable by later steps"}};
        required.append(slot);
    }
    auto example = command->exampleFields;
    example["command"] = name;
    return {{"name", name},
            {"kind", "command"},
            {"description", commandDescription(name)["label"]},
            {"inputSchema", inputSchema(*command)},
            {"outputSchema", closed(outputs, required)},
            {"example", example}};
}

CompactStepBatch compileCompactSteps(const QJsonArray &accepted, const QJsonArray &incoming,
                                    CompactStepClass wrapper) {
    if (incoming.isEmpty())
        throw CompactStepError("INVALID_REQUEST", "An append requires at least one step", "/steps");
    if (accepted.size() + incoming.size() > 100)
        throw CompactStepError("LIMIT_EXCEEDED", "A draft accepts at most 100 cumulative steps",
                               "/steps");
    const auto stepSchema =
        closed({{"stepId", token(64)}, {"input", QJsonObject{{"type", "object"}}}},
               {"stepId", "input"});
    CompactStepBatch result{{}, accepted.size()};
    std::map<QString, const Command *> earlier;
    bool matchesWrapper = false;
    bool priorEdits = false;
    size_t assertionCount = 0;
    for (qsizetype index = 0; index < accepted.size() + incoming.size(); ++index) {
        const bool prior = index < accepted.size();
        const auto path = prior ? QString{} : stepPath(index - accepted.size());
        const auto value = prior ? accepted[index] : incoming[index - accepted.size()];
        if (!value.isObject())
            throw CompactStepError("INVALID_REQUEST", "Expected a step object", path);
        auto step = value.toObject();
        validate(step, stepSchema, path);
        const auto stepId = step["stepId"].toString();
        if (earlier.contains(stepId))
            throw CompactStepError("INVALID_REQUEST", "Step IDs must be unique", path + "/stepId");
        auto input = step["input"].toObject();
        const auto name = input.value("command");
        const auto inputPath = path + "/input";
        if (!name.isString() || name.toString().isEmpty())
            throw CompactStepError("INVALID_REQUEST", "A command name is required",
                                   inputPath + "/command");
        const auto *command = findCommand(name.toString());
        if (!command)
            throw CompactStepError("PERMISSION_DENIED", "Command is unavailable in compact modeling",
                                   inputPath + "/command");
        const auto target = input.value("body").toObject();
        if (command->target == CompactTargetKind::Instance && target.contains("stepId"))
            throw CompactStepError("INVALID_STEP_REFERENCE", "This command requires an instance",
                                   inputPath + "/body");
        validate(input, inputSchema(*command), inputPath);
        if (command->target && target.contains("stepId")) {
            const auto producer = earlier.find(target["stepId"].toString());
            const auto slot = target["output"].toString();
            if (producer == earlier.end() || !producer->second->bodyOutputs.contains(slot) ||
                !canUseBodyOutput(*command, slot))
                throw CompactStepError("INVALID_STEP_REFERENCE",
                                       "Expected a compatible output from an earlier step",
                                       inputPath + "/body");
        }
        if (command->stepClass == CompactStepClass::Check) {
            if (boundsMetric(input["metric"]) != input["expected"].isArray())
                throw CompactStepError(
                    "INVALID_REQUEST",
                    "Bounds assertions require three numbers; other metrics require one",
                    inputPath + "/expected");
            if (++assertionCount > maxMeasurementAssertions)
                throw CompactStepError("ASSERTION_LIMIT",
                                       "A batch admits at most 32 measurement assertions",
                                       "/steps");
        }
        if (prior)
            priorEdits |= command->stepClass != CompactStepClass::Check;
        else if (wrapper == CompactStepClass::Check && command->stepClass != wrapper)
            throw CompactStepError("PERMISSION_DENIED", "This wrapper accepts only assertions",
                                   inputPath + "/command");
        else
            matchesWrapper |= command->stepClass == wrapper;
        if (name == "geometry.face" && !input.contains("name"))
            input["name"] = "Face";
        step["input"] = input;
        result.steps.append(step);
        earlier.emplace(stepId, command);
    }
    if (!matchesWrapper)
        throw CompactStepError("INVALID_REQUEST", "This wrapper requires a matching step class",
                               "/steps");
    if (wrapper == CompactStepClass::Check && !priorEdits)
        throw CompactStepError("EMPTY_TRANSACTION", "Stage an edit before appending assertions",
                               "/steps");
    if (QJsonDocument(result.steps).toJson(QJsonDocument::Compact).size() > 64 * 1024)
        throw CompactStepError("LIMIT_EXCEEDED", "Cumulative steps exceed 64 KiB", "/steps");
    return result;
}

namespace compact_detail {
QJsonArray Preparation::symbolicCommands() const {
    QJsonArray commands;
    for (const auto &value : batch_.steps)
        commands.append(value.toObject()["input"]);
    return commands;
}

void Preparation::reject(qsizetype index, const QString &field, std::string code,
                         std::string message, QJsonObject details) const {
    QString path;
    if (index >= batch_.incomingOffset)
        path = stepPath(index - batch_.incomingOffset) + "/input" + field;
    else
        details["stepId"] = batch_.steps[index].toObject()["stepId"];
    throw CompactStepError(std::move(code), std::move(message), std::move(path), started_,
                           std::move(details));
}

void Preparation::checkScope(const Document &candidate, qsizetype index, Id id,
                             bool reference, const QString &field) const {
    if (!checkScope_)
        return;
    try {
        checkScope_(candidate, id, index);
    } catch (const InspectionError &error) {
        if (reference)
            reject(index, field, "INVALID_STEP_REFERENCE",
                   "Earlier output is outside the draft scope");
        reject(index, id ? field : QString{}, error.code(), error.what(), error.details());
    }
}

QJsonObject Preparation::command(const Document &candidate, qsizetype index) {
    auto input = batch_.steps[index].toObject()["input"].toObject();
    const auto *entry = findCommand(input["command"].toString());
    if (!entry)
        reject(index, "/command", "PERMISSION_DENIED", "Command is unavailable in compact modeling");
    const auto resolveHandle = [&](const QJsonValue &value, CompactTargetKind kind,
                                   const QString &field) {
        Id id{};
        try {
            if (resolve_)
                id = resolve_(value.toObject()["targetHandle"].toString(), kind, candidate, index);
        } catch (const InspectionError &error) {
            reject(index, field, error.code(), error.what(), error.details());
        }
        if (!matchesCompactTargetKind(candidate, id, kind))
            reject(index, field, "INVALID_HANDLE", "Target no longer resolves in the draft");
        return id;
    };
    if (entry->target) {
        const auto target = input["body"].toObject();
        Id id{};
        if (target.contains("targetHandle")) {
            id = resolveHandle(target, *entry->target, "/body");
        } else {
            const auto slot = target["output"].toString();
            const auto found = bodyOutputs_.find({target["stepId"].toString(), slot});
            if (!canUseBodyOutput(*entry, slot) || found == bodyOutputs_.end())
                reject(index, "/body", "INVALID_STEP_REFERENCE",
                       "Expected a compatible output from an earlier step");
            const auto &output = found->second;
            if (output.producer >= index || !candidate.bodies().contains(output.id) ||
                inspectionReference(candidate, output.id)["contextPath"].toArray() !=
                    output.contextPath ||
                (output.placement && windowGlass(candidate, output.placement) != output.id))
                reject(index, "/body", "INVALID_STEP_REFERENCE",
                       "Earlier output no longer resolves in its original context");
            id = output.id;
        }
        checkScope(candidate, index, id, target.contains("stepId"));
        const auto &body = *candidate.bodies().at(id);
        if (entry->name == "geometry.translate") {
            // A raw move of a component member or an attached window can bypass occurrence/host
            // editing. Those edits require their own authorized commands.
            const auto hasProperty = [&](const char *key, const char *expected) {
                const auto it = body.properties.find(key);
                const auto value = it == body.properties.end() ? nullptr
                                                                 : std::get_if<std::string>(&it->second);
                return value && *value == expected;
            };
            if (candidate.hostedComponents().attachments.contains(id) ||
                candidate.hostedComponents().hosts.contains(id) ||
                hasProperty("recipe.kind", "window") || hasProperty("recipe.role", "host-wall"))
                reject(index, "/body", "PERMISSION_DENIED", "Use the authorized host operation");
            for (Id parent = body.parent; parent;
                 parent = candidate.bodies().at(parent)->parent)
                if (candidate.instances().contains(parent))
                    reject(index, "/body", "PERMISSION_DENIED",
                           "Translating a component member requires an occurrence edit");
        } else if (entry->name == "assembly.window.resize" && checkScope_) {
            const auto wall = body.properties.find("recipe.wall");
            const auto wallId = wall == body.properties.end() ? nullptr
                                                               : std::get_if<std::string>(&wall->second);
            if (wallId) {
                const auto host = QString::fromStdString(*wallId).toULongLong();
                if (host && candidate.bodies().contains(host))
                    checkScope(candidate, index, host);
            }
        }
        input["body"] = QString::number(id);
    } else if (!entry->fields.empty()) {
        const auto checkEditable = [&](Id id, const QString &path) {
            checkScope(candidate, index, id, false, path);
            if (persistentlyLocked(candidate, id))
                reject(index, path, "LOCKED_ENTITY", "A required target is locked.");
        };
        const auto materialize = [&](const QJsonValue &value, CompactTargetKind kind,
                                     const QString &path) {
            const auto id = resolveHandle(value, kind, path);
            checkEditable(id, path);
            return QString::number(id);
        };
        for (const auto &field : entry->fields) {
            const auto value = input.value(field.name);
            const auto path = QString("/") + field.name;
            if (field.form == TargetForm::List) {
                const auto list = value.toArray();
                QJsonArray ids;
                for (qsizetype i = 0; i < list.size(); ++i)
                    ids.append(materialize(list[i], field.kind, path + '/' + QString::number(i)));
                input[field.name] = ids;
            } else if (field.form == TargetForm::Frame && value == "world") {
                input[field.name] = "0";
            } else {
                input[field.name] = materialize(value, field.kind, path);
            }
        }
        if (entry->name == "wall.slide") {
            const auto &graph = *candidate.wallGraph();
            const auto &wall = graph.walls.at(input["wall"].toString().toULongLong());
            for (Id node : {wall.start, wall.end})
                if (const auto tee = std::get_if<WallTeeNode>(&graph.nodes.at(node)))
                    checkEditable(tee->carrier, "/wall");
        }
        if (checkScope_)
            architectureBefore_.emplace(candidate.readSnapshot());
    } else {
        checkScope(candidate, index, 0);
    }
    const auto sharedSchema = commandDescription(entry->name)["parameters"].toObject();
    try {
        inspection_detail::validateParameters(input, sharedSchema);
    } catch (const InspectionError &error) {
        reject(index, "", error.code(), error.what(), error.details());
    }
    while (resolved_.size() <= index)
        resolved_.append(QJsonValue());
    resolved_[index] = input;
    return input;
}

void Preparation::checkArchitectureChanges(const Document &candidate, qsizetype index,
                                           const ChangeReport &changes) {
    if (!architectureBefore_)
        return;
    const auto &before = *architectureBefore_;
    const auto name = batch_.steps[index].toObject()["input"].toObject().value("command").toString();
    const QString field = name == "wall.slide" ? "/wall"
                          : name == "wall.opening.set" ? "/placement" : "/placements";
    std::set<Id> affected, moved;
    for (const auto &[id, _] : changes) {
        affected.insert(id);
        const auto old = before.bodies().find(id);
        const auto current = candidate.bodies().find(id);
        if (old != before.bodies().end() && current != candidate.bodies().end() &&
            old->second->transform != current->second->transform)
            moved.insert(id);
    }
    if (before.wallGraph() && candidate.wallGraph()) {
        const auto &oldOpenings = before.wallGraph()->openings;
        for (const auto &[placement, opening] : candidate.wallGraph()->openings) {
            const auto old = oldOpenings.find(placement);
            if (old == oldOpenings.end() || old->second != opening) {
                affected.insert(placement);
                affected.insert(opening.wall);
            }
        }
    }
    // A change to a root transform also moves its descendants, whose records
    // are unchanged and therefore absent from the command's change report.
    if (!moved.empty())
        for (const auto &[id, body] : candidate.bodies())
            for (Id parent = body->parent; parent; parent = candidate.bodies().at(parent)->parent)
                if (moved.contains(parent)) {
                    affected.insert(id);
                    break;
                }
    for (Id id : affected)
        checkScope(candidate.bodies().contains(id) ? candidate : before, index, id, false, field);
    architectureBefore_.reset();
}

void Preparation::rejectArchitectureFailure(qsizetype index, const std::runtime_error &error) const {
    const auto name = batch_.steps[index].toObject()["input"].toObject().value("command").toString();
    if (name != "layout.distribute" && name != "wall.slide" && name != "wall.opening.set")
        return;
    const auto *parameter = dynamic_cast<const ComponentParameterError *>(&error);
    if (dynamic_cast<const LockedEntityError *>(&error) ||
        (parameter && parameter->code() == "LOCKED_ENTITY")) {
        const QString path = name == "wall.slide" ? "/wall"
                            : name == "wall.opening.set" ? "/placement" : "/placements";
        reject(index, path, "LOCKED_ENTITY", "A required target or affected entity is locked.");
    }
    if (name == "layout.distribute")
        reject(index, "/placements", "INVALID_REQUEST",
               "The selected placements, frame and fixed ends cannot be distributed.");
    const std::string_view message = error.what();
    const auto code = message.substr(0, message.find(':'));
    if (code == "WALL_RULE_CLEARANCE" || code == "OPENING_END_CLEARANCE" ||
        code == "OPENING_TEE_CLEARANCE" || code == "OPENING_OVERLAP")
        reject(index, name == "wall.opening.set" ? "/width" : "/distance", std::string(code),
               "The resulting opening would violate wall end, tee or neighboring opening clearance.");
    if (name == "wall.opening.set") {
        if (code == "WALL_RULE_DRIVEN")
            reject(index, "/station", std::string(code),
                   "A wall rule controls this opening station.");
        if (code == "OPENING_HEIGHT")
            reject(index, "/height", std::string(code),
                   "The opening must fit within the wall height at the requested sill.");
        if (code == "OPENING_SIZE")
            reject(index, "/width", std::string(code), "The opening dimensions must be positive.");
        reject(index, "/placement", "INVALID_REQUEST",
               "The selected placement and dimensions cannot form this wall opening.");
    }
    reject(index, "/distance", "INVALID_REQUEST",
           "The divider cannot slide by this distance within the connected wall plan.");
}

void Preparation::recordBody(const Document &candidate, qsizetype index, Id id) {
    recordOutput(candidate, index, "body", id);
}

void Preparation::recordWindowResize(const Document &candidate, qsizetype index, Id placement) {
    const auto glass = windowGlass(candidate, placement);
    if (!glass)
        reject(index, "/body", "INVALID_STEP_REFERENCE",
               "The resized placement has no unambiguous glass member");
    recordBody(candidate, index, placement);
    recordOutput(candidate, index, "glass", glass, placement);
}

void Preparation::recordOutput(const Document &candidate, qsizetype index, const QString &slot,
                               Id id, Id placement) {
    const auto step = batch_.steps[index].toObject();
    const auto *entry = findCommand(step["input"].toObject()["command"].toString());
    if (!entry || !entry->bodyOutputs.contains(slot))
        throw std::logic_error("Compact command has no registered body output for this slot");
    checkScope(candidate, index, id);
    bodyOutputs_.emplace(std::pair{step["stepId"].toString(), slot},
                         Output{id, index, placement,
                                inspectionReference(candidate, id)["contextPath"].toArray()});
}
} // namespace compact_detail
} // namespace sketchy
