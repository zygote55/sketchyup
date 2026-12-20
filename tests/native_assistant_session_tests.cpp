#include "automation/native_assistant_session.hpp"
#include "automation/commands.hpp"
#include "core/components.hpp"
#include "core/entity_measure.hpp"
#include "io/document_io.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <future>
#include <iostream>
using namespace sketchy;
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
template <class F> void rejects(const char *code, F function) {
    try {
        function();
    } catch (const InspectionError &error) {
        check(error.code() == code, error.what());
        return;
    }
    throw std::runtime_error(std::string("Expected ") + code);
}
QJsonObject operation(const Document &doc, QString name, QJsonObject args = {}) {
    args["apiVersion"] = 1;
    args["documentId"] = QString::fromStdString(doc.identity());
    args["operation"] = name;
    return args;
}
QJsonObject query(const Document &doc, QString name, QJsonObject args = {}) {
    args = operation(doc, name, args);
    args.remove("operation");
    args["query"] = name;
    args["expectedRevision"] = QString::number(doc.revision());
    return args;
}
struct Fixture {
    Document doc;
    Id body = doc.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 3, 0}, {0, 3, 0}}});
    Selection selection;
    Fixture() {
        doc.move(body, {0, 1, 0});
        selection.apply(doc, {{body, SelectionKind::Body, 0}}, SelectionMode::Replace);
    }
};
struct Driver {
    NativeAssistantSession &session;
    Document &doc;
    QJsonObject last;
    std::unique_ptr<AssistantTask> task;
    int serial{};
    Driver(NativeAssistantSession &session, Document &doc,
           QStringList commands = {"geometry.translate"}, int seconds = 180,
           AssistantTask::Now now = AssistantTask::Clock::now)
        : session(session), doc(doc) {
        auto backend = session.backend();
        auto original = backend.call;
        backend.call = [this, original](const QJsonObject &request) {
            last = original(request);
            return last;
        };
        AssistantTask::Options options;
        options.provider = "fixture";
        options.model = "native";
        options.prompt = "Move the selected face half a metre along X, then preview it.";
        options.allowedCommands = std::move(commands);
        options.limits.seconds = seconds;
        options.context = {query(doc, "selection.get")};
        task = std::make_unique<AssistantTask>(backend, options, std::move(now));
    }
    QJsonObject send(QString name, QJsonObject args) {
        const auto request = task->nextRequest();
        check(request.has_value(), "Native task issues provider request");
        AssistantReply reply;
        reply.inputTokens = 100;
        reply.outputTokens = 50;
        reply.calls.push_back({"call-" + QString::number(++serial), name, args});
        check(task->accept(request->value("attemptId").toString(), reply), "Native reply accepted");
        return last;
    }
    QJsonObject stage(Id body) {
        const auto draft = send("transaction.begin",
                                operation(doc, "transaction.begin",
                                          {{"expectedRevision", QString::number(doc.revision())}}));
        const auto id = draft.value("transactionId");
        send("transaction.apply",
             operation(doc, "transaction.apply",
                       {{"transactionId", id},
                        {"expectedVersion", 0},
                        {"operationId", "move-face"},
                        {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                            {"body", QString::number(body)},
                                                            {"delta", QJsonArray{.5, 0, 0}}}}}}));
        send("transaction.preview", operation(doc, "transaction.preview",
                                              {{"transactionId", id}, {"expectedVersion", 1}}));
        check(task->phase() == AssistantTask::Phase::PreviewReady, "Native draft is sealed");
        return task->result().value("preview").toObject();
    }
};
void compactGrant(const QString &path) {
    Fixture fixture;
    auto &doc = fixture.doc;
    const auto placed = createComponent(doc, fixture.body, "Parameter fixture");
    const auto body = QString::number(placed.instance);
    const auto definition = QString::number(placed.definition);
    const auto revisionBeforeDefine = QString::number(doc.revision());
    executeBatch(doc,
                 {{"apiVersion", 1},
                  {"documentId", QString::fromStdString(doc.identity())},
                  {"expectedRevision", revisionBeforeDefine},
                  {"commands", QJsonArray{QJsonObject{{"command", "component_parameter.define"},
                                                      {"definition", definition},
                                                      {"name", "width"},
                                                      {"label", "Width"},
                                                      {"type", "length"},
                                                      {"mode", "input"},
                                                      {"expression", "1 m"}}}}});
    fixture.selection.apply(doc, {{placed.instance, SelectionKind::Body, 0}},
                            SelectionMode::Replace);
    const auto original = encodeContainer(doc);
    const auto revision = QString::number(doc.revision());
    const QJsonObject begin = operation(doc, "transaction.begin", {{"expectedRevision", revision}});
    const auto report = query(doc, "report.run", {{"request", QJsonObject{{"metrics", "all"}}}});
    const auto values = query(doc, "component_parameters.values", {{"body", body}});
    const auto selectionReport = query(
        doc, "report.run", {{"request", QJsonObject{{"filters", QJsonObject{{"selection", true}}}}}});
    const QJsonObject override{{"command", "component_parameter.override"},
                               {"body", body},
                               {"values", QJsonObject{{"width", 1.2}}}};
    NativeAssistantSession session(doc, path, &fixture.selection);
    rejects("UNSUPPORTED_CAPABILITY", [&] { session.backend().call(report); });
    rejects("UNSUPPORTED_CAPABILITY", [&] { session.backend().call(values); });
    AssistantTask::Options options;
    options.toolMode = AssistantTask::ToolMode::CompactV1;
    options.allowedCommands = {"component_parameter.override", "component_parameter.promote",
                               "component.instance", "component.edit_instance", "geometry.translate",
                               "catalog.import"};
    const auto denied = session.backend(options).call;
    rejects("UNSUPPORTED_CAPABILITY", [&] { denied(report); });
    rejects("UNSUPPORTED_CAPABILITY", [&] { denied(values); });
    options.allowReportRead = true;
    options.allowPlacementParameterOverrides = true;
    const auto call = session.backend(options).call;
    check(call(report)["data"] == inspectDocument(doc, report, &fixture.selection)["data"],
          "Granted native quantities use the ordinary read-only report engine");
    check(call(values)["data"].toObject()["values"].toArray().size() == 1,
          "A granted native task reads placement values");
    rejects("UNSUPPORTED_CAPABILITY", [&] { call(selectionReport); });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(query(doc, "report.run", {{"request", QJsonObject{{"metrics", QJsonArray{"architecture"}}}}}));
    });
    auto boundOptions = options;
    boundOptions.reportSelectionBound = true;
    const auto bound = session.backend(boundOptions).call;
    const auto selected = inspectDocument(doc, selectionReport, &fixture.selection).value("data");
    fixture.selection.apply(doc, {}, SelectionMode::Replace);
    check(bound(selectionReport)["data"] == selected,
          "An explicitly granted selection report uses the task's captured selection");
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(operation(doc, "report.schedule", {{"action", "create"}}));
    });
    rejects("UNSUPPORTED_CAPABILITY", [&] { call(query(doc, "catalog.list")); });
    rejects("UNSUPPORTED_CAPABILITY", [&] { call(query(doc, "style.export")); });
    rejects("UNSUPPORTED_CAPABILITY", [&] { call(query(doc, "snapshot.begin")); });
    auto narrowOptions = options;
    narrowOptions.allowedQueries = QStringList{"document.describe", "style.export"};
    const auto narrow = session.backend(narrowOptions).call;
    check(narrow(query(doc, "document.describe"))["query"] == "document.describe",
          "An eligible query survives the explicit compact read list");
    rejects("UNSUPPORTED_CAPABILITY", [&] { narrow(report); });
    rejects("UNSUPPORTED_CAPABILITY", [&] { narrow(query(doc, "style.export")); });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(query(doc, "component_parameters.evaluate", {{"definition", definition}}));
    });
    const auto draft = call(begin).value("transactionId");
    const auto denyDraft = denied(begin).value("transactionId");
    auto append = [&](const QJsonValue &id, QString operationId, int version, QJsonArray commands) {
        return operation(doc, "transaction.apply",
                         {{"transactionId", id},
                          {"operationId", operationId},
                          {"expectedVersion", version},
                          {"commands", commands}});
    };
    auto inspect = [&](const QJsonValue &id, const QJsonObject &request) {
        return operation(doc, "transaction.inspect", {{"transactionId", id}, {"request", request}});
    };
    rejects("UNSUPPORTED_CAPABILITY", [&] { denied(inspect(denyDraft, report)); });
    rejects("TRANSACTION_UNAVAILABLE", [&] { call(inspect(denyDraft, report)); });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        denied(append(denyDraft, "no-write", 0, {override}));
    });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "duplicate", 0, {override, override}));
    });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "promote", 0,
                    {QJsonObject{{"command", "component_parameter.promote"}, {"body", body}}}));
    });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "catalog", 0, {QJsonObject{{"command", "catalog.import"}}}));
    });
    const auto member = doc.instances().at(placed.instance)->members.rbegin()->second;
    const QJsonObject translate{{"command", "geometry.translate"},
                                {"body", QString::number(member)},
                                {"delta", QJsonArray{.1, 0, 0}}};
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "shared", 0,
                    {QJsonObject{{"command", "component.edit"},
                                 {"definition", definition},
                                 {"commands", QJsonArray{translate}}}}));
    });
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "implicit-promotion", 0,
                    {QJsonObject{{"command", "component.edit_instance"},
                                 {"body", body},
                                 {"commands", QJsonArray{translate}}}}));
    });
    auto large = override;
    large["values"] = QJsonObject{{"width", QString(70000, '1')}};
    rejects("LIMIT_EXCEEDED", [&] { call(append(draft, "oversize", 0, {large})); });
    const auto write = append(draft, "one-override", 0, {override});
    const auto applied = call(write);
    check(applied["currentVersion"] == 1 && call(write)["replayed"] == true,
          "An accepted placement override permits an idempotent retry");
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        call(append(draft, "second-override", 1, {override}));
    });
    auto draftReport = report;
    draftReport["expectedRevision"] = applied["proposedRevision"];
    check(!call(inspect(draft, draftReport))["data"].toObject().isEmpty(),
          "The same read grant permits in-memory quantities on the private draft");
    rejects("UNSUPPORTED_CAPABILITY", [&] { call(inspect(draft, selectionReport)); });
    const auto boundDraft = bound(begin).value("transactionId");
    rejects("UNSUPPORTED_CAPABILITY", [&] { bound(inspect(boundDraft, selectionReport)); });
    bound(operation(doc, "transaction.abort", {{"transactionId", boundDraft}}));
    const auto preview =
        operation(doc, "transaction.preview", {{"transactionId", draft}, {"expectedVersion", 1}});
    const auto sealed = call(preview);
    check(call(preview)["payloadHash"] == sealed["payloadHash"],
          "An exact preview retry after a lost reply retains the sealed identity");
    check(!session.previewEdit(sealed)->snapshot().instances().at(placed.instance)->overrides.empty(),
          "Native host receives private override metadata even without a geometry driver");
    const auto commit = operation(
        doc, "transaction.commit",
        {{"requestId", sealed["requestId"]}, {"payloadHash", sealed["payloadHash"]}});
    rejects("TRANSACTION_UNAVAILABLE", [&] { denied(commit); });
    fixture.selection.lock(doc, placed.instance, true);
    rejects("LOCKED_ENTITY", [&] { call(commit); });
    check(encodeContainer(doc) == original, "Compact native grant never publishes a locked override");

    auto reference = doc;
    const auto provisional = placeComponent(reference, placed.definition);
    const auto provisionalMember = reference.instances().at(provisional.instance)->members.at(
        doc.instances().at(placed.instance)->members.rbegin()->first);
    const auto sameDraft = session.backend(options).call;
    const auto newDraft = sameDraft(begin).value("transactionId");
    rejects("UNSUPPORTED_CAPABILITY", [&] {
        sameDraft(append(
            newDraft, "create-and-edit", 0,
            {QJsonObject{{"command", "component.instance"},
                         {"definition", definition},
                         {"matrix", QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}},
             QJsonObject{{"command", "component.edit_instance"},
                         {"body", QString::number(provisional.instance)},
                         {"commands", QJsonArray{QJsonObject{
                             {"command", "geometry.translate"},
                             {"body", QString::number(provisionalMember)},
                             {"delta", QJsonArray{.1, 0, 0}}}}}}}));
    });
    check(sameDraft(operation(doc, "transaction.describe",
                              {{"transactionId", newDraft}}))["stageVersion"] == 0,
          "A parametric placement created in the rejected append leaves the draft empty");
    check(encodeContainer(doc) == original,
          "Promotion of a placement created inside the draft cannot reach native review");
}
void stagedInstancePromotion(const QString &path) {
    Fixture fixture;
    auto &doc = fixture.doc;
    const auto plain = createComponent(doc, fixture.body, "Plain");
    const auto panel = doc.addFace({{{3, 0, 0}, {5, 0, 0}, {5, 3, 0}, {3, 3, 0}}});
    const auto parametric = createComponent(doc, panel, "Parameterized");
    const auto placement = QString::number(plain.instance);
    const auto definition = QString::number(parametric.definition);
    auto run = [](Document &candidate, const QJsonArray &commands) {
        return executeBatch(candidate,
                            {{"apiVersion", 1},
                             {"documentId", QString::fromStdString(candidate.identity())},
                             {"expectedRevision", QString::number(candidate.revision())},
                             {"commands", commands}},
                            BatchResponse::Changes);
    };
    run(doc, {QJsonObject{{"command", "component_parameter.define"},
                          {"definition", definition},
                          {"name", "width"},
                          {"label", "Width"},
                          {"type", "length"},
                          {"mode", "input"},
                          {"expression", "1 m"}}});
    const QJsonArray prefix{QJsonObject{{"command", "component.replace"},
                                       {"body", placement},
                                       {"definition", definition}},
                            QJsonObject{{"command", "component_parameter.override"},
                                        {"body", placement},
                                        {"values", QJsonObject{{"width", 1.2}}}}};
    auto ordinary = doc;
    run(ordinary, prefix);
    const auto member = ordinary.instances().at(plain.instance)->members.rbegin()->second;
    const QJsonObject edit{{"command", "component.edit_instance"},
                           {"body", placement},
                           {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                               {"body", QString::number(member)},
                                                               {"delta", QJsonArray{.1, 0, 0}}}}}};
    auto combined = prefix;
    combined.append(edit);
    ordinary = doc;
    const auto result = run(ordinary, combined);
    const auto unique = ordinary.instances().at(plain.instance);
    check(result["componentOperations"].toArray().last().toObject()["parametersPromoted"] == true &&
              unique->overrides.empty() &&
              ordinary.definitions().at(unique->definition)->parameters->parameters[0].expression ==
                  "1.2 m",
          "Ordinary scripting still promotes the replacement placement's values");

    AssistantTask::Options options;
    options.toolMode = AssistantTask::ToolMode::CompactV1;
    options.provider = "fixture";
    options.model = "fixture";
    options.prompt = "Edit a staged component placement.";
    options.allowedCommands = {"component.replace", "component_parameter.override",
                               "component.edit_instance", "geometry.translate"};
    options.allowPlacementParameterOverrides = true;
    auto exercise = [&](const auto &call) {
        const auto draft = call(operation(doc, "transaction.begin",
                                          {{"expectedRevision", QString::number(doc.revision())}}))
                               .value("transactionId");
        auto append = [&](const char *id, int version, const QJsonArray &commands) {
            return operation(doc, "transaction.apply",
                             {{"transactionId", draft},
                              {"operationId", id},
                              {"expectedVersion", version},
                              {"commands", commands}});
        };
        const auto describe = operation(doc, "transaction.describe", {{"transactionId", draft}});
        rejects("UNSUPPORTED_CAPABILITY", [&] { call(append("combined", 0, combined)); });
        check(call(describe)["currentVersion"] == 0,
              "Refusing promotion rolls back earlier commands in the same append");
        const auto replaceAndOverride = append("replace-and-override", 0, prefix);
        check(call(replaceAndOverride)["currentVersion"] == 1 &&
                  call(replaceAndOverride)["replayed"] == true,
              "The valid prefix can be staged and retried after a rejected append");
        const auto promote = append("implicit-promotion", 1, {edit});
        rejects("UNSUPPORTED_CAPABILITY", [&] { call(promote); });
        rejects("UNSUPPORTED_CAPABILITY", [&] { call(promote); });
        const auto state = call(describe);
        check(state["currentVersion"] == 1 && state["commandCount"] == 2,
              "Refusing promotion and retrying it preserves the accepted prefix");
        return call(operation(doc, "transaction.preview",
                              {{"transactionId", draft}, {"expectedVersion", 1}}));
    };
    const auto model = path + ".sketchyup";
    saveDocument(doc, model);
    const auto original = encodeContainer(doc);
    {
        NativeAssistantSession session(doc, path + "-native");
        const auto sealed = exercise(session.backend(options).call);
        const auto staged = session.previewEdit(sealed);
        const auto binding = staged->snapshot().instances().at(plain.instance);
        check(binding->definition == parametric.definition && binding->overrides.contains("width"),
              "Private preview retains the override on the replacement placement");
        check(encodeContainer(doc) == original, "Compact native staging leaves the model unchanged");
    }
    {
        AutomationSession session({model, {}, path + "-automation"});
        AssistantTask task(session, options);
        auto tool = [&](const QString &name, const QJsonObject &arguments) {
            const auto request = task.nextRequest();
            check(request.has_value(), "Session-backed task issues a provider request");
            const auto attempt = request->value("attemptId").toString();
            AssistantReply reply;
            reply.calls.push_back({attempt, name, arguments});
            check(task.accept(attempt, reply), "Session-backed task accepts the reply");
            const auto message = task.transcript().last().toObject();
            const auto data = message["data"].toObject();
            if (message["isError"].toBool())
                throw InspectionError(data["code"].toString().toStdString(),
                                      data["message"].toString().toStdString());
            return data;
        };
        tool("assistant.load_tool_groups",
             {{"groups", QJsonArray{"components", "geometry", "parameters"}}});
        exercise([&](const QJsonObject &request) {
            return tool(request["operation"].toString(), request);
        });
        check(task.phase() == AssistantTask::Phase::PreviewReady &&
                  encodeContainer(session.document()) == original,
              "The session-backed compact task previews only the accepted prefix");
        task.cancel();
    }
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir files;
        check(files.isValid(), "Native session test directory");
        compactGrant(files.path() + "/compact-grant");
        stagedInstancePromotion(files.path() + "/staged-instance-promotion");
        for (const auto mode : {AssistantTask::ToolMode::CompactV1,
                                AssistantTask::ToolMode::LegacyV6}) {
            Fixture fixture;
            auto &doc = fixture.doc;
            auto now = AssistantTask::Clock::now();
            auto config = nativeAssistantTransactionOptions();
            config.monotonic = [&] { return now; };
            NativeAssistantSession session(
                doc, files.filePath("retry-" + QString::number(int(mode))), &fixture.selection, {}, config);
            AssistantTask::Options options;
            options.toolMode = mode;
            options.allowedCommands = {"geometry.translate"};
            const auto call = session.backend(options).call;
            const auto begin = operation(doc, "transaction.begin",
                                         {{"expectedRevision", QString::number(doc.revision())},
                                          {"ttlSeconds", 30}});
            const auto first = call(begin).value("transactionId");
            now += std::chrono::seconds(31);
            for (int attempt = 0; attempt < 2; ++attempt)
                rejects("TRANSACTION_EXPIRED", [&] {
                    call(operation(doc, "transaction.describe", {{"transactionId", first}}));
                });
            const auto next = call(begin).value("transactionId");
            const QJsonObject translate{{"command", "geometry.translate"},
                                        {"body", QString::number(fixture.body)},
                                        {"delta", QJsonArray{.1, 0, 0}}};
            call(operation(doc, "transaction.apply", {{"transactionId", next},
                                                      {"expectedVersion", 0},
                                                      {"operationId", "move"},
                                                      {"commands", QJsonArray{translate}}}));
            fixture.selection.lock(doc, fixture.body, true);
            const auto preview = operation(doc, "transaction.preview",
                                           {{"transactionId", next}, {"expectedVersion", 1}});
            for (int attempt = 0; attempt < 2; ++attempt) {
                try {
                    call(preview);
                } catch (const InspectionError &error) {
                    check(error.code() == "LOCKED_ENTITY" && error.details()["draftRetired"] == true,
                          "A locked native draft reports its retirement even after a lost reply");
                    continue;
                }
                throw std::runtime_error("Expected the locked native preview to be refused");
            }
            const auto retry = call(begin).value("transactionId");
            check(retry != next && retry != first, "Expired and refused drafts release the task");
            call(operation(doc, "transaction.abort", {{"transactionId", retry}}));
        }
        for (const auto action : {"apply", "review-expire", "expire", "cancel", "stale"}) {
            Fixture fixture;
            auto &doc = fixture.doc;
            const auto original = encodeBodies(doc.bodies());
            const auto history = doc.history().total;
            auto now = AssistantTask::Clock::now();
            const auto start = now;
            const auto wallStart = QDateTime::currentDateTimeUtc();
            auto configuration = nativeAssistantTransactionOptions();
            configuration.monotonic = [&] { return now; };
            configuration.wallClock = [&] {
                return wallStart.addMSecs(
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
            };
            NativeAssistantSession session(doc, files.path() + "/slow-" + action,
                                           &fixture.selection, {}, configuration);
            Driver driver(session, doc, {"geometry.translate"}, 900, [&] { return now; });
            now += std::chrono::seconds(30);
            const auto begun =
                driver.send("transaction.begin",
                            operation(doc, "transaction.begin",
                                      {{"expectedRevision", QString::number(doc.revision())}}));
            const auto draft = begun.value("transactionId");
            check(begun["expiresInMs"].toInteger() == 870000,
                  "Native draft lifetime is bounded by the original task deadline");
            driver.send("transaction.apply",
                        operation(doc, "transaction.apply",
                                  {{"transactionId", draft},
                                   {"expectedVersion", 0},
                                   {"operationId", "slow-edit"},
                                   {"commands",
                                    QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                           {"body", QString::number(fixture.body)},
                                                           {"delta", QJsonArray{.5, 0, 0}}}}}}));
            now = start + std::chrono::seconds(350);
            const auto inspected = driver.send(
                "transaction.inspect",
                operation(doc, "transaction.inspect",
                          {{"transactionId", draft},
                           {"request",
                            QJsonObject{{"apiVersion", 1},
                                        {"query", "document.describe"},
                                        {"documentId", QString::fromStdString(doc.identity())},
                                        {"expectedRevision", driver.last["proposedRevision"]}}}}));
            check(inspected.contains("data") && encodeBodies(doc.bodies()) == original,
                  "Private geometry remains inspectable beyond five minutes without publication");
            if (QString(action) == "apply" || QString(action) == "review-expire") {
                now = start + std::chrono::seconds(400);
                driver.send("transaction.preview",
                            operation(doc, "transaction.preview",
                                      {{"transactionId", draft}, {"expectedVersion", 1}}));
                check(driver.task->phase() == AssistantTask::Phase::PreviewReady,
                      "Slow task seals a native preview after the former deadline");
                now = start + std::chrono::seconds(QString(action) == "apply" ? 650 : 700);
                driver.task->apply();
                if (QString(action) == "review-expire") {
                    check(driver.task->result()["applied"] == false &&
                              encodeBodies(doc.bodies()) == original,
                          "An expired sealed review cannot publish even inside the task deadline");
                    continue;
                }
                check(driver.task->result()["applied"] == true &&
                          doc.history().total == history + 1,
                      "Host Apply succeeds inside the sealed preview's five-minute review window");
                doc.undo();
                check(encodeBodies(doc.bodies()) == original, "Slow task still has one-entry Undo");
            } else {
                const auto pending = driver.task->nextRequest();
                check(pending.has_value(), "Slow task can continue after five minutes");
                if (QString(action) == "expire") {
                    now = start + std::chrono::seconds(900);
                    check(!driver.task->accept(pending->value("attemptId").toString(), {}),
                          "Reply at the exact task deadline cannot execute tools");
                    check(driver.task->result()["error"].toObject()["code"] == "TIME_LIMIT" &&
                              driver.task->result()["error"]
                                  .toObject()["message"]
                                  .toString()
                                  .contains("900-second limit"),
                          "Extended task still expires at a fixed, diagnosed deadline");
                } else if (QString(action) == "cancel") {
                    driver.task->cancel();
                    check(driver.task->phase() == AssistantTask::Phase::Canceled,
                          "Cancel remains available throughout a long task");
                } else {
                    doc.move(fixture.body, {1, 0, 0});
                    driver.task->nextRequest();
                    check(driver.task->phase() == AssistantTask::Phase::Stale,
                          "Long task still rejects a changed public document");
                    doc.undo();
                }
                check(encodeBodies(doc.bodies()) == original &&
                          driver.task->result()["applied"] == false,
                      "Expired, canceled and stale long tasks never publish their draft");
                rejects("TRANSACTION_UNAVAILABLE", [&] {
                    session.execute(
                        operation(doc, "transaction.describe", {{"transactionId", draft}}));
                });
            }
        }
        {
            Fixture fixture;
            auto &doc = fixture.doc;
            const auto original = encodeBodies(doc.bodies());
            const auto history = doc.history().total;
            NativeAssistantSession session(doc, files.path() + "/face-receipts",
                                           &fixture.selection);
            Driver driver(session, doc, nativeAssistantCommands());
            const QJsonValue draft =
                driver.send("transaction.begin",
                            operation(doc, "transaction.begin",
                                      {{"expectedRevision",
                                        QString::number(doc.revision())}}))["transactionId"];
            QJsonArray profiles;
            for (int i = 0; i < 14; ++i) {
                const double x = 3.0 * i;
                profiles.append(QJsonObject{
                    {"command", "geometry.face"},
                    {"loops",
                     QJsonArray{QJsonArray{QJsonArray{x, 0, 0}, QJsonArray{x + 2, 0, 0},
                                           QJsonArray{x + 2, .02, 0}, QJsonArray{x, .02, 0}}}}});
            }
            const auto receipt =
                driver.send("transaction.apply", operation(doc, "transaction.apply",
                                                           {{"transactionId", draft},
                                                            {"expectedVersion", 0},
                                                            {"operationId", "profiles"},
                                                            {"commands", profiles}}));
            const auto faces = receipt["createdIds"].toObject()["createdFaces"].toArray();
            check(faces.size() == 14, "Each newly created profile supplies its face reference");
            QJsonArray extrusions;
            for (const auto &value : faces) {
                const auto ref = value.toObject();
                check(ref["kind"] == "face" &&
                          ref["documentId"] == QString::fromStdString(doc.identity()),
                      "Creation references are bound to this native document");
                extrusions.append(QJsonObject{{"command", "geometry.extrude_isolated"},
                                              {"body", ref["body"]},
                                              {"face", ref["id"]},
                                              {"distance", .1}});
            }
            driver.send("transaction.apply", operation(doc, "transaction.apply",
                                                       {{"transactionId", draft},
                                                        {"expectedVersion", 1},
                                                        {"operationId", "extrusions"},
                                                        {"commands", extrusions}}));
            driver.send(
                "transaction.apply",
                operation(
                    doc, "transaction.apply",
                    {{"transactionId", draft},
                     {"expectedVersion", 2},
                     {"operationId", "slats"},
                     {"commands",
                      QJsonArray{QJsonObject{
                          {"command", "geometry.array_selection"},
                          {"entities", QJsonArray{QJsonObject{{"body", faces[0].toObject()["body"]},
                                                              {"kind", "context"},
                                                              {"entity", "0"}}}},
                          {"mode", "linear"},
                          {"count", 11},
                          {"delta", QJsonArray{0, 0, .15}}}}}}));
            driver.send("transaction.preview",
                        operation(doc, "transaction.preview",
                                  {{"transactionId", draft}, {"expectedVersion", 3}}));
            check(driver.task->phase() == AssistantTask::Phase::PreviewReady &&
                      driver.task->result()["providerTurns"] == 5 &&
                      encodeBodies(doc.bodies()) == original,
                  "Fourteen profiles extrude and array in five turns without topology rediscovery");
            driver.task->apply();
            const auto measured =
                measureEntity(doc, {doc.bodies().rbegin()->first, SelectionKind::Body, 0});
            check(driver.task->result()["applied"] == true && doc.bodies().size() == 26 &&
                      doc.history().total == history + 1 && measured.world.bounds &&
                      std::abs(measured.world.bounds->high.z - 1.75) < 1e-6,
                  "Native assistant array creates exactly eleven copies at the requested spacing");
            doc.undo();
            check(encodeBodies(doc.bodies()) == original,
                  "One undo restores the pre-assistant model");
        }
        {
            Fixture fixture;
            auto &doc = fixture.doc;
            const auto bytes = encodeContainer(doc);
            const auto originalBodies = encodeBodies(doc.bodies());
            const auto stamp = doc.saveStamp();
            const auto history = doc.history().total;
            NativeAssistantSession session(doc, files.path() + "/apply", &fixture.selection);
            Driver driver(session, doc);
            check(session.state().value("selectionAvailable") == true &&
                      driver.last.value("data").toObject().value("items").toArray().size() == 1,
                  "Actual native selection enters initial context");
            const auto diagnostic =
                driver
                    .send("geometry.diagnose",
                          query(doc, "geometry.diagnose",
                                {{"target", inspectionReference(doc, fixture.body)}}))["data"]
                    .toObject();
            check(diagnostic["solidStatus"] == "topology_blocked" &&
                      diagnostic["findings"].toArray()[0].toObject()["count"] == 4 &&
                      doc.isCurrentSnapshot(stamp) && encodeContainer(doc) == bytes,
                  "Assistant tools expose identical immutable open-boundary diagnostics");
            const auto sealed = driver.stage(fixture.body);
            const auto pinned = session.previewEdit(sealed);
            check(encodeContainer(doc) == bytes && doc.isCurrentSnapshot(stamp),
                  "Private native staging leaves the same live object unchanged");
            check(pinned->baseRevision() == doc.revision() &&
                      std::abs(
                          measureEntity(pinned->snapshot(), {fixture.body, SelectionKind::Body, 0})
                              .world.bounds->low.x -
                          .5) < 1e-6,
                  "Pinned native preview contains the exact immutable proposed geometry");
            driver.task->apply();
            check(
                driver.task->result().value("applied") == true && doc.owns(stamp) &&
                    doc.history().total == history + 1 &&
                    doc.history().entries.back().metadata.assistant &&
                    doc.history().entries.back().metadata.request.find("half a metre") !=
                        std::string::npos,
                "Durable native publication preserves existing history and adds one labeled undo");
            const auto committed = encodeContainer(doc);
            driver.task->apply();
            check(encodeContainer(doc) == committed && doc.history().total == history + 1,
                  "Repeated host Apply does not replay publication");
            doc.undo();
            check(encodeBodies(doc.bodies()) == originalBodies,
                  "Native undo uses existing document history");
            check(std::abs(measureEntity(doc, {fixture.body, SelectionKind::Body, 0})
                               .world.bounds->low.x) < 1e-6,
                  "Native undo restores original position");
            doc.redo();
            check(
                std::abs(
                    measureEntity(doc, {fixture.body, SelectionKind::Body, 0}).world.bounds->low.x -
                    .5) < 1e-6,
                "Native redo restores the committed edit");
            check(std::abs(measureEntity(pinned->snapshot(), {fixture.body, SelectionKind::Body, 0})
                               .world.bounds->low.x -
                           .5) < 1e-6,
                  "Pinned preview stays immutable after live undo and redo");
            session.close();
            rejects("SCOPE_CLOSED", [&] { session.state(); });
        }
        {
            Fixture fixture;
            NativeAssistantSession session(fixture.doc, files.path() + "/stale",
                                           &fixture.selection);
            Driver driver(session, fixture.doc);
            const auto sealed = driver.stage(fixture.body);
            const auto pinned = session.previewEdit(sealed);
            fixture.doc.move(fixture.body, {0, 2, 0});
            const auto human = encodeContainer(fixture.doc);
            driver.task->apply();
            check(driver.task->phase() == AssistantTask::Phase::Stale &&
                      encodeContainer(fixture.doc) == human &&
                      driver.task->result().value("applied") == false,
                  "Manual native edit wins over sealed preview");
            rejects("TRANSACTION_NOT_PENDING", [&] { session.previewEdit(sealed); });
            check(pinned->baseRevision() + 1 == fixture.doc.revision(),
                  "Previously pinned immutable data cannot bypass stale publication checks");
        }
        {
            Fixture fixture;
            NativeAssistantSession session(fixture.doc, files.path() + "/lock", &fixture.selection);
            Driver driver(session, fixture.doc);
            const auto sealed = driver.stage(fixture.body);
            const auto before = encodeContainer(fixture.doc);
            fixture.selection.lock(fixture.doc, fixture.body, true);
            auto commit = operation(fixture.doc, "transaction.commit",
                                    {{"requestId", sealed.value("requestId")},
                                     {"payloadHash", sealed.value("payloadHash")}});
            commit["documentId"] = "another-document";
            rejects("WRONG_DOCUMENT", [&] { session.execute(commit); });
            commit["documentId"] = QString::fromStdString(fixture.doc.identity());
            commit["extra"] = true;
            rejects("INVALID_REQUEST", [&] { session.execute(commit); });
            commit.remove("extra");
            commit["operation"] = "transaction.status";
            check(session.execute(commit).value("status") == "pending",
                  "Rejected malformed native commit does not retire a valid sealed proposal");
            rejects("LOCKED_ENTITY", [&] { session.previewEdit(sealed); });
            driver.task->apply();
            driver.task->reconcile();
            check(driver.task->result().value("applied") == false &&
                      encodeContainer(fixture.doc) == before,
                  "Temporary native locks added after sealing prevent publication");
        }
        {
            Fixture fixture;
            bool busy{};
            NativeAssistantSession session(fixture.doc, files.path() + "/busy", &fixture.selection,
                                           [&] { return busy; });
            busy = true;
            rejects("EDITOR_BUSY", [&] {
                session.execute(
                    operation(fixture.doc, "transaction.begin",
                              {{"expectedRevision", QString::number(fixture.doc.revision())}}));
            });
            check(session.state().value("busy") == true, "Native gesture state is explicit");
            busy = false;
            Driver driver(session, fixture.doc);
            driver.stage(fixture.body);
            const auto bytes = encodeContainer(fixture.doc);
            driver.task->cancel();
            check(encodeContainer(fixture.doc) == bytes &&
                      driver.task->phase() == AssistantTask::Phase::Canceled,
                  "Discard never mutates native model");
            rejects("UNSUPPORTED_CAPABILITY",
                    [&] { session.execute(operation(fixture.doc, "document.save")); });
            auto foreign = std::async(std::launch::async,
                                      [&] { rejects("WRONG_THREAD", [&] { session.state(); }); });
            foreign.get();
            fixture.doc = decodeContainer(bytes);
            rejects("SCOPE_CLOSED", [&] { session.state(); });
            rejects("SCOPE_CLOSED",
                    [&] { session.execute(query(fixture.doc, "document.describe")); });
        }
        {
            Fixture fixture;
            const auto before = encodeContainer(fixture.doc);
            const auto history = fixture.doc.history().total;
            bool armed{};
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (armed && phase == OutcomeStore::Phase::AfterRename) {
                    armed = false;
                    throw std::runtime_error("Injected native publication uncertainty");
                }
            };
            NativeAssistantSession session(fixture.doc, files.path() + "/uncertain",
                                           &fixture.selection, {}, options);
            Driver driver(session, fixture.doc);
            driver.stage(fixture.body);
            armed = true;
            driver.task->apply();
            check(driver.task->phase() == AssistantTask::Phase::OutcomeUnknown &&
                      driver.task->result().value("applied").isNull() && session.uncertain() &&
                      encodeContainer(fixture.doc) == before,
                  "Unknown native durability is not reported as success or non-commit");
            rejects("OUTCOME_UNKNOWN", [&] { session.close(); });
            driver.task->reconcile();
            check(driver.task->result().value("applied") == true && !session.uncertain() &&
                      fixture.doc.history().total == history + 1,
                  "Native reconciliation publishes durable candidate once without replay");
            driver.task->apply();
            check(fixture.doc.history().total == history + 1,
                  "Apply retry after reconciliation preserves one undo");
        }
        {
            Fixture fixture;
            TransactionCoordinator actor(TransactionCoordinator::BorrowedDocument{fixture.doc},
                                         files.path() + "/borrowed");
            fixture.doc = decodeContainer(encodeContainer(fixture.doc));
            rejects("SCOPE_CLOSED", [&] { actor.document(); });
        }
        std::cout << "Native borrowed-document staging, preview, undo, selection, staleness, scope "
                     "and reconciliation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
