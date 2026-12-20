#include "app/assistant_panel.hpp"
#include "app/interface_preferences.hpp"
#include "app/unit_display.hpp"
#include "automation/commands.hpp"
#include "automation/component_parameter_commands.hpp"
#include "automation/entity_info.hpp"
#include "automation/native_proposal.hpp"
#include "automation/proposal_comparison.hpp"
#include "integrations/chatgpt_auth.hpp"
#include "integrations/credential_store.hpp"
#include "integrations/ollama_provider.hpp"
#include "integrations/openai_provider.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QUuid>
#include <utility>
#include <QVBoxLayout>
namespace sketchy {
namespace {
using Phase = AssistantTask::Phase;
using Pair = NativeProposalService::Pair;

Pair sealedPair(const QJsonObject &result) {
    const auto sealed = result.value("preview").toObject();
    return {sealed.value("requestId").toString(), sealed.value("payloadHash").toString()};
}

bool validPair(const Pair &pair) {
    return !pair.requestId.isEmpty() && !pair.payloadHash.isEmpty();
}

class ReviewButton final : public QPushButton {
  public:
    ReviewButton(const QString &text, const QString &name) : QPushButton(text) {
        setObjectName(name);
    }
    void onReview(QObject &owner, std::function<Pair()> displayed,
                  std::function<void(const Pair &)> action) {
        this->displayed = std::move(displayed);
        connect(this, &QPushButton::pressed, &owner, [this] {
            if (!pointerDown)
                pressed = this->displayed();
        });
        connect(this, &QPushButton::clicked, &owner, [this, action] {
            const auto pair = pressed;
            if (!pointerDown)
                pressed = {};
            action(pair);
        });
    }

  protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            pointerDown = true;
            pressed = displayed();
        }
        QPushButton::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        QPushButton::mouseReleaseEvent(event);
        if (event->button() == Qt::LeftButton) {
            pointerDown = false;
            pressed = {};
        }
    }

