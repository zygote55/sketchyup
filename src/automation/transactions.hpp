#pragma once
#include "automation/transaction_coordinator.hpp"
namespace sketchy {
inline constexpr int transactionRequestBytes = 64 * 1024;
inline constexpr int transactionResponseBytes = 272 * 1024;
QJsonArray transactionCatalog(int maximumTtlSeconds = 300,
                              InspectionSurface surface = InspectionSurface::Shared);
QJsonObject transactionCapabilities(InspectionSurface surface = InspectionSurface::Shared);
class TransactionDispatcher {
  public:
    struct Limits {
        size_t drafts{4};
        size_t retainedBytes{1024 * 1024 * 1024}; // R115: 1 GiB, from 128 MiB
        int maximumTtlSeconds{300};
    };
    explicit TransactionDispatcher(TransactionCoordinator &actor);
    TransactionDispatcher(TransactionCoordinator &actor, Limits limits,
                          StagingSession::Now now = StagingSession::Clock::now);
    QJsonObject execute(const QJsonObject &request,
                        InspectionSurface surface = InspectionSurface::Shared,
                        InstanceEditPolicy instanceEdits =
                            InstanceEditPolicy::AllowImplicitPromotion);
    void clear();
    void releaseCompact(const QString &requestId);

  private:
    friend class AutomationSession;
    friend class NativeAssistantSession;
    friend class NativeProposalService;
    struct Applied {
        QString hash;
        QJsonObject reply;
    };
    struct Draft {
        Document::SaveStamp base;
        uint64_t revision{};
        int version{};
        StagingSession::Clock::time_point expires;
        QJsonArray commands;
        bool compact{};
        InstanceEditPolicy instanceEdits{InstanceEditPolicy::AllowImplicitPromotion};
        QJsonObject history, sealed;
        std::map<QString, Applied> applied;
        std::unique_ptr<StagingSession> stage;
        QString stageId;
    };
    TransactionCoordinator &actor_;
    Limits limits_;
    StagingSession::Now now_;
    std::map<QString, Draft> drafts_;
    bool active_{};
    size_t charge(const Draft &draft) const;
    size_t retainedBytes() const;
    const Document &compactSnapshot(const QString &id, int expectedVersion) const;
    void retire(const QString &id);
    void prune(const QString &skip = {});
    Draft &get(const QString &id);
    int remainingSeconds(const Draft &draft) const;
    QJsonObject describe(const QString &id, const Draft &draft) const;
    QJsonObject dispatch(const QJsonObject &request, InspectionSurface surface,
                         CompactPreparation *compact,
                         InstanceEditPolicy instanceEdits =
                             InstanceEditPolicy::AllowImplicitPromotion);
    QJsonObject run(const QJsonObject &request, InspectionSurface surface,
                    CompactPreparation *compact, InstanceEditPolicy instanceEdits);
};
} // namespace sketchy
