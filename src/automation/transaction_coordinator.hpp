#pragma once
#include "automation/staging.hpp"
#include "io/outcome_store.hpp"
#include <thread>
namespace sketchy {
// A serialized document coordinator. The default mode owns its document.
// A trusted native host may bind its existing document on the same owner thread.
class TransactionCoordinator {
  public:
    enum class OpenMode { RequireCurrent, RecoverLatest };
    struct Options {
        OpenMode mode{OpenMode::RequireCurrent};
        StagingSession::Limits staging;
        OutcomeStore::Limits outcomes;
        StagingSession::Now monotonic{StagingSession::Clock::now};
        OutcomeStore::Now wallClock{QDateTime::currentDateTimeUtc};
        OutcomeStore::Fault fault;
    };
    struct BorrowedDocument {
        Document &document;
    };
    TransactionCoordinator(Document document, const QString &root);
    TransactionCoordinator(Document document, const QString &root, Options options);
    // The host keeps the document alive, serializes edits and prevents mutation
    // while uncertain(). Replacing its document session invalidates this binding.
    TransactionCoordinator(BorrowedDocument document, const QString &root);
    TransactionCoordinator(BorrowedDocument document, const QString &root, Options options);
    TransactionCoordinator(const TransactionCoordinator &) = delete;
    TransactionCoordinator &operator=(const TransactionCoordinator &) = delete;
    TransactionCoordinator(TransactionCoordinator &&) = delete;
    TransactionCoordinator &operator=(TransactionCoordinator &&) = delete;
    const Document &document() const;
    bool uncertain() const;
    size_t retainedStagingBytes() const;
    void edit(const std::function<void(Document &)> &operation);
    QJsonObject prepare(const QJsonObject &batch, int ttlSeconds = 60);
    QJsonObject preview(const QString &requestId, const QString &payloadHash);
    // Trusted native rendering only; a pinned immutable edit cannot publish itself.
    std::shared_ptr<const Document::PreparedEdit> previewEdit(const QString &requestId,
                                                              const QString &payloadHash);
    QJsonObject inspect(const QString &requestId, const QString &payloadHash,
                        const QJsonObject &query,
                        InspectionSurface surface = InspectionSurface::Shared,
                        const QString &cursorScope = {});
    QJsonObject diff(const QString &requestId, const QString &payloadHash, size_t offset = 0,
                     size_t limit = 50);
    QJsonObject commit(const QString &requestId, const QString &payloadHash);
    QJsonObject cancel(const QString &requestId, const QString &payloadHash);
    QJsonObject status(const QString &requestId, const QString &payloadHash);
    QJsonObject reconcile();
    QJsonObject commitCompact(const QString &requestId, const QString &payloadHash);
    QJsonObject cancelCompact(const QString &requestId, const QString &payloadHash);
    QJsonObject statusCompact(const QString &requestId, const QString &payloadHash);
    QJsonObject reconcileCompact(const QString &requestId, const QString &payloadHash);
    // Native review latches its prospective pair and retirement intent in these callbacks
    // before the corresponding checkpoint write. Callbacks must not reenter the coordinator.
    QJsonObject sealNative(const StagingSession &source, const QString &stageId, int ttlSeconds,
                           const QString &legacyHash,
                           const OutcomeStore::BeforeBeginWrite &beforeWrite);
    QJsonObject commitNative(const QString &requestId, const QString &payloadHash,
                             const std::function<bool()> &stillEligible,
                             const std::function<void()> &beforeExpiryAbort);
    QJsonObject cancelNative(const QString &requestId, const QString &payloadHash,
                             const QString &reason);
    // An empty reason means intended Apply. Only uncertain seal recovery permits absence.
    QJsonObject reconcileNative(const QString &requestId, const QString &payloadHash,
                                const QString &abortReason, bool allowAbsent);

  private:
    friend class TransactionDispatcher;
    friend class NativeProposalService;
    struct Binding {
        QString stageId, hash;
    };
    struct Publication {
        QString requestId, hash;
        Document::SaveStamp base;
        uint64_t revision{};
        std::unique_ptr<Document> candidate;
    };
    class Operation;
    std::optional<Document> ownedDocument_;
    Document &document_;
    Document::SaveStamp scope_;
    StagingSession staging_;
    std::unique_ptr<OutcomeStore> store_;
    std::map<QString, Binding> bindings_;
    std::optional<Publication> publication_;
    std::thread::id owner_{std::this_thread::get_id()};
    bool active_{};
    void initialize(const QString &root, Options options);
    void owner() const;
    void ready() const;
    void release(const QString &requestId);
    Binding &binding(const QString &requestId, const QString &payloadHash, bool scoped = false);
    QJsonObject checkedStatus(const QString &requestId, const QString &payloadHash,
                              bool scoped = false);
    QJsonObject commitPending(const QString &requestId, const QString &payloadHash, bool scoped,
                              const std::function<bool()> &stillEligible = {},
                              const std::function<void()> &beforeExpiryAbort = {});
    QJsonObject cancelPending(const QString &requestId, const QString &payloadHash,
                              const QString &reason = QStringLiteral("CANCELLED"));
    QJsonObject observedStatus(const QString &requestId, const QString &payloadHash) const;
    void resolvePublication(const QJsonObject &result);
    void publish();
    void abortOrphans();
    QJsonObject begin(QJsonObject preview, const QString &hash, int ttlSeconds,
                      const OutcomeStore::BeforeBeginWrite &beforeWrite = {});
    QJsonObject sealCompact(const StagingSession &source, const QString &stageId, int ttlSeconds);
    QJsonObject previewCompact(const QString &requestId, const QString &payloadHash);
    const Document &compactSnapshot(const QString &requestId, const QString &payloadHash) const;
};
} // namespace sketchy