  private:
    std::function<Pair()> displayed;
    Pair pressed;
    bool pointerDown{};
};
QLabel *label(const QString &text, const QString &name = {}) {
    auto *value = new QLabel(text);
    value->setTextFormat(Qt::PlainText);
    value->setWordWrap(true);
    value->setObjectName(name);
    value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return value;
}
QPushButton *button(const QString &text, const QString &name) {
    auto *value = new QPushButton(text);
    value->setObjectName(name);
    return value;
}
QString json(const QJsonObject &value) {
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Indented));
}
bool active(Phase phase) {
    return phase == Phase::Ready || phase == Phase::AwaitingProvider || phase == Phase::Backoff ||
           phase == Phase::AwaitingClarification || phase == Phase::PreviewReady ||
           phase == Phase::OutcomeUnknown;
}
QString activityName(const QString &name) {
    if (name == "report.run")
        return "Calculated model quantities";
    if (name == "assistant.ask_user")
        return "Asked for clarification";
    if (name == "transaction.begin")
        return "Started a private proposal";
    if (name == "transaction.apply")
        return "Validated changes in the private proposal";
    if (name == "transaction.preview")
        return "Sealed the proposal for review";
    if (name == "transaction.inspect")
        return "Inspected the proposed model";
    if (name == "transaction.diff")
        return "Compared proposed changes";
    if (name == "transaction.abort")
        return "Discarded private staging";
    if (name.startsWith("measure."))
        return "Measured model geometry";
    if (name == "selection.get")
        return "Inspected the current selection";
    return "Inspected model data";
}
} // namespace
struct AssistantPanel::Impl {
    AssistantPanel &owner;
    Document &document;
    Viewport &view;
    HostServices services;
    OpenAiCredentialStore credentials;
    ChatGptAuth chatgpt;
    bool pendingPlan{};
    std::unique_ptr<NativeProposalService> proposals;
    std::unique_ptr<AssistantNetworkProvider> provider;
    Document::SaveStamp pendingScope;
    std::shared_ptr<const Document::PreparedEdit> preview;
    std::optional<AssistantTask::Options> pending;
    QString pendingProvider, error, shownQuestion, lastResult, taskPrompt;
    bool pendingDirect{}, taskDirect{}, fenced{}, refreshing{}, embeddedReserved{};
    bool taskPlacementOverride{};
    bool externalAvailable{};
    Pair embeddedPair, externalPair;
    QString externalMessage;
    std::shared_ptr<const Document::PreparedEdit> externalEdit;
    int externalOffset{};
    std::optional<int> nextExternalOffset;
    QWidget *externalCard{};
    QLabel *externalHeading{}, *externalState{}, *externalDetails{};
    QPlainTextEdit *externalMeasurements{};
    ReviewButton *externalApply{}, *externalDiscard{};
    QPushButton *externalRetry{}, *externalPrevious{}, *externalNext{};
    QPointer<QDialog> setup, consent;
    QLabel *chip{}, *state{}, *contextLabel{}, *summary{}, *measure{}, *setupStatus{},
        *requestLabel{}, *explanationHeading{};
    QWidget *setupCard{}, *taskControls{}, *questionCard{}, *banner{};
    QVBoxLayout *questionLayout{};
    QPlainTextEdit *composer{}, *activity{}, *explanation{}, *raw{};
    QCheckBox *selection{}, *context{}, *destructive{}, *shared{}, *placementOverride{},
        *activityToggle{};
    QComboBox *mode{};
    QListWidget *changes{};
    QPushButton *send{}, *stopButton{}, *undo{}, *reconcileButton{}, *settings{}, *manageUsage{};
    ReviewButton *applyButton{}, *discard{}, *refine{}, *bannerApply{}, *bannerDiscard{};
    QTimer refreshTimer;
    std::vector<Id> changedBodies;
    Impl(AssistantPanel &owner, Document &document, Viewport &view, HostServices services)
        : owner(owner), document(document), view(view), services(std::move(services)),
          credentials(&owner), chatgpt(this->services.network, &owner), refreshTimer(&owner) {
        if (!this->services.credentialExecutable.isEmpty()) {
            credentials.setExecutable(this->services.credentialExecutable);
            chatgpt.setCredentialExecutable(this->services.credentialExecutable);
        }
        owner.setObjectName("assistantContainer");
        owner.setAccessibleName("Assistant");
        owner.setMinimumWidth(240);
        owner.setFocusPolicy(Qt::StrongFocus);
        owner.setAttribute(Qt::WA_StyledBackground); // Draw the themed focus border.
        owner.setProperty("focusHalo",
                          true); // Two-tone ring where it borders the 3D canvas (D-023).
        auto *layout = new QVBoxLayout(&owner);
        layout->setContentsMargins(8, 8, 8, 8);
        chip = label({}, "assistantProvider");
        layout->addWidget(chip);
        manageUsage = button("Manage ChatGPT usage", "assistantManageUsage");
        layout->addWidget(manageUsage);
        QObject::connect(manageUsage, &QPushButton::clicked, &owner, [] {
            QDesktopServices::openUrl(QUrl("https://chatgpt.com/settings/usage"));
        });
        auto *top = new QHBoxLayout;
        auto *disclosure = button("What is sent", "assistantDisclosure");
        settings = button("Preferences…", "assistantPreferences");
        top->addWidget(disclosure);
        top->addWidget(settings);
        layout->addLayout(top);
        QObject::connect(disclosure, &QPushButton::clicked, &owner,
                         [this] { showDisclosure(false); });
        QObject::connect(settings, &QPushButton::clicked, &owner,
                         [this] { safe([this] { showSetup(); }); });
        auto *scroll = new QScrollArea;
        scroll->setAccessibleName("Assistant task");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *body = new QWidget;
        auto *bodyLayout = new QVBoxLayout(body);
        bodyLayout->setContentsMargins(0, 0, 0, 0);
        externalCard = new QWidget;
        externalCard->setObjectName("assistantExternalReview");
        auto *externalLayout = new QVBoxLayout(externalCard);
        externalLayout->setContentsMargins(0, 0, 0, 0);
        externalHeading = label("External MCP proposal");
        externalLayout->addWidget(externalHeading);
        externalState = label({}, "assistantExternalState");
        externalDetails = label({}, "assistantExternalTarget");
        externalMeasurements = new QPlainTextEdit;
        externalMeasurements->setObjectName("assistantExternalMeasurements");
        externalMeasurements->setAccessibleName("Measured proposal changes");
        externalMeasurements->setReadOnly(true);
        externalMeasurements->setTabChangesFocus(true);
        externalMeasurements->setMinimumHeight(150);
        externalMeasurements->setMaximumHeight(210);
        externalLayout->addWidget(externalState);
        externalLayout->addWidget(externalDetails);
        auto *externalActions = new QHBoxLayout;
        externalApply = new ReviewButton("&Apply", "assistantExternalApply");
        externalDiscard = new ReviewButton("&Discard", "assistantExternalDiscard");
        externalActions->addWidget(externalApply);
        externalActions->addWidget(externalDiscard);
        externalLayout->addLayout(externalActions);
        externalRetry = button("Retry cleanup", "assistantExternalRetry");
        externalLayout->addWidget(externalRetry);
        reconcileButton = button("Reconcile outcome", "assistantReconcile");
        externalLayout->addWidget(reconcileButton);
        externalLayout->addWidget(externalMeasurements);
        auto *externalPages = new QHBoxLayout;
        externalPrevious = button("Previous", "assistantExternalPrevious");
        externalNext = button("Next", "assistantExternalNext");
        externalPages->addWidget(externalPrevious);
        externalPages->addWidget(externalNext);
        externalLayout->addLayout(externalPages);
        bodyLayout->addWidget(externalCard);
        const auto externalDisplayed = [this] { return externalPair; };
        externalApply->onReview(owner, externalDisplayed,
                            [this](const Pair &pair) { safe([&] { externalAction(pair, true); }); });
        externalDiscard->onReview(owner, externalDisplayed,
                            [this](const Pair &pair) { safe([&] { externalAction(pair, false); }); });
        QObject::connect(externalRetry, &QPushButton::clicked, &owner, [this] {
            safe([this] {
                hostAction([this] {
                    const auto outcome = proposals->retryCleanup();
                    if (embeddedUncertain() && outcome.value("status") == "aborted")
                        provider->reconcile();
                });
            });
        });
        QObject::connect(externalPrevious, &QPushButton::clicked, &owner, [this] {
            safe([this] { showExternalMeasurements(std::max(0, externalOffset - 25)); });
        });
        QObject::connect(externalNext, &QPushButton::clicked, &owner, [this] {
            if (nextExternalOffset)
                safe([this] { showExternalMeasurements(*nextExternalOffset); });
        });
        setupCard = new QWidget;
        auto *setupLayout = new QVBoxLayout(setupCard);
        setupLayout->addWidget(label("Choose a provider to use the assistant. You can keep "
                                     "modeling and saving without one."));
        auto *configure = button("Set up assistant", "assistantSetup");
        setupLayout->addWidget(configure);
        QObject::connect(configure, &QPushButton::clicked, settings, &QPushButton::click);
        bodyLayout->addWidget(setupCard);
        taskControls = new QWidget;
        auto *taskLayout = new QVBoxLayout(taskControls);
        taskLayout->setContentsMargins(0, 0, 0, 0);
        state = label("Ready", "assistantState");
        taskLayout->addWidget(state);
        requestLabel = label({}, "assistantOriginalRequest");
        taskLayout->addWidget(requestLabel);
        activity = new QPlainTextEdit;
        activity->setObjectName("assistantActivity");
        activity->setReadOnly(true);
        activity->setMaximumBlockCount(300);
        activity->setMaximumHeight(110);
        explanation = new QPlainTextEdit;
        explanation->setObjectName("assistantExplanation");
        explanation->setReadOnly(true);
        explanation->setMaximumHeight(110);
        explanation->setAccessibleName("Unverified assistant explanation");
        explanationHeading = label("Assistant explanation · unverified");
        taskLayout->addWidget(explanationHeading);
        taskLayout->addWidget(explanation);
        questionCard = new QWidget;
        questionCard->setObjectName("assistantQuestion");
        questionLayout = new QVBoxLayout(questionCard);
        questionLayout->setContentsMargins(0, 0, 0, 0);
        taskLayout->addWidget(questionCard);
        summary = label({}, "assistantChangeSummary");
        taskLayout->addWidget(summary);
        changes = new QListWidget;
        changes->setObjectName("assistantChanges");
        changes->setAccessibleName("Proposed entity changes");
        changes->setMaximumHeight(140);
        taskLayout->addWidget(changes);
        measure = label({}, "assistantMeasurements");
        taskLayout->addWidget(measure);
        QObject::connect(changes, &QListWidget::currentRowChanged, &owner,
                         [this](int row) { safe([this, row] { inspect(row); }); });
        auto *actions = new QHBoxLayout;
        applyButton = new ReviewButton("Apply", "assistantApply");
        discard = new ReviewButton("Discard", "assistantDiscard");
        refine = new ReviewButton("Refine / re-plan", "assistantRefine");
        actions->addWidget(applyButton);
        actions->addWidget(discard);
        layout->addLayout(actions);
        layout->addWidget(refine);
        undo = button("Undo assistant change", "assistantUndo");
        taskLayout->addWidget(undo);
        const auto embeddedDisplayed = [this] { return embeddedPair; };
        applyButton->onReview(owner, embeddedDisplayed,
                            [this](const Pair &pair) { safe([&] { applyEmbedded(pair); }); });
        discard->onReview(owner, embeddedDisplayed,
                            [this](const Pair &pair) { safe([&] { stopEmbedded(pair); }); });
        QObject::connect(reconcileButton, &QPushButton::clicked, &owner,
                         [this] { safe([this] { reconcile(); }); });
        refine->onReview(owner, embeddedDisplayed, [this](const Pair &pair) {
            safe([&] {
                stopEmbedded(pair);
                this->owner.focusComposer();
            });
        });
        QObject::connect(undo, &QPushButton::clicked, &owner, [this] {
            safe([this] {
                if (!undoCurrent())
                    throw std::runtime_error(
                        "Other edits followed this task; use History to inspect them.");
                this->document.undo();
                this->view.refresh();
                emit this->owner.modelChanged();
                refresh();
            });
        });
        activityToggle = new QCheckBox("Show validated steps");
        taskLayout->addWidget(activityToggle);
        taskLayout->addWidget(activity);
        QObject::connect(activityToggle, &QCheckBox::toggled, &owner,
                         [this](bool shown) { activity->setVisible(shown); });
        auto *diagnostics = new QCheckBox("Show raw activity");
        taskLayout->addWidget(diagnostics);
        raw = new QPlainTextEdit;
        raw->setObjectName("assistantRawActivity");
        raw->setReadOnly(true);
        raw->setMaximumHeight(180);
        raw->hide();
        taskLayout->addWidget(raw);
        QObject::connect(diagnostics, &QCheckBox::toggled, raw, &QWidget::setVisible);
        bodyLayout->addWidget(taskControls);
        bodyLayout->addStretch();
        scroll->setWidget(body);
        layout->insertWidget(2, scroll, 1);
        selection = new QCheckBox("Attach selection (up to 7 entities)");
        selection->setObjectName("assistantSelectionContext");
        selection->setChecked(true);
        context = new QCheckBox("Attach editing context");
        context->setObjectName("assistantEditingContext");
        context->setChecked(true);
        layout->addWidget(selection);
        layout->addWidget(context);
        contextLabel = label({}, "assistantContext");
        layout->addWidget(contextLabel);
        composer = new QPlainTextEdit;
        composer->setObjectName("assistantComposer");
        composer->setPlaceholderText("Ask or describe a change…");
        composer->setAccessibleName("Assistant request");
        // Tab moves on to the request options and Send; it would otherwise stay in the editor.
        composer->setTabChangesFocus(true);
        composer->setMinimumHeight(48);
        composer->setMaximumHeight(80);
        layout->addWidget(composer);
        mode = new QComboBox;
        mode->setObjectName("assistantMode");
        mode->addItems({"Preview first", "Apply directly"});
        layout->addWidget(mode);
        placementOverride = new QCheckBox("Preview one placement override");
        placementOverride->setObjectName("assistantAllowPlacementOverride");
        placementOverride->setAccessibleDescription(
            "Share parameter values with the provider for one placement override request. "
            "Review the preview and select Apply to publish.");
        placementOverride->setToolTip(placementOverride->accessibleDescription());
        layout->addWidget(placementOverride);
        destructive = new QCheckBox("Allow deleting entities for this request");
        destructive->setObjectName("assistantAllowDeletion");
        shared = new QCheckBox("Allow shared-definition edits for this request");
        shared->setObjectName("assistantAllowShared");
        bodyLayout->insertWidget(bodyLayout->count() - 1, destructive);
        bodyLayout->insertWidget(bodyLayout->count() - 1, shared);
        auto *bottom = new QHBoxLayout;
        send = button("Send", "assistantSend");
        stopButton = button("Stop", "assistantStop");
        bottom->addWidget(send);
        bottom->addWidget(stopButton);
        layout->addLayout(bottom);
        QWidget::setTabOrder(mode, placementOverride);
        QWidget::setTabOrder(placementOverride, send);
        QObject::connect(send, &QPushButton::clicked, &owner,
                         [this] { safe([this] { submit(composer->toPlainText()); }); });
        QObject::connect(stopButton, &QPushButton::clicked, &owner,
                         [this] { safe([this] { stop(); }); });
        auto *applyShortcut = new QShortcut(QKeySequence("Ctrl+Return"), &owner);
        applyShortcut->setContext(Qt::WidgetWithChildrenShortcut);
        applyShortcut->setAutoRepeat(false);
        QObject::connect(applyShortcut, &QShortcut::activated, &owner,
                         [this] { safe([this] { apply(); }); });
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), &owner);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        QObject::connect(escape, &QShortcut::activated, &owner,
                         [this] { emit this->owner.focusViewport(); });
        banner = new QWidget(&view);
        banner->setObjectName("assistantPreviewBanner");
        auto *bannerLayout = new QHBoxLayout(banner);
        bannerLayout->setContentsMargins(6, 4, 6, 4);
        bannerLayout->addWidget(label("Preview — not in your model yet"));
        bannerApply = new ReviewButton("Apply", "assistantBannerApply");
        bannerDiscard = new ReviewButton("Discard", "assistantBannerDiscard");
        bannerLayout->addWidget(bannerApply);
        bannerLayout->addWidget(bannerDiscard);
        bannerApply->onReview(owner, embeddedDisplayed,
                            [this](const Pair &pair) { safe([&] { applyEmbedded(pair); }); });
        bannerDiscard->onReview(owner, embeddedDisplayed,
                            [this](const Pair &pair) { safe([&] { stopEmbedded(pair); }); });
        banner->hide();
        refreshTimer.setInterval(100);
        QObject::connect(&refreshTimer, &QTimer::timeout, &owner, [this] {
            if (this->owner.isVisible() || proposals || pending)
                safe([this] { refresh(); });
        });
        refreshTimer.start();
        QObject::connect(&credentials, &OpenAiCredentialStore::changed, &owner,
                         [this] { safe([this] { credentialChanged(); }); });
        QObject::connect(&chatgpt, &ChatGptAuth::authorizationRequested, &owner,
                         [this](const QUrl &url) {
                             if (!QDesktopServices::openUrl(url)) {
                                 chatgpt.cancel();
                                 error = "Could not open the system browser. Check your default "
                                         "browser and try again.";
                                 refresh();
                             }
                         });
        QObject::connect(&chatgpt, &ChatGptAuth::credentialReady, &owner,
                         [this](const QByteArray &token) { safe([&] { start(token); }); });
        QObject::connect(&chatgpt, &ChatGptAuth::changed, &owner, [this] {
            // credentialReady follows changed on success, in the same event turn.
            QTimer::singleShot(0, &this->owner, [this] {
                if (pending && pendingPlan && !chatgpt.busy()) {
                    pending.reset();
                    error = chatgpt.status();
                    refresh();
                }
            });
        });
        refresh();
    }
    ~Impl() {
        refreshTimer.stop();
        delete setup.data();
        delete consent.data();
        provider.reset();
        proposals.reset();
        view.setAssistantPreview({});
        delete banner;
    }
    void safe(const std::function<void()> &fn) {
        try {
            fn();
        } catch (const std::exception &e) {
            pending.reset();
            error = QString::fromUtf8(e.what()).left(2048);
            state->setText(error);
            if (externalAvailable)
                externalState->setText(error);
            releaseIdleEmbedded();
            if (setupStatus)
                setupStatus->setText(error);
        }
    }
    QString configuredProvider() const {
        return QSettings("SketchyUp", "SketchyUp").value("assistant/provider", "OpenAI").toString();
    }
    bool usesPlan() const {
        return QSettings("SketchyUp", "SketchyUp")
                   .value("assistant/openaiAuth", "api")
                   .toString() == "chatgpt";
    }
    QString configuredModel() const {
        const QSettings s("SketchyUp", "SketchyUp");
        return configuredProvider() == "Ollama"
                   ? s.value("assistant/localModel", "qwen3:4b-instruct").toString()
                   : s.value(usesPlan() ? "assistant/chatgptModel" : "assistant/openaiModel")
                         .toString();
    }
    bool configured() const {
        return configuredProvider() != "None" && !configuredModel().isEmpty();
    }
    bool embeddedUncertain() const {
        return provider && provider->task().phase() == Phase::OutcomeUnknown;
    }
    bool uncertain() const { return proposals && proposals->uncertain(); }
    bool busy() const { return pending || (provider && active(provider->task().phase())); }
    bool gestureBusy() const {
        return view.inspectionBusy() || QApplication::activeModalWidget() ||
               (services.busy && services.busy());
    }
    void releaseIdleEmbedded() {
        if (embeddedReserved && !busy()) {
            proposals->releaseEmbedded();
            embeddedReserved = false;
        }
    }
    bool undoCurrent() const {
        if (!provider || provider->task().result().value("applied") != true || !document.canUndo())
            return false;
        const auto history = document.history(0, 1);
        return history.position &&
               document.history(history.position - 1, 1).entries.front().metadata.taskId ==
                   provider->task().result().value("taskId").toString().toStdString();
    }
    QJsonObject query(const QString &name) const {
        return {{"apiVersion", 1},
                {"documentId", QString::fromStdString(document.identity())},
                {"expectedRevision", QString::number(document.revision())},
                {"query", name}};
    }
    QString consentKey() const {
        // Existing approvals predate sharing quantities and placement values.
        return services.toolMode == AssistantTask::ToolMode::CompactV1
                   ? "assistant/consentOpenAICompactV1"
                   : "assistant/consentOpenAI";
    }
    AssistantTask::Options options(const QString &prompt) const {
        AssistantTask::Options result;
        result.prompt = prompt;
        result.provider = configuredProvider();
        result.model = configuredModel();
        result.remote = result.provider == "OpenAI";
        result.remoteContextApproved =
            !result.remote ||
            QSettings("SketchyUp", "SketchyUp").value(consentKey(), false).toBool();
        result.clarificationAvailable = true;
        result.toolMode = services.toolMode;
        result.allowReportRead = result.toolMode == AssistantTask::ToolMode::CompactV1;
        result.allowPlacementParameterOverrides =
            result.toolMode == AssistantTask::ToolMode::CompactV1 && placementOverride->isChecked();
        result.limits.seconds = 300;
        if (result.remote && usesPlan())
            result.limits = chatGptAssistantLimits();
        if (selection->isChecked()) {
            int count{};
            for (auto entity : view.selectionState().entities()) {
                if (++count > 7)
                    break;
                const auto kind = entity.kind == SelectionKind::Body   ? "body"
                                  : entity.kind == SelectionKind::Face ? "face"
                                  : entity.kind == SelectionKind::Edge ? "edge"
                                                                       : "guide";
                auto request = query("entity.describe");
                request["target"] = inspectionReference(document, entity.body, kind, entity.entity);
                result.context.append(request);
            }
        }
        if (context->isChecked()) {
            const auto id = view.selectionState().context();
            auto request = query(id ? "entity.describe" : "document.describe");
            if (id)
                request["target"] = inspectionReference(document, id);
            result.context.append(request);
        }
        result.allowedCommands = nativeAssistantCommands();
        if (result.allowPlacementParameterOverrides)
            result.allowedCommands.append("component_parameter.override");
        if (destructive->isChecked())
            result.allowedCommands.append({"geometry.delete", "geometry.erase_selection",
                                           "geometry.erase_face", "geometry.erase_edge",
                                           "component.replace", "component.bake_host",
                                           "group.explode"});
        if (shared->isChecked())
            result.allowedCommands.append({"component.edit", "component.glue"});
        return result;
    }
    NativeProposalService &proposalService() {
        if (proposals)
            return *proposals;
        const auto root =
            services.outcomeRoot.isEmpty()
                ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                      .filePath("assistant-outcomes")
                : services.outcomeRoot;
        const auto path = QDir(root).filePath(QString::fromStdString(document.identity()) + "/" +
                                              QUuid::createUuid().toString(QUuid::WithoutBraces));
        proposals = std::make_unique<NativeProposalService>(
            document, path, NativeProposalService::Options{
                services.transactions, &view.selectionState(), [this] { return gestureBusy(); }});
        return *proposals;
    }
    void submit(const QString &prompt) {
        if (busy())
            throw std::runtime_error("Stop or resolve the current assistant task first.");
        if (!configured()) {
            showSetup();
            return;
        }
        if (prompt.trimmed().isEmpty() || prompt.size() > 4096)
            throw std::runtime_error("Enter a request of 1–4096 characters.");
        if (gestureBusy())
            throw std::runtime_error("Finish the current modeling gesture or dialog first.");
        auto draftOptions = options(prompt);
        releaseIdleEmbedded();
        proposalService().reserveEmbedded();
        embeddedReserved = true;
        provider.reset();
        preview.reset();
        view.setAssistantPreview({});
        lastResult.clear();
        error.clear();
        pending = std::move(draftOptions);
        pendingScope = document.saveStamp();
        placementOverride->setChecked(false);
        pendingDirect = mode->currentIndex() == 1 && !pending->allowPlacementParameterOverrides;
        pendingProvider = pending->provider;
        pendingPlan = pending->remote && usesPlan();
        if (pending->remote && !pending->remoteContextApproved) {
            showDisclosure(true);
            refresh();
            return;
        }
        connectPending();
    }
    void connectPending() {
        if (!pending)
            return;
        if (!document.isCurrentSnapshot(pendingScope)) {
            pending.reset();
            throw std::runtime_error(
                "The model changed during setup. Send again on the current model.");
        }
        if (pendingPlan)
            chatgpt.prepare(
                QSettings("SketchyUp", "SketchyUp").value("assistant/chatgptAccount").toString(),
                pending->model);
        else if (pending->remote)
            credentials.lookup();
        else
            start({});
        refresh();
    }
    void start(QByteArray key) {
        if (!pending) {
            key.fill('\0');
            return;
        }
        if (!document.isCurrentSnapshot(pendingScope)) {
            pending.reset();
            key.fill('\0');
            throw std::runtime_error(
                "The model changed while connecting. Send again on the current model.");
        }
        auto task = std::make_unique<AssistantTask>(proposals->embeddedBackend(*pending), *pending);
        taskDirect = pendingDirect;
        taskPlacementOverride = pending->allowPlacementParameterOverrides;
        taskPrompt = pending->prompt;
        if (pendingProvider == "OpenAI")
            provider = std::make_unique<OpenAiProvider>(std::move(task), key, services.network,
                                                        nullptr, pendingPlan);
        else {
            QSettings s("SketchyUp", "SketchyUp");
            OllamaConfiguration config;
            config.endpoint =
                QUrl(s.value("assistant/localEndpoint", "http://127.0.0.1:11434").toString());
            config.model = pending->model;
            config.contextTokens = s.value("assistant/localContext", 32768).toInt();
            config.threads = s.value("assistant/localThreads", 8).toInt();
            provider = std::make_unique<OllamaProvider>(std::move(task), config, services.network);
        }
        key.fill('\0');
        pending.reset();
        destructive->setChecked(false);
        shared->setChecked(false);
        QObject::connect(
            provider.get(), &AssistantNetworkProvider::changed, &owner,
            [this] { safe([this] { refresh(); }); }, Qt::QueuedConnection);
        provider->start();
        refresh();
    }
    void credentialChanged() {
        using P = OpenAiCredentialStore::Phase;
        const auto phase = credentials.phase();
        if (phase == P::Available) {
            start(credentials.takeCredential());
            return;
        }
        if (phase == P::Working || phase == P::Idle)
            return;
        if (setupStatus)
            setupStatus->setText(
                phase == P::Stored    ? "Credential stored in the OS credential facility."
                : phase == P::Cleared ? "Credential removed."
                                      : "Credential operation did not complete. Check that the OS "
                                        "credential facility is available and unlocked.");
        if (pending) {
            pending.reset();
            error = phase == P::Missing
                        ? "No OpenAI credential stored. Open Preferences to add one."
                        : "OpenAI credential unavailable. Check the OS credential facility and try "
                          "again.";
            refresh();
        }
    }
    void showDisclosure(bool grant) {
        if (consent) {
            if (!grant) {
                consent->raise();
                return;
            }
            // Replace an informational disclosure with the actual permission card.
            delete consent.data();
        }
        auto *dialog = new QDialog(&owner);
        consent = dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName("assistantConsent");
        dialog->setWindowTitle("What is sent");
        auto *layout = new QVBoxLayout(dialog);
        layout->addWidget(label(
            "Your prompt, attached entity/context descriptions, and tool results are sent to the "
            "selected provider. Advertised tools can inspect bounded data elsewhere in this "
            "document, including names, hierarchy, geometry and properties. Removing an attachment "
            "omits its initial data; tools may still inspect the document and current selection. "
            "No screenshots or "
            "image assets are attached. Credentials are used for authentication, never included in "
            "model context. Text in models is treated as data."));
        const auto disclosed = provider ? provider->task().disclosure() : QJsonObject{};
        layout->addWidget(label((pending    ? pending->provider
                                 : provider ? disclosed.value("provider").toString()
                                            : configuredProvider()) +
                                " · " +
                                (pending    ? pending->model
                                 : provider ? disclosed.value("model").toString()
                                            : configuredModel())));
        if (provider && !pending)
            layout->addWidget(
                label("Current task initial queries: " +
                      QString::fromUtf8(QJsonDocument(disclosed.value("initialQueries").toArray())
                                            .toJson(QJsonDocument::Compact))));
        layout->addWidget(label(
            "Next request selection attachment: " +
            QString(selection->isChecked() ? "enabled (up to 7 entities)" : "off") +
            "\nEditing-context attachment: " + QString(context->isChecked() ? "enabled" : "off")));
        if (services.toolMode == AssistantTask::ToolMode::CompactV1) {
            layout->addWidget(label(
                "Read-only quantities from this model and private proposals may be sent.",
                "assistantQuantitiesDisclosure"));
            const bool allowOverride = pending ? pending->allowPlacementParameterOverrides
                                     : busy()  ? taskPlacementOverride
                                               : placementOverride->isChecked();
            layout->addWidget(label(
                allowOverride ? "Placement parameter values may be sent. The assistant can "
                                "preview one placement override. Select Apply to publish it."
                              : "Placement parameter access is off for this request.",
                "assistantPlacementDisclosure"));
        }
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        if (grant) {
            auto *allow = buttons->addButton("Allow OpenAI requests", QDialogButtonBox::AcceptRole);
            allow->setObjectName("assistantConsentAllow");
            QObject::connect(allow, &QPushButton::clicked, &owner, [this, dialog] {
                safe([this, dialog] {
                    QSettings("SketchyUp", "SketchyUp").setValue(consentKey(), true);
                    if (pending)
                        pending->remoteContextApproved = true;
                    dialog->accept();
                    connectPending();
                });
            });
            QObject::connect(dialog, &QDialog::rejected, &owner, [this] {
                pending.reset();
                refresh();
                // Send was disabled while permission was pending; return focus to it.
                send->setFocus(Qt::OtherFocusReason);
            });
        }
        QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog->resize(440, 360);
        dialog->show();
    }
    void showSetup();
    void refresh();
    void showQuestion(const QJsonObject &card);
    void showPreview(const QJsonObject &result);
    void inspect(int row);
    void refreshExternal();
    void refreshFence();
    void showExternalMeasurements(int offset);
    void hostAction(const std::function<void()> &action) {
        const auto before = document.revision();
        action();
        if (document.revision() != before) {
            view.refresh();
            emit owner.modelChanged();
        }
        refresh();
    }
    void externalAction(const Pair &pair, bool apply) {
        if (!proposals || !validPair(pair) || pair != externalPair)
            return;
        if (apply && gestureBusy()) {
            externalMessage = "Finish the current gesture or dialog, then apply again.";
            externalState->setText(externalMessage);
            return;
        }
        hostAction([&] {
            externalMessage.clear();
            try {
                if (apply)
                    proposals->apply(pair);
                else
                    proposals->discard(pair);
            } catch (const std::exception &e) {
                externalMessage = QString::fromUtf8(e.what()).left(512);
            }
        });
    }
    bool currentEmbedded(const Pair &pair) const {
        if (!provider || provider->task().phase() != Phase::PreviewReady)
            return false;
        const auto review = proposals->embeddedReview();
        return validPair(pair) && review && review->status == "pending" && review->pair == pair &&
               sealedPair(provider->task().result()) == pair;
    }
    void applyEmbedded(const Pair &pair) {
        if (!currentEmbedded(pair))
            return;
        if (gestureBusy())
            throw std::runtime_error("Finish the current gesture or dialog before applying.");
        hostAction([this] {
            provider->apply();
            if (embeddedUncertain() && !uncertain()) {
                error = provider->task().result().value("error").toObject().value("message").toString();
                provider->reconcile();
            }
        });
    }
    void apply() {
        if (externalApply->isEnabled())
            externalAction(externalPair, true);
        else
            applyEmbedded(embeddedPair);
    }
    void reconcile() {
        if (embeddedUncertain())
            hostAction([this] { provider->reconcile(); });
        else if (proposals && proposals->uncertain())
            hostAction([this] { proposals->reconcile(); });
    }
    void stopEmbedded(const Pair &pair = {}) {
        if (provider && provider->task().phase() == Phase::PreviewReady) {
            if (!currentEmbedded(pair))
                return;
        } else if (validPair(pair) || uncertain())
            return;
        pending.reset();
        credentials.cancel();
        if (chatgpt.busy())
            chatgpt.cancel();
        if (consent)
            consent->reject();
        if (provider)
            provider->cancel();
        if (preview) {
            preview.reset();
            view.setAssistantPreview({});
        }
        error.clear();
        refresh();
    }
    void stop() {
        if (externalDiscard->isEnabled())
            externalAction(externalPair, false);
        else
            stopEmbedded(embeddedPair);
    }
    bool retireForClose() {
        if (uncertain())
            return false;
        const auto pair = provider ? sealedPair(provider->task().result()) : Pair{};
        stopEmbedded(pair);
        const bool retired = !proposals || proposals->retireForClose();
        refresh();
        return retired && !uncertain() && (!proposals || !proposals->blocksClose());
    }
    void closeSession() {
        if (!retireForClose())
            throw std::runtime_error("Resolve proposal cleanup before replacing or closing this model.");
        provider.reset();
        proposals.reset();
        lastResult.clear();
        refresh();
    }
};
void AssistantPanel::Impl::showSetup() {
    if (busy())
        throw std::runtime_error(
            "Stop or finish the current task before changing provider settings.");
    if (setup) {
        setup->raise();
        return;
    }
    auto *dialog = new QDialog(&owner);
    setup = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("assistantPreferencesDialog");
    dialog->setWindowTitle("Assistant preferences");
    auto *outer = new QVBoxLayout(dialog);
    auto *scroll = new QScrollArea;
    scroll->setObjectName("assistantPreferencesScroll");
    scroll->setAccessibleName("Assistant preferences");
    scroll->setWidgetResizable(true);
    auto *body = new QWidget;
    auto *form = new QFormLayout(body);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto *providerChoice = new QComboBox;
    providerChoice->setObjectName("assistantProviderChoice");
    providerChoice->addItems({"OpenAI", "Ollama", "None"});
    providerChoice->setCurrentText(configuredProvider());
    auto *openaiModel = new QLineEdit;
    openaiModel->setObjectName("assistantOpenAIModel");
    openaiModel->setMaxLength(128);
    auto *localModel = new QLineEdit;
    localModel->setObjectName("assistantLocalModel");
    localModel->setMaxLength(128);
    auto *endpoint = new QLineEdit;
    endpoint->setObjectName("assistantLocalEndpoint");
    endpoint->setMaxLength(256);
    auto *tokens = new QSpinBox;
    tokens->setRange(4096, 65536);
    auto *threads = new QSpinBox;
    threads->setRange(1, 32);
    tokens->setAccessibleName("Context tokens");
    threads->setAccessibleName("CPU threads");
    for (auto *spin : {tokens, threads})
        if (auto *input = spin->findChild<QLineEdit *>())
            input->setAccessibleName(spin->accessibleName());
    QSettings s("SketchyUp", "SketchyUp");
    openaiModel->setText(s.value("assistant/openaiModel").toString());
    localModel->setText(s.value("assistant/localModel", "qwen3:4b-instruct").toString());
    endpoint->setText(s.value("assistant/localEndpoint", "http://127.0.0.1:11434").toString());
    tokens->setValue(s.value("assistant/localContext", 32768).toInt());
    threads->setValue(s.value("assistant/localThreads", 8).toInt());
    form->addRow("Provider", providerChoice);
    auto *authChoice = new QComboBox;
    authChoice->setObjectName("assistantOpenAIAuth");
    authChoice->addItem("ChatGPT subscription", "chatgpt");
    authChoice->addItem("API key (separate API billing)", "api");
    authChoice->setCurrentIndex(usesPlan() ? 0 : 1);
    form->addRow("OpenAI connection", authChoice);
    auto *planCard = new QWidget;
    auto *planLayout = new QVBoxLayout(planCard);
    planLayout->setContentsMargins(0, 0, 0, 0);
    planLayout->addWidget(
        label("Use your eligible ChatGPT plan for assistant requests. Sign in in your browser; the "
              "session is stored in the OS credential facility."));
    auto *accounts = new QComboBox;
    accounts->setObjectName("assistantChatGPTAccount");
    accounts->setAccessibleName("ChatGPT account");
    auto *accountLabel = label("ChatGPT account");
    accountLabel->setBuddy(accounts);
    auto fillAccounts = [this, accounts](const QString &selected) {
        QSignalBlocker block(accounts);
        accounts->clear();
        for (const auto &entry : chatgpt.accounts()) {
            const auto item = entry.toObject();
            const auto client = item.value("client_id").toString();
            accounts->addItem(item.value("email").toString() + " · " + client, client);
        }
        accounts->addItem("Add another account or workspace…", QString{});
        accounts->setCurrentIndex(std::max(0, accounts->findData(selected)));
    };
    fillAccounts(s.value("assistant/chatgptAccount").toString());
    const auto planLimits = chatGptAssistantLimits();
    planLayout->addWidget(label(
        QString("Each task is limited to %1 minutes, %2 provider turns and "
                "%3 reported tokens, including cached input.")
            .arg(planLimits.seconds / 60)
            .arg(planLimits.turns)
            .arg(QLocale().toString(qulonglong(planLimits.totalReportedTokens)))));
    planLayout->addWidget(accountLabel);
    planLayout->addWidget(accounts);
    auto *signIn = button("Continue with ChatGPT", "assistantChatGPTSignIn");
    auto *signOut = button("Sign out", "assistantChatGPTSignOut");
    auto *models = new QComboBox;
    models->setObjectName("assistantChatGPTModel");
    models->setAccessibleName("ChatGPT model");
    auto *modelLabel = label("ChatGPT model");
    modelLabel->setBuddy(models);
    const auto previousModel = s.value("assistant/chatgptModel").toString();
    if (!previousModel.isEmpty())
        models->addItem(previousModel + " (refresh to verify)", previousModel);
    auto *reload = button("Refresh available models", "assistantChatGPTModels");
    auto *cancelSignIn = button("Cancel sign-in / connection", "assistantChatGPTCancel");
    auto *planStatus = label(chatgpt.status(), "assistantChatGPTStatus");
    for (QWidget *w : std::initializer_list<QWidget *>{signIn, signOut, modelLabel, models, reload,
                                                       cancelSignIn, planStatus})
        planLayout->addWidget(w);
    auto *usage = button("Manage ChatGPT usage", "assistantChatGPTUsage");
    planLayout->addWidget(usage);
    QObject::connect(usage, &QPushButton::clicked, dialog,
                     [] { QDesktopServices::openUrl(QUrl("https://chatgpt.com/settings/usage")); });
    auto updatePlan = [this, accounts, signIn, signOut, models, reload, cancelSignIn, planStatus] {
        const bool working = chatgpt.busy();
        accounts->setEnabled(!working);
        signIn->setEnabled(!working);
        signOut->setEnabled(!working && !accounts->currentData().toString().isEmpty());
        reload->setEnabled(!working && !accounts->currentData().toString().isEmpty());
        models->setEnabled(!working);
        cancelSignIn->setEnabled(working);
        planStatus->setText(chatgpt.status());
        if (!working && !chatgpt.models().isEmpty()) {
            const auto old = models->currentData().toString();
            models->clear();
            for (const auto &entry : chatgpt.models()) {
                const auto m = entry.toObject();
                models->addItem(m.value("display_name").toString() + " · " +
                                    m.value("slug").toString(),
                                m.value("slug").toString());
            }
            auto index = models->findData(old);
            if (index < 0)
                index = models->findData("gpt-6.1-sol");
            models->setCurrentIndex(std::max(0, index));
        }
    };
    QObject::connect(&chatgpt, &ChatGptAuth::changed, dialog, updatePlan);
    QObject::connect(&chatgpt, &ChatGptAuth::registrationSaved, dialog, fillAccounts);
    QObject::connect(&chatgpt, &ChatGptAuth::connected, dialog,
                     [this, dialog, fillAccounts, updatePlan](const QString &client) {
                         fillAccounts(client);
                         updatePlan();
                         QSettings prefs("SketchyUp", "SketchyUp");
                         if (!prefs.value("assistant/chatgptWelcomed", false).toBool()) {
                             prefs.setValue("assistant/chatgptWelcomed", true);
                             auto *welcome = new QMessageBox(
                                 QMessageBox::Information, "You're using your ChatGPT plan",
                                 "Eligible assistant requests use your ChatGPT plan. You can "
                                 "manage SketchyUp's access and usage in ChatGPT Settings.",
                                 QMessageBox::Ok, dialog);
                             welcome->setAttribute(Qt::WA_DeleteOnClose);
                             welcome->button(QMessageBox::Ok)->setText("Got it");
                             welcome->open();
                         }
                     });
    QObject::connect(signIn, &QPushButton::clicked, dialog,
                     [this, accounts] { chatgpt.signIn(accounts->currentData().toString()); });
    QObject::connect(signOut, &QPushButton::clicked, dialog, [this, accounts, models] {
        models->clear();
        chatgpt.signOut(accounts->currentData().toString());
    });
    QObject::connect(reload, &QPushButton::clicked, dialog,
                     [this, accounts] { chatgpt.loadModels(accounts->currentData().toString()); });
    QObject::connect(cancelSignIn, &QPushButton::clicked, dialog, [this] { chatgpt.cancel(); });
    QObject::connect(accounts, &QComboBox::currentIndexChanged, dialog, [models, updatePlan] {
        models->clear();
        updatePlan();
        models->clear();
    });
    QObject::connect(dialog, &QDialog::finished, &owner, [this] {
        if (chatgpt.busy())
            chatgpt.cancel();
    });
    updatePlan();
    form->addRow(planCard);
    form->addRow("OpenAI model ID", openaiModel);
    auto *key = new QLineEdit;
    key->setObjectName("assistantCredential");
    key->setEchoMode(QLineEdit::Password);
    key->setMaxLength(4096);
    key->setPlaceholderText("Enter a new key to store it");
    form->addRow("OpenAI API key", key);
    auto *store = button("Store key in OS credential facility", "assistantStoreCredential");
    form->addRow(store);
    auto *clear = button("Remove stored OpenAI key", "assistantClearCredential");
    form->addRow(clear);
    setupStatus = label("Credentials are never stored in preferences or documents.",
                        "assistantCredentialStatus");
    form->addRow(setupStatus);
    QObject::connect(store, &QPushButton::clicked, dialog, [this, key] {
        safe([this, key] {
            auto value = key->text().toUtf8();
            key->clear();
            credentials.store(std::move(value));
        });
    });
    QObject::connect(clear, &QPushButton::clicked, dialog,
                     [this] { safe([this] { credentials.clear(); }); });
    QObject::connect(dialog, &QObject::destroyed, &owner, [this] { setupStatus = nullptr; });
    form->addRow("Local endpoint", endpoint);
    form->addRow("Local model", localModel);
    form->addRow("Context tokens", tokens);
    form->addRow("CPU threads", threads);
    form->addRow(
        label("Experimental local profile: Ollama 0.35.1, qwen3:4b-instruct, 32,768 context "
              "tokens, 8 CPU threads. The measured CPU corpus did not complete within five "
              "minutes. No automatic installation, model download or cloud fallback."));
    auto updateAuth = [form, authChoice, planCard, openaiModel, key, store, clear] {
        const bool plan = authChoice->currentData() == "chatgpt";
        planCard->setVisible(plan);
        form->setRowVisible(openaiModel, !plan);
        form->setRowVisible(key, !plan);
        store->setVisible(!plan);
        clear->setVisible(!plan);
    };
    QObject::connect(authChoice, &QComboBox::currentIndexChanged, dialog, updateAuth);
    updateAuth();
    scroll->setWidget(body);
    outer->addWidget(scroll);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    QObject::connect(
        buttons, &QDialogButtonBox::accepted, dialog,
        [this, dialog, providerChoice, openaiModel, localModel, endpoint, tokens, threads,
         authChoice, accounts, models] {
            safe([=, this] {
                if (busy() || chatgpt.busy())
                    throw std::runtime_error("Finish the current task before saving settings.");
                if (providerChoice->currentText() == "OpenAI" &&
                    authChoice->currentData() == "api" &&
                    !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}$")
                         .match(openaiModel->text())
                         .hasMatch())
                    throw std::runtime_error("Enter the explicit OpenAI model ID to use.");
                if (providerChoice->currentText() == "Ollama")
                    validateOllamaConfiguration({QUrl(endpoint->text()), localModel->text(),
                                                 tokens->value(), threads->value()});
                if (providerChoice->currentText() == "OpenAI" &&
                    authChoice->currentData() == "chatgpt" &&
                    (accounts->currentData().toString().isEmpty() ||
                     models->currentData().toString().isEmpty()))
                    throw std::runtime_error(
                        "Connect a ChatGPT account and select an available model.");
                QSettings prefs("SketchyUp", "SketchyUp");
                prefs.setValue("assistant/openaiAuth", authChoice->currentData());
                prefs.setValue("assistant/chatgptAccount", accounts->currentData());
                prefs.setValue("assistant/chatgptModel", models->currentData());
                prefs.setValue("assistant/provider", providerChoice->currentText());
                prefs.setValue("assistant/openaiModel", openaiModel->text());
                prefs.setValue("assistant/localModel", localModel->text());
                prefs.setValue("assistant/localEndpoint", endpoint->text());
                prefs.setValue("assistant/localContext", tokens->value());
                prefs.setValue("assistant/localThreads", threads->value());
                error.clear();
                dialog->accept();
                refresh();
            });
        });
    // D-023 (d): sized for the interface text size, and at least as wide as its widest row (the
    // Store button's text at 200%), which the scroll area would otherwise cut off.
    const auto percent = interfaceTextPercent();
    const auto margins = outer->contentsMargins();
    const int needed = body->minimumSizeHint().width() + margins.left() + margins.right() +
                       2 * scroll->frameWidth() +
                       dialog->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, scroll);
    dialog->resize(
        std::max(interfaceExtent(500, percent), needed),
        std::min(interfaceExtent(620, percent), dialog->screen()->availableGeometry().height()));
    dialog->show();
}
void AssistantPanel::Impl::showQuestion(const QJsonObject &card) {
    const auto id = card.value("id").toString();
    if (id == shownQuestion)
        return;
    shownQuestion = id;
    while (auto *item = questionLayout->takeAt(0)) {
        if (item->widget()) {
            item->widget()->hide();
            item->widget()->deleteLater();
        }
        delete item;
    }
    questionCard->setVisible(!id.isEmpty());
    if (id.isEmpty())
        return;
    questionLayout->addWidget(label(card.value("question").toString()));
    for (const auto &value : card.value("choices").toArray()) {
        const auto choice = value.toObject();
        auto *answer = button(QString(choice.value("label").toString()).replace("&", "&&"),
                              "assistantAnswer_" + choice.value("id").toString());
        questionLayout->addWidget(answer);
        QObject::connect(answer, &QPushButton::clicked, &owner, [this, id, choice] {
            safe([this, id, choice] {
                provider->answer(id, choice.value("id").toString());
                refresh();
            });
        });
    }
    if (card.value("allowFreeText") == true) {
        auto *text = new QLineEdit;
        text->setObjectName("assistantAnswerText");
        text->setMaxLength(1024);
        questionLayout->addWidget(text);
        auto *answer = button("Answer", "assistantAnswerTextSend");
        questionLayout->addWidget(answer);
        QObject::connect(answer, &QPushButton::clicked, &owner, [this, id, text] {
            safe([this, id, text] {
                provider->answer(id, {}, text->text());
                refresh();
            });
        });
        auto *pick = button("Use current viewport selection", "assistantAnswerPick");
        questionLayout->addWidget(pick);
        QObject::connect(pick, &QPushButton::clicked, &owner, [this, id] {
            safe([this, id] {
                QJsonArray selected;
                for (auto entity : view.selectionState().entities()) {
                    const auto kind = entity.kind == SelectionKind::Body   ? "body"
                                      : entity.kind == SelectionKind::Face ? "face"
                                      : entity.kind == SelectionKind::Edge ? "edge"
                                                                           : "guide";
                    selected.append(
                        inspectionReference(document, entity.body, kind, entity.entity));
                    if (selected.size() > 4)
                        throw std::runtime_error(
                            "Pick at most four targets to answer this question.");
                }
                if (selected.empty()) {
                    emit owner.focusViewport();
                    throw std::runtime_error(
                        "Select a target in the viewport, then use the selection to answer.");
                }
                const auto text =
                    QString::fromUtf8(QJsonDocument(selected).toJson(QJsonDocument::Compact));
                provider->answer(id, {}, text);
                refresh();
            });
        });
    }
}
void AssistantPanel::Impl::showPreview(const QJsonObject &result) {
    const auto review = proposals->embeddedReview();
    if (!review || review->pair != sealedPair(result) || !review->edit)
        throw std::runtime_error("This sealed assistant proposal is no longer available.");
    const auto &next = review->edit;
    if (preview == next)
        return;
    preview = next;
    view.setAssistantPreview(preview);
    const auto &after = preview->snapshot();
    Id overridePlacement = result.value("placementOverrideTarget").toString().toULongLong();
    const auto oldPlacement = document.instances().find(overridePlacement);
    const auto proposedPlacement = after.instances().find(overridePlacement);
    if (proposedPlacement == after.instances().end() ||
        (oldPlacement != document.instances().end() &&
         oldPlacement->second->overrides == proposedPlacement->second->overrides))
        overridePlacement = 0;
    changes->clear();
    changedBodies.clear();
    measure->clear();
    int added{}, removed{}, updated{}, unchanged{};
    auto row = [&](Id id, const QString &action, const Body &body) {
        if (changedBodies.size() >= 200)
            return;
        changedBodies.push_back(id);
        changes->addItem(action + " #" + QString::number(id) + " · " +
                         QString::fromStdString(body.name).left(160));
    };
    for (const auto &[id, before] : document.bodies()) {
        if (!after.bodies().contains(id)) {
            ++removed;
            row(id, "Remove", *before);
        } else if (id == overridePlacement || *before != *after.bodies().at(id) ||
                   document.worldTransform(id) != after.worldTransform(id)) {
            ++updated;
            row(id, "Change", *after.bodies().at(id));
        } else
            ++unchanged;
    }
    for (const auto &[id, body] : after.bodies())
        if (!document.bodies().contains(id)) {
            ++added;
            row(id, "Add", *body);
        }
    summary->setText(QString("Proposed change · revision %1\n%2 added · %3 changed · %4 removed "
                             "objects\n%5 objects verified unchanged.")
                         .arg(document.revision())
                         .arg(added)
                         .arg(updated)
                         .arg(removed)
                         .arg(unchanged));
    summary->setToolTip(
        "Counts compare body records, world transforms and the proposed placement override. "
        "Up to 200 changed objects are listed. Measurements include descendants and hidden geometry.");
    if (document.materials() != after.materials() || document.tags() != after.tags() ||
        document.definitions() != after.definitions() || document.assets() != after.assets())
        summary->setText(summary->text() +
                         "\nMaterials, tags, definitions or assets also change. Review validated "
                         "commands in raw activity; hatching covers geometry only.");
    if (overridePlacement) {
        QStringList displayed;
        const auto values = componentParameterValues(after, overridePlacement)["values"].toArray();
        const auto &proposed = proposedPlacement->second->overrides;
        const ComponentOverrides empty;
        const auto &before = oldPlacement == document.instances().end()
                                 ? empty
                                 : oldPlacement->second->overrides;
        for (const auto &entry : values) {
            const auto value = entry.toObject();
            const auto name = value["name"].toString();
            const auto key = name.toStdString();
            const auto oldValue = before.find(key);
            const auto newValue = proposed.find(key);
            if (oldValue == before.end() && newValue == proposed.end())
                continue;
            if (oldValue != before.end() && newValue != proposed.end() &&
                oldValue->second == newValue->second)
                continue;
            displayed.append(name + " = " + value["display"].toString() +
                             (newValue == proposed.end() ? " (default)" : ""));
        }
        if (!displayed.isEmpty())
            summary->setText(summary->text() +
                             QString("\nPlacement #%1 overrides: ").arg(overridePlacement) +
                             displayed.join(", "));
    }
    changes->setFixedHeight(std::min(140, std::max(38, int(changedBodies.size()) * 36 + 4)));
    changes->setVisible(!changedBodies.empty());
    if (!changedBodies.empty())
        changes->setCurrentRow(0);
}
void AssistantPanel::Impl::inspect(int row) {
    if (!preview || !document.canApply(*preview) || row < 0 || size_t(row) >= changedBodies.size())
        return;
    const auto id = changedBodies[size_t(row)];
    const auto &after = preview->snapshot();
    auto description = [&](const Document &source) {
        return source.bodies().contains(id)
                   ? entityDescription(source, {id, SelectionKind::Body, 0})
                   : QJsonObject{};
    };
    const auto before = description(document), proposed = description(after);
    auto dimensions = [&](const QJsonObject &value) {
        if (value.isEmpty())
            return QString("absent");
        const auto d = value.value("world")
                           .toObject()
                           .value("bounds")
                           .toObject()
                           .value("dimensions")
                           .toArray();
        if (d.size() != 3)
            return QString("no finite bounds");
        return displayLength(d[0].toDouble(), document.displayUnits(), document.displayPrecision()) + " × " +
               displayLength(d[1].toDouble(), document.displayUnits(), document.displayPrecision()) + " × " +
               displayLength(d[2].toDouble(), document.displayUnits(), document.displayPrecision());
    };
    auto quantity = [&](const QJsonObject &value, const char *name, int power) {
        const auto number = value.value("world").toObject().value(name);
        return number.isDouble() ? displayMeasure(number.toDouble(), power, document.displayUnits(),
                                                    document.displayPrecision())
                                 : QString("not available");
    };
    measure->setText(
        "Measured preview #" + QString::number(id) + "\nWorld bounds: " + dimensions(before) +
        " → " + dimensions(proposed) + "\nArea: " + quantity(before, "area", 2) + " → " +
        quantity(proposed, "area", 2) + "\nSolid volume: " + quantity(before, "volume", 3) + " → " +
        quantity(proposed, "volume", 3));
    view.setAssistantPreviewFocus(id);
    raw->setPlainText(json({{"task", provider->task().result()},
                            {"activity", provider->task().transcript()},
                            {"before", before},
                            {"proposed", proposed}}));
}
void AssistantPanel::Impl::showExternalMeasurements(int offset) {
    if (!externalEdit || !document.canApply(*externalEdit))
        return;
    const auto page = compareProposal(document, externalEdit->snapshot(), offset, 25);
    externalOffset = page.value("offset").toInt();
    const auto next = page.value("nextOffset");
    nextExternalOffset = next.isDouble() ? std::optional(next.toInt()) : std::nullopt;
    const auto length = [this](double value) {
        return displayLength(value, document.displayUnits(), document.displayPrecision());
    };
    const auto measurements = [&length](const QJsonObject &side) {
        if (side.isEmpty())
            return QString("absent");
        QStringList text;
        const auto dimensions = side.value("dimensions").toObject();
        if (dimensions.value("width").isDouble() && dimensions.value("height").isDouble()) {
            text.append(QString("opening %1 × %2")
                            .arg(length(dimensions.value("width").toDouble()),
                                 length(dimensions.value("height").toDouble())));
        }
        for (const auto &space : {QString("world"), QString("local")}) {
            const auto xyz = dimensions.value(space).toArray();
            if (xyz.size() == 3)
                text.append(QString("%1 %2 × %3 × %4")
                                .arg(space, length(xyz[0].toDouble()), length(xyz[1].toDouble()),
                                     length(xyz[2].toDouble())));
        }
        for (const auto &entry : side.value("warnings").toArray()) {
            const auto warning = entry.toString();
            if (warning == "measurement_limit")
                text.append("measurement limit reached");
            else if (warning == "no_finite_geometry")
                text.append("no finite geometry");
            else if (!warning.isEmpty())
                text.append(QString(warning).replace('_', ' '));
        }
        return text.isEmpty() ? QString("no dimensions") : text.join(" · ");
    };
    QStringList lines;
    const auto rows = page.value("changes").toArray();
    const auto total = page.value("total").toInt();
    if (rows.isEmpty())
        lines.append("No measured entity differences.");
    else
        lines.append(QString("Comparison entries %1–%2 of %3")
                         .arg(externalOffset + 1).arg(externalOffset + rows.size()).arg(total));
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto before = row.value("before").toObject();
        const auto after = row.value("after").toObject();
        const auto name = (after.isEmpty() ? before : after).value("name").toString().simplified();
        const auto change = row.value("change").toString();
        lines.append(QString("%1 · %2 #%3 · %4 scope%5")
                         .arg(change, row.value("kind").toString(), row.value("id").toString(),
                              row.value("scope").toString(),
                              name.isEmpty() ? QString{} : " · " + name.left(100)));
        lines.append("Before — " + measurements(before));
        lines.append("Proposed — " + measurements(after));
    }
    externalMeasurements->setPlainText(lines.join('\n'));
    externalPrevious->setEnabled(externalOffset > 0);
    externalNext->setEnabled(nextExternalOffset.has_value());
    const bool multiplePages = externalOffset > 0 || nextExternalOffset.has_value();
    externalPrevious->setVisible(multiplePages);
    externalNext->setVisible(multiplePages);
}

