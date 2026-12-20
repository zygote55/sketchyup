#pragma once

#include "automation/assistant.hpp"
#include "automation/compact_drafts.hpp"
#include "core/selection.hpp"

namespace sketchy {

// One owner-thread service per window/document ownership stamp. The window
// keeps it alive through listener and provider teardown.
class NativeProposalService {
  public:
    struct Options {
        TransactionCoordinator::Options transactions;
        const Selection *selection{};
        std::function<bool()> busy;
    };
    struct Scope {
        // Empty allows the full document. Check the resolved occurrence or
        // body in the candidate (ID 0 represents root creation).
        CompactScopeCheck check;
        bool bindSelection{};
        bool bindEditingContext{};
        QString target;
        QString mode;
    };
    struct Grant {
        QStringList commands;
        Scope scope;
    };
    struct Connection {
        uint64_t generation{}, id{};
        auto operator<=>(const Connection &) const = default;
    };
    struct Pair {
        QString requestId, payloadHash;
        auto operator<=>(const Pair &) const = default;
    };
    enum class Origin { External, Embedded };
    struct Review {
        Origin origin;
        Pair pair;
        QString status, reason;
        QJsonObject summary;
        std::shared_ptr<const Document::PreparedEdit> edit;
    };

    NativeProposalService(Document &document, const QString &outcomes);
    NativeProposalService(Document &document, const QString &outcomes, Options options);
    ~NativeProposalService();

    // The socket host authenticates peers before admitting them here.
    uint64_t startListener(Grant grant);
    Connection connect(uint64_t generation);
    void disconnect(Connection connection);
    void stopListener(uint64_t generation);

    QJsonObject begin(Connection connection, const QString &documentId, uint64_t expectedRevision,
                      int ttlSeconds = 60, const QJsonObject &history = {});
    QJsonObject append(Connection connection, const QString &draftHandle, int expectedVersion,
                       const QString &operationId, CompactStepClass wrapper,
                       const QJsonArray &steps, const CompactDraftTargetLookup &lookup = {});
    QJsonObject preview(Connection connection, const QString &draftHandle, int expectedVersion);
    QJsonObject describe(Connection connection, const QString &draftHandle, int expectedVersion) const;
    QJsonObject diff(Connection connection, const QString &draftHandle, int expectedVersion,
                     size_t offset = 0, size_t limit = 50) const;
    // Borrow for synchronous, authorized inspection on the owner thread.
    const Document &snapshot(Connection connection, const QString &draftHandle,
                             int expectedVersion) const;
    QJsonObject discardDraft(Connection connection, const QString &draftHandle);
    QJsonObject discardProposal(Connection connection, const QString &proposalHandle);
    QJsonObject status(Connection connection, const QString &proposalHandle) const;
    QJsonObject reattach(Connection connection, const QString &proposalHandle,
                         const QString &resumeSecret);

    // These host actions use the private pair supplied in review().
    std::optional<Review> review() const;
    QJsonObject apply(const Pair &pair);
    QJsonObject discard(const Pair &pair);
    QJsonObject retryCleanup();
    QJsonObject reconcile();
    void maintain();
    bool uncertain() const;
    bool blocksClose() const;
    bool retireForClose();

    // Reserve before starting credentials or a provider turn. Only the
    // trusted assistant and host review controls may use this backend.
    void reserveEmbedded();
    void releaseEmbedded();
    AssistantBackend embeddedBackend();
    AssistantBackend embeddedBackend(const AssistantTask::Options &options);
    std::optional<Review> embeddedReview() const;

  private:
    AssistantBackend makeEmbeddedBackend(const AssistantTask::Options *options);
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace sketchy
