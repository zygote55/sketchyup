#include "automation/native_assistant_session.hpp"
#include "automation/inspection_validation.hpp"
#include "automation/native_assistant_grant.hpp"
#include <QJsonDocument>
#include <QScopeGuard>
#include <utility>
namespace sketchy {
namespace {
[[noreturn]] void fail(const char *code, const char *message) {
    throw InspectionError(code, message);
}
TransactionDispatcher::Limits draftLimits(const TransactionCoordinator::Options &options) {
    TransactionDispatcher::Limits limits;
    limits.maximumTtlSeconds = options.staging.maximumTtlSeconds;
    return limits;
}
} // namespace
using assistant_detail::NativeAssistantGrant;

struct NativeAssistantSession::TaskGrant {
    TaskGrant(const AssistantTask::Options &options, const Document &document,
              const Selection *selection)
        : policy(options, document, selection) {}

    NativeAssistantGrant policy;
    QString draft, sealedDraft, requestId, payloadHash, retiredDraft;
    std::optional<InspectionError> retirement;
    QJsonObject abortReceipt;

    void retire(const InspectionError &error, const QJsonObject &receipt) {
        retiredDraft = std::exchange(draft, {});
        const bool unsealed = retiredDraft != sealedDraft;
        retirement = assistant_detail::retiredNativeDraft(error, retiredDraft, unsealed);
        if (unsealed)
            policy.releaseOverride(retiredDraft);
        abortReceipt = receipt;
    }
};

TransactionCoordinator::Options nativeAssistantTransactionOptions() {
    TransactionCoordinator::Options options;
    options.staging.maximumTtlSeconds = maximumTrustedStagingTtlSeconds;
    return options;
}
QStringList nativeAssistantCommands() {
    return {"assert.measurement",
            "assembly.roof",
            "assembly.stairs",
            "assembly.table",
            "assembly.cabinet",
            "assembly.site_place",
            "assembly.room",
            "assembly.room.adopt_hosted",
            "assembly.window.resize",
            "geometry.face",
            "geometry.rectangle",
            "geometry.circle",
            "geometry.polygon",
            "geometry.polyline",
            "geometry.wire",
            "geometry.extrude_isolated",
            "geometry.offset",
            "geometry.sweep",
            "geometry.intersect",
            "geometry.boolean",
            "geometry.reverse_faces",
            "geometry.orient_faces",
            "geometry.edge_appearance",
            "geometry.trim",
            "geometry.split",
            "geometry.outer_shell",
            "geometry.push_pull",
            "geometry.translate",
            "geometry.transform_selection",
            "geometry.array_selection",
            "entity.position",
            "entity.dimensions",
            "entity.properties",
            "group.create",
            "group.selection",
            "component.create",
            "component.instance",
            "component.make_unique",
            "component.edit_instance",
            "component.attach",
            "component.bind",
            "component.detach",
            "material.assign",
            "material.color",
            "material.create",
            "material.edit"};
}
NativeAssistantSession::NativeAssistantSession(Document &document, const QString &outcomes,
                                               const Selection *selection,
                                               std::function<bool()> busy,
                                               TransactionCoordinator::Options options)
    : document_(document), scope_(document.saveStamp()), selection_(selection),
      busy_(std::move(busy)),
      actor_(TransactionCoordinator::BorrowedDocument{document}, outcomes, options),
      transactions_(actor_, draftLimits(options), options.monotonic) {}
NativeAssistantSession::~NativeAssistantSession() {
    try {
        close();
    } catch (...) {
        // Durable outcomes remain in the journal, even after native scope closure.
    }
}
void NativeAssistantSession::checkScope() const {
    if (std::this_thread::get_id() != owner_)
        fail("WRONG_THREAD", "Native assistant requires the document owner thread");
    if (closed_ || !document_.owns(scope_))
        fail("SCOPE_CLOSED", "The native document session has closed or been replaced");
}
AssistantBackend NativeAssistantSession::backend() {
    checkScope();
    return {[this](const QJsonObject &request) { return execute(request); },
            [this] { return state(); }};
}
AssistantBackend NativeAssistantSession::backend(const AssistantTask::Options &options) {
    checkScope();
    auto grant = std::make_shared<TaskGrant>(options, document_, selection_);
    return {[this, grant](const QJsonObject &request) { return execute(request, grant.get()); },
            [this] { return state(); }};
}
QJsonObject NativeAssistantSession::state() const {
    checkScope();
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(document_.identity())},
            {"revision", QString::number(document_.revision())},
            {"dirty", document_.dirty()},
            {"outcomeUncertain", actor_.uncertain()},
            {"selectionAvailable", selection_ != nullptr},
            {"viewAvailable", false},
            {"saveAvailable", false},
            {"busy", busy_ && busy_()}};
}
bool NativeAssistantSession::uncertain() const {
    checkScope();
    return actor_.uncertain();
}
QJsonObject NativeAssistantSession::execute(const QJsonObject &request) {
    return execute(request, nullptr);
}
QJsonObject NativeAssistantSession::execute(const QJsonObject &request, TaskGrant *grant) {
    checkScope();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Native assistant dispatch cannot reenter itself");
    active_ = true;
    const auto reset = qScopeGuard([this] { active_ = false; });
    const auto bytes = QJsonDocument(request).toJson(QJsonDocument::Compact);
    if (bytes.size() > transactionRequestBytes)
        fail("LIMIT_EXCEEDED", "Native request exceeds its byte budget");
    checkAutomationDepth(bytes);
    if (request.contains("query") == request.contains("operation"))
        fail("INVALID_REQUEST", "Use exactly one native request discriminator");
    auto *policy = grant ? &grant->policy : nullptr;
    if (request.contains("query")) {
        NativeAssistantGrant::authorizeQuery(policy, request, false);
        return inspection_.execute(document_, request,
                                   NativeAssistantGrant::querySelection(policy, request, selection_));
    }
    const auto operation = request.value("operation").toString();
    if (!operation.startsWith("transaction."))
        fail("UNSUPPORTED_CAPABILITY",
             "Native assistant does not expose file or process operations");
    if (request["apiVersion"] != 1)
        fail("UNSUPPORTED_VERSION", "Transactions require API version 1");
    if (busy_ && busy_() && operation != "transaction.abort" && operation != "transaction.cancel" &&
        operation != "transaction.status" && operation != "transaction.reconcile")
        fail("EDITOR_BUSY",
             "Finish the current modeling gesture before staging or applying changes");
    if (grant) {
        if (request.contains("transactionId") &&
            (grant->draft.isEmpty() || request["transactionId"] != grant->draft)) {
            if (!grant->retiredDraft.isEmpty() && request["transactionId"] == grant->retiredDraft &&
                request["documentId"] == QString::fromStdString(document_.identity())) {
                if (operation == "transaction.abort" && !grant->abortReceipt.isEmpty())
                    return grant->abortReceipt;
                throw *grant->retirement;
            }
            fail("TRANSACTION_UNAVAILABLE", "Native request targets another task's draft");
        }
        if (operation == "transaction.begin" &&
            (!grant->draft.isEmpty() || !grant->sealedDraft.isEmpty()))
            fail("STAGE_LIMIT", "A native assistant task owns at most one draft");
        if ((operation == "transaction.commit" || operation == "transaction.cancel" ||
             operation == "transaction.status") &&
            (grant->requestId.isEmpty() || request["requestId"] != grant->requestId ||
             request["payloadHash"] != grant->payloadHash))
            fail("TRANSACTION_UNAVAILABLE", "Native request requires this task's reviewed proposal");
    }
    if (operation == "transaction.inspect")
        NativeAssistantGrant::authorizeQuery(policy, request["request"].toObject(), true);
    const auto draftId = request["transactionId"].toString();
    const bool ownsDraft = grant && !draftId.isEmpty() && draftId == grant->draft;
    const auto validateDraftRequest = [&] {
        static const auto catalog = transactionCatalog();
        for (const auto &entry : catalog)
            if (entry.toObject().value("name") == operation) {
                inspection_detail::validateParameters(
                    request, entry.toObject().value("parameters").toObject());
                if (request["documentId"] != QString::fromStdString(document_.identity()))
                    fail("WRONG_DOCUMENT", "Native transaction targets another document");
                return;
            }
        fail("UNSUPPORTED_CAPABILITY", "The native assistant exposes registered transactions");
    };
    if (operation == "transaction.commit") {
        validateDraftRequest();
        const auto id = request.value("requestId").toString();
        const auto hash = request.value("payloadHash").toString();
        if (actor_.status(id, hash).value("status") == "pending") {
            try {
                validatePolicy(*actor_.previewEdit(id, hash));
            } catch (const InspectionError &error) {
                if (error.code() == "LOCKED_ENTITY")
                    actor_.cancel(id, hash);
                throw;
            }
        }
    }
    const auto dispatch = [this, policy](const QJsonObject &call) {
        return transactions_.execute(
            call, InspectionSurface::Shared,
            policy && policy->compact() ? InstanceEditPolicy::RejectImplicitPromotion
                                      : InstanceEditPolicy::AllowImplicitPromotion);
    };
    const QJsonObject abort{{"apiVersion", 1}, {"operation", "transaction.abort"},
                            {"documentId", request["documentId"]}, {"transactionId", draftId}};
    const QJsonObject retiredReceipt{{"status", "aborted"}, {"transactionId", draftId}};
    const auto guardedDispatch = [&](const QJsonObject &call) {
        if (ownsDraft && call == request) {
            validateDraftRequest();
            const auto &draft = transactions_.get(draftId);
            if (draft.stage && operation != "transaction.abort") {
                try {
                    validatePolicy(*draft.stage->proposal(document_, draft.stageId, false));
                } catch (const InspectionError &error) {
                    if (error.code() == "LOCKED_ENTITY") {
                        transactions_.retire(draftId);
                        grant->retire(error, retiredReceipt);
                        throw *grant->retirement;
                    }
                    throw;
                }
            }
        }
        return dispatch(call);
    };
    QJsonObject result;
    try {
        result = operation == "transaction.apply"
                     ? NativeAssistantGrant::apply(policy, request, guardedDispatch)
                     : guardedDispatch(request);
    } catch (const InspectionError &error) {
        if (ownsDraft && grant->draft == draftId) {
            const auto found = transactions_.drafts_.find(draftId);
            if (found != transactions_.drafts_.end() && !found->second.sealed.isEmpty())
                grant->sealedDraft = draftId;
            if (error.code() == "TRANSACTION_EXPIRED" ||
                (found == transactions_.drafts_.end() &&
                 (error.code() == "TRANSACTION_UNAVAILABLE" || error.code() == "STALE_REVISION"))) {
                // An expiry during preparation can leave the private stage in the dispatcher.
                transactions_.retire(draftId);
                const auto retirement = error.code() == "TRANSACTION_UNAVAILABLE"
                                            ? InspectionError("TRANSACTION_EXPIRED",
                                                              "The native draft has retired")
                                            : error;
                grant->retire(retirement, retiredReceipt);
                throw *grant->retirement;
            }
        }
        throw;
    }
    if (grant && operation == "transaction.begin")
        grant->draft = result["transactionId"].toString();
    if (ownsDraft && operation == "transaction.abort" && result["status"] == "aborted")
        grant->retire(InspectionError("TRANSACTION_EXPIRED", "The native draft was aborted"), result);
    if (operation == "transaction.preview") {
        const auto id = result["requestId"].toString();
        const auto hash = result["payloadHash"].toString();
        if (ownsDraft)
            grant->sealedDraft = draftId;
        try {
            validatePolicy(*actor_.previewEdit(id, hash));
        } catch (const InspectionError &error) {
            if (error.code() == "LOCKED_ENTITY") {
                if (!grant) {
                    actor_.cancel(id, hash);
                    throw;
                }
                const auto receipt = dispatch(abort);
                if (receipt["status"] != "aborted")
                    fail("OUTCOME_UNKNOWN", "Native lock cleanup did not confirm an abort");
                grant->retire(error, receipt);
                throw *grant->retirement;
            }
            throw;
        }
        if (grant) {
            grant->requestId = id;
            grant->payloadHash = hash;
        }
    }
    return result;
}
std::shared_ptr<const Document::PreparedEdit>
NativeAssistantSession::previewEdit(const QJsonObject &sealed) {
    checkScope();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Cannot acquire preview during native dispatch");
    auto edit = actor_.previewEdit(sealed.value("requestId").toString(),
                                   sealed.value("payloadHash").toString());
    validatePolicy(*edit);
    return edit;
}
void NativeAssistantSession::validatePolicy(const Document::PreparedEdit &edit) const {
    validateNativeAssistantEdit(document_, selection_, edit);
}
void validateNativeAssistantEdit(const Document &document_, const Selection *selection_,
                                 const Document::PreparedEdit &edit) {
    if (!selection_)
        return;
    const auto &after = edit.snapshot();
    Edit metadata;
    appendSceneMetadataChanges(metadata, document_, after);
    auto affected = hostedEditingContexts(metadata);
    for (const auto &change : metadata.instances)
        if (change.before && change.after && change.before->overrides != change.after->overrides &&
            selection_->locked(document_, change.root))
            fail("LOCKED_ENTITY", "The proposed parameter override affects a locked placement");
    for (const auto &change : metadata.definitions)
        if (change.before && change.after && change.before->glue != change.after->glue)
            for (const auto &[root, instance] : document_.instances())
                if (instance->definition == change.id)
                    affected.insert(root);
    for (auto id : affected)
        if ((document_.bodies().contains(id) && selection_->locked(document_, id)) ||
            (after.bodies().contains(id) && selection_->locked(after, id)))
            fail("LOCKED_ENTITY",
                 "The proposed attachment or glue change affects a locked native entity");

    for (const auto &[id, before] : document_.bodies()) {
        const bool exists = after.bodies().contains(id);
        const bool changed = !exists || *before != *after.bodies().at(id) ||
                             document_.worldTransform(id) != after.worldTransform(id);
        if (changed && selection_->locked(document_, id))
            fail("LOCKED_ENTITY", "The proposed change affects a locked native entity");
    }
    for (const auto &[id, body] : after.bodies())
        if (!document_.bodies().contains(id) && selection_->locked(after, id))
            fail("LOCKED_ENTITY", "The proposed change adds geometry under a locked native entity");
}
void NativeAssistantSession::close() {
    if (std::this_thread::get_id() != owner_)
        fail("WRONG_THREAD", "Native assistant requires the document owner thread");
    if (closed_)
        return;
    checkScope();
    if (active_)
        fail("REENTRANT_TRANSACTION", "Cannot close during native dispatch");
    if (actor_.uncertain())
        fail("OUTCOME_UNKNOWN", "Reconcile the native publication before closing its session");
    transactions_.clear();
    inspection_.clear();
    closed_ = true;
}
} // namespace sketchy