void AssistantPanel::Impl::refreshExternal() {
    const auto review = proposals ? proposals->review() : std::nullopt;
    const bool external = review && review->origin == NativeProposalService::Origin::External;
    const bool retry = review && review->status == "retiring";
    const bool unknown = uncertain();
    const bool pending = external && review->status == "pending" && review->edit && !unknown;
    if (external != externalAvailable) {
        externalAvailable = external;
        emit owner.externalReviewChanged(external);
    }
    externalCard->setVisible(external || retry || unknown);
    externalHeading->setText(external ? "External MCP proposal" : "Assistant proposal");
    externalApply->setVisible(pending);
    externalDiscard->setVisible(pending);
    externalApply->setEnabled(pending);
    externalDiscard->setEnabled(pending);
    externalRetry->setVisible(retry);
    externalRetry->setEnabled(retry);
    externalMeasurements->setVisible(pending);
    externalDetails->setVisible(pending);
    externalState->setVisible(pending || retry || unknown);
    if (!pending) {
        externalPair = {};
        externalMessage.clear();
        if (externalEdit) {
            externalEdit.reset();
            view.setAssistantPreview({});
        }
        externalPrevious->hide();
        externalNext->hide();
        if (unknown)
            externalState->setText("Outcome unknown. Reconcile before editing or closing this model.");
        else if (retry) {
            const auto cause = review->reason == "EXPIRED" ? " The proposal expired."
                             : review->reason == "STALE_REVISION" ? " The model or target changed."
                                                                  : "";
            externalState->setText(QString("Proposal cleanup could not be verified.%1").arg(cause));
        }
        return;
    }
    const auto target = review->summary.value("target").toString();
    const auto scope = review->summary.value("scope").toString();
    externalDetails->setText(QString("Target — %1\nScope — %2")
        .arg(target.isEmpty() ? "Current document" : target,
             scope.isEmpty() ? "See each comparison entry" : scope));
    if (externalPair != review->pair || externalEdit != review->edit) {
        externalPair = review->pair;
        externalEdit = review->edit;
        externalMessage.clear();
        try {
            view.setAssistantPreview(externalEdit);
        } catch (const std::exception &) {
            // Numerical review remains available if viewport preview cannot be built.
        }
        try {
            showExternalMeasurements(0);
        } catch (const std::exception &e) {
            externalMeasurements->setPlainText(QString::fromUtf8(e.what()).left(512));
            externalPrevious->hide();
            externalNext->hide();
        }
    }
    externalState->setText(externalMessage.isEmpty()
        ? "Ready for review. Applying adds one undo entry." : externalMessage);
}

