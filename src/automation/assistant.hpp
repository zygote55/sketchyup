#pragma once
#include "automation/session.hpp"
#include <memory>
#include <optional>
#include <set>
#include <thread>
namespace sketchy {
class AssistantToolGroups;
// Adapters translate these values; only the owner thread delivers completions.
struct AssistantToolCall {
    QString id, name;
    QJsonObject arguments;
    // Set by an adapter when a well-formed call breaks a host rule (ADR 0167). The task then
    // executes no call from that reply and answers each one with this tool error.
    QJsonObject refusal;
};
struct AssistantReply {
    QString text;
    std::vector<AssistantToolCall> calls;
    uint64_t inputTokens{}, outputTokens{};
};
struct AssistantBackend {
    std::function<QJsonObject(const QJsonObject &)> call;
    std::function<QJsonObject()> state;
};
class AssistantTask {
  public:
    enum class Phase {
        Ready,
        AwaitingProvider,
        Backoff,
        PreviewReady,
        AwaitingClarification,
        Completed,
        Canceled,
        Failed,
        Stale,
        OutcomeUnknown
    };
    enum class ProviderFailure { RateLimited, Timeout, Unavailable, Fatal };
    enum class ToolMode { LegacyV6, CompactV1 };
    struct Limits {
        int turns{16}, toolCalls{64}, retries{2}, seconds{180}, outputTokens{2048};
        uint64_t totalReportedTokens{131072};
        qsizetype responseBytes{64 * 1024}, contextBytes{256 * 1024},
            conversationBytes{4 * 1024 * 1024};
        // Providers without a generation cap use the aggregate reported-token budget.
        bool enforceOutputTokenLimit{true};
    };
    struct Options {
        QString prompt, provider, model;
        bool remote{}, remoteContextApproved{};
        // Only hosts with a structured user-answer UI advertise clarification.
        bool clarificationAvailable{};
        // Trusted host-selected inspection requests; never executable instructions.
        QJsonArray context;
        // Empty permits inspection only. Every staged command must be authorized here.
        QStringList allowedCommands;
        Limits limits;
        ToolMode toolMode{ToolMode::LegacyV6};
        // Compact grants are selected by the host. A query list narrows eligible reads.
        std::optional<QStringList> allowedQueries;
        bool allowReportRead{};
        // The backend must use a host-bound selection for public reports if enabled.
        bool reportSelectionBound{};
        // The override command must also appear in allowedCommands.
        bool allowPlacementParameterOverrides{};
    };
    using Clock = StagingSession::Clock;
    using Now = StagingSession::Now;
    AssistantTask(AutomationSession &session, Options options, Now now = Clock::now);
    AssistantTask(AssistantBackend backend, Options options, Now now = Clock::now);
    ~AssistantTask();
    AssistantTask(const AssistantTask &) = delete;
    AssistantTask &operator=(const AssistantTask &) = delete;
    QJsonObject disclosure() const;
    QJsonObject result() const;
    // Bounded in-memory host diagnostics; never contains provider credentials.
    QJsonArray transcript() const;
    // Empty when awaiting a completion, backing off, or terminal. No blocking waits.
    std::optional<QJsonObject> nextRequest();
    bool accept(const QString &attempt, const AssistantReply &reply);
    bool providerFailed(const QString &attempt, ProviderFailure failure, int retryAfterMs = 0);
    void cancel();
    void apply();
    void reconcile();
    void answer(const QString &clarificationId, const QString &choiceId, const QString &text = {});
    Phase phase() const;
    // The rule message when the last accepted reply was refused (ADR 0167); otherwise empty.
    QString refusal() const;

  private:
    AssistantBackend backend_;
    Options options_;
    Now now_;
    std::thread::id owner_{std::this_thread::get_id()};
    bool active_{};
    Phase phase_{Phase::Ready};
    QString taskId_, documentId_, revision_, draft_, attempt_, modelText_;
    QJsonArray tools_, messages_;
    std::unique_ptr<AssistantToolGroups> toolGroups_;
    QJsonArray toolBytesPerTurn_;
    qint64 cumulativeToolBytes_{};
    QJsonObject sealed_, receipt_, error_, context_, clarification_, draftState_;
    QJsonObject placementOverrideRequest_;
    bool placementOverrideConfirmed_{};
    QString clarificationCall_, refusal_;
    std::set<QString> callIds_;
    int turns_{}, calls_{}, retries_{};
    uint64_t tokens_{};
    Clock::time_point deadline_, retryAt_;
    struct Guard;
    void owner() const;
    bool current();
    bool deadline();
    void stop(Phase phase, QJsonObject error = {});
    void retire();
    QJsonObject execute(const AssistantToolCall &call);
    QJsonObject operation(QString name) const;
    void resolve(const QJsonObject &outcome);
};
namespace assistant_detail {
// The compact read grant is shared by the tool catalog and native dispatch.
bool compactQueryAllowed(const AssistantTask::Options &options, const QString &name);
} // namespace assistant_detail
} // namespace sketchy
