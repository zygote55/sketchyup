#pragma once
#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include <chrono>
#include <functional>
#include <memory>
#include <utility>
namespace sketchy {
struct CompactPreparation;
// Trusted in-process hosts may allow longer tasks; public staging defaults stay five minutes.
inline constexpr int maximumTrustedStagingTtlSeconds = 900;
// In-process preparation only. Durable commit/outcome dispatch owns publication.
// Caller serializes access with document operations.
class StagingSession {
  public:
    using Clock = std::chrono::steady_clock;
    using Now = std::function<Clock::time_point()>;
    struct Limits {
        size_t proposals{4};
        size_t retainedBytes{1024 * 1024 * 1024}; // R115: 1 GiB, from 128 MiB
        int maximumTtlSeconds{300};
    };
    StagingSession();
    explicit StagingSession(Limits limits, Now now = Clock::now);
    QJsonObject prepare(const Document &live, const QJsonObject &batch, int ttlSeconds = 60,
                        InspectionSurface surface = InspectionSurface::Shared,
                        CompactPreparation *compact = nullptr,
                        InstanceEditPolicy instanceEdits =
                            InstanceEditPolicy::AllowImplicitPromotion);
    void checkProposal(const Document &live, const QString &stageId) const;
    QJsonObject describe(const Document &live, const QString &stageId, bool pruneExpired = true);
    QJsonObject changes(const Document &live, const QString &stageId, size_t offset = 0,
                        size_t limit = 50, bool pruneExpired = true);
    QJsonObject inspect(const Document &live, const QString &stageId, const QJsonObject &request,
                        InspectionSurface surface = InspectionSurface::Shared,
                        const QString &cursorScope = {});
    // Pin the immutable proposal for the trusted durable coordinator. This is not
    // a commit, authorization decision, idempotency record or terminal outcome.
    std::shared_ptr<const Document::PreparedEdit> proposal(const Document &live,
                                                           const QString &stageId,
                                                           bool pruneExpired = true);
    void release(const QString &stageId);
    void clear();
    size_t retainedCount() const { return stages_.size(); }
    // Charged now, against the live document: each proposal holds only the records it does not
    // share with it, so a record a later live edit replaces stays charged while the proposal does.
    size_t retainedBytes(const Document &live) const;

  private:
    friend class TransactionCoordinator;
    friend class TransactionDispatcher;
    const Document &snapshot(const Document &live, const QString &stageId) const;
    struct ChangeRow {
        QString kind, action;
        Id id{};
    };
    struct Stage {
        std::shared_ptr<const Document::PreparedEdit> prepared;
        QJsonObject result;
        std::vector<ChangeRow> changes;
        QString compactPayloadHash;
        // The result envelope, change rows and stage record: charged whatever the live document is.
        size_t fixedBytes{};
    };
    struct Entry {
        std::shared_ptr<const Stage> stage;
        Clock::time_point expires;
    };
    Limits limits_;
    Now now_;
    std::map<QString, Entry> stages_;
    void prune();
    size_t charge(const Stage &stage, const Document &live) const;
    void validateStage(const Document &live, const QString &stageId, bool checkExpiry) const;
    const Entry &get(const Document &live, const QString &stageId, bool pruneExpired = true);
    QJsonObject envelope(const Document &live, const QString &stageId, const Entry &entry) const;
    QJsonObject retain(const Document &live, Entry entry);
    static QString batchHash(const QJsonObject &batch);
    std::pair<QJsonObject, QString> admitPrepared(const Document &live,
                                                  const StagingSession &source,
                                                  const QString &stageId, int ttlSeconds,
                                                  const QString &legacyHash = {});
};
} // namespace sketchy