void AssistantPanel::Impl::refreshFence() {
    refreshExternal();
    const bool unknown = uncertain();
    reconcileButton->setVisible(unknown);
    if (fenced != unknown) {
        fenced = unknown;
        emit owner.fenceChanged(fenced);
    }
}

void AssistantPanel::Impl::refresh() {
    if (refreshing)
        return;
    refreshing = true;
    struct Reset {
        bool &value;
        ~Reset() { value = false; }
    } reset{refreshing};
    // The embedded task records why it stopped before retiring its sealed intent.
    // External lifecycle maintenance still runs with no provider or listener.
    if (provider && (provider->task().phase() == Phase::PreviewReady ||
                     provider->task().phase() == Phase::AwaitingClarification))
        (void)provider->task().nextRequest();
    if (proposals)
        proposals->maintain();
    // Maintenance or a cleanup retry can retire the seal before the provider deadline.
    // Consume its exact terminal receipt so a retired preview cannot hide the composer.
    if (provider && provider->task().phase() == Phase::PreviewReady && proposals &&
        !proposals->uncertain() && !proposals->embeddedReview())
        provider->cancel();
    releaseIdleEmbedded();
    refreshFence();
    const bool unknown = uncertain();
    const bool working = busy();
    const bool ready = configured();
    const bool composerAvailable = ready && !working && !externalAvailable && !unknown;
    manageUsage->setVisible(configuredProvider() == "OpenAI" && usesPlan());
    setupCard->setVisible(!ready && !externalAvailable && !unknown);
    taskControls->setVisible(!externalAvailable && (ready || provider || !error.isEmpty()));
    composer->setEnabled(composerAvailable);
    send->setEnabled(composerAvailable);
    settings->setEnabled(!working);
    stopButton->setEnabled(working && !unknown);
    mode->setEnabled(!working);
    selection->setEnabled(!working);
    context->setEnabled(!working);
    destructive->setEnabled(!working);
    shared->setEnabled(!working);
    const bool offerPlacementOverride =
        composerAvailable && services.toolMode == AssistantTask::ToolMode::CompactV1;
    placementOverride->setVisible(offerPlacementOverride);
    placementOverride->setEnabled(offerPlacementOverride);
    for (auto *widget :
         std::initializer_list<QWidget *>{composer, mode, selection, context, destructive, shared,
                                          send, stopButton, contextLabel})
        widget->setVisible(composerAvailable);
    stopButton->setVisible(working && !unknown);
    contextLabel->setText(view.selectionSummary() +
                          QString(" · editing context #%1").arg(view.selectionState().context()));
    const auto disclosure = provider ? provider->task().disclosure() : QJsonObject{};
    const auto name = provider ? disclosure.value("provider").toString() : configuredProvider();
    const auto model = provider ? disclosure.value("model").toString() : configuredModel();
    chip->setText(!ready && !provider
                      ? "Assistant · no provider configured"
                      : (name == "OpenAI" ? "Remote · " : "Local · ") + name + " / " +
                            (model.isEmpty() ? "not configured" : model) +
                            (name == "OpenAI" && usesPlan() ? " · Using ChatGPT plan" : ""));
    requestLabel->setText(provider ? "You: " + taskPrompt : QString{});
    auto result = provider ? provider->task().result() : QJsonObject{};
    const auto phase = provider ? provider->task().phase() : Phase::Ready;
    const bool staged = provider && phase == Phase::PreviewReady &&
                        currentEmbedded(sealedPair(result)) && !unknown;
    embeddedPair = staged ? sealedPair(result) : Pair{};
    applyButton->setVisible(staged);
    discard->setVisible(staged);
    stopButton->setVisible(working && !unknown && !staged);
    refine->setVisible(provider && !unknown && !externalAvailable);
    applyButton->setEnabled(staged);
    discard->setEnabled(staged);
    refine->setEnabled(provider && !unknown && !externalAvailable);
    undo->setVisible(result.value("applied") == true);
    undo->setEnabled(undoCurrent());
    changes->setVisible(staged && !changedBodies.empty());
    summary->setVisible(staged);
    measure->setVisible(staged);
    showQuestion(phase == Phase::AwaitingClarification ? result.value("clarification").toObject()
                                                       : QJsonObject{});
    if (staged) {
        try {
            showPreview(result);
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
            provider->cancel();
            preview.reset();
            view.setAssistantPreview({});
            refreshing = false;
            refresh();
            return;
        }
    } else if (preview) {
        preview.reset();
        if (!externalEdit)
            view.setAssistantPreview({});
    }
    banner->setVisible(staged && view.hasAssistantPreview());
    banner->setGeometry(8, 64, std::max(200, view.width() - 16), 50);
    banner->raise();
    bannerApply->setEnabled(staged);
    bannerDiscard->setEnabled(staged);
    QString status = "Ready";
    if (pending)
        status = consent ? "Review what will be sent before connecting."
                         : "Retrieving the OpenAI credential from the OS facility…";
    else if (provider)
        switch (phase) {
        case Phase::Ready:
        case Phase::AwaitingProvider:
        case Phase::Backoff:
            status = provider->status();
            break;
        case Phase::AwaitingClarification:
            status = "Answer the question to continue. The task deadline still applies.";
            break;
        case Phase::PreviewReady:
            status = taskPlacementOverride
                         ? "Review this placement task. Apply adds one undo entry."
                         : "Preview — not in your model yet. Apply adds one undo entry.";
            break;
        case Phase::Completed:
            status = result.value("applied") == true ? "Change committed · one undo entry."
                                                     : "Response complete. No edit was applied.";
            break;
        case Phase::Canceled:
            status = "Task stopped. No edit was committed.";
            break;
        case Phase::Stale:
            status = "The model changed while this was prepared. Nothing was applied. Re-plan on "
                     "the current model.";
            break;
        case Phase::Failed:
            status = "Task failed. No edit was committed. " +
                     result.value("error").toObject().value("message").toString();
            break;
        case Phase::OutcomeUnknown:
            status = "Outcome unknown. Reconcile before editing or closing this model.";
            break;
        }
    state->setText(error.isEmpty() ? status : error + "\n" + status);
    const auto serialized = json(result);
    if (serialized != lastResult) {
        lastResult = serialized;
        explanation->setPlainText(result.value("unverifiedModelText").toString());
        QStringList steps;
        if (provider) {
            QMap<QString, QString> calls;
            for (const auto &entry : provider->task().transcript()) {
                const auto message = entry.toObject();
                if (message.value("role") == "assistant")
                    for (const auto &call : message.value("toolCalls").toArray())
                        calls[call.toObject().value("id").toString()] =
                            call.toObject().value("name").toString();
                if (message.value("role") == "tool")
                    steps.append((message.value("isError") == true ? "Rejected: " : "✓ ") +
                                 activityName(calls.value(message.value("callId").toString())));
            }
            raw->setPlainText(
                json({{"task", result}, {"activity", provider->task().transcript()}}));
        }
        activity->setPlainText(steps.join('\n'));
        if (staged && preview)
            inspect(changes->currentRow());
    }
    activityToggle->setVisible(!activity->toPlainText().isEmpty());
    activity->setVisible(activityToggle->isChecked() && !activity->toPlainText().isEmpty());
    explanation->setVisible(!explanation->toPlainText().isEmpty());
    explanationHeading->setVisible(!explanation->toPlainText().isEmpty());
    if (staged && preview && taskDirect && !QApplication::activeModalWidget() &&
        !view.inspectionBusy()) {
        taskDirect = false;
        const auto pair = embeddedPair;
        QTimer::singleShot(0, &owner, [this, pair] { safe([&] { applyEmbedded(pair); }); });
    }
}
AssistantPanel::AssistantPanel(Document &document, Viewport &view, HostServices services,
                               QWidget *parent)
    : QWidget(parent), impl_(std::make_unique<Impl>(*this, document, view, std::move(services))) {}
AssistantPanel::~AssistantPanel() = default;
void AssistantPanel::showSetup() {
    impl_->safe([this] { impl_->showSetup(); });
}
void AssistantPanel::focusComposer() {
    if (impl_->uncertain())
        impl_->reconcileButton->setFocus();
    else if (impl_->externalApply->isEnabled())
        impl_->externalApply->setFocus();
    else if (impl_->externalRetry->isEnabled())
        impl_->externalRetry->setFocus();
    else if (impl_->composer->isEnabled())
        impl_->composer->setFocus();
    else if (impl_->questionCard->isVisible()) {
        for (auto *choice : impl_->questionCard->findChildren<QPushButton *>())
            if (choice->isVisible() && choice->isEnabled()) {
                choice->setFocus();
                break;
            }
    } else if (impl_->applyButton->isEnabled())
        impl_->applyButton->setFocus();
    else if (impl_->stopButton->isEnabled())
        impl_->stopButton->setFocus();
    else
        impl_->settings->setFocus();
}
void AssistantPanel::refresh() {
    impl_->safe([this] { impl_->refresh(); });
}
void AssistantPanel::refreshProposalReview() {
    impl_->safe([this] { impl_->refreshFence(); });
}
bool AssistantPanel::uncertain() const { return impl_->uncertain(); }
bool AssistantPanel::retireForClose() { return impl_->retireForClose(); }
NativeProposalService &AssistantPanel::proposalService() { return impl_->proposalService(); }
void AssistantPanel::closeSession() { impl_->closeSession(); }
void AssistantPanel::submit(const QString &prompt) { impl_->submit(prompt); }
void AssistantPanel::apply() {
    impl_->refresh();
    impl_->apply();
}
void AssistantPanel::stop() {
    impl_->refresh();
    impl_->stop();
}
void AssistantPanel::reconcile() { impl_->reconcile(); }
QJsonObject AssistantPanel::result() const {
    return impl_->provider ? impl_->provider->task().result() : QJsonObject{};
}
} // namespace sketchy
