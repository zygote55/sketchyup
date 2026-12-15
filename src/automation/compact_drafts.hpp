#pragma once
#include "automation/compact_steps.hpp"
#include <functional>
#include <memory>

namespace sketchy {
class AutomationSession;

class CompactDraftError : public std::exception {
  public:
    explicit CompactDraftError(QJsonObject response) : response_(std::move(response)) {}
    const QJsonObject &response() const { return response_; }
    const char *what() const noexcept override { return "Compact draft operation failed"; }

  private:
    QJsonObject response_;
};

// A successful lookup captures the checked hierarchy provenance. The returned
// function reauthorizes that provenance against a candidate without consulting
// the original token or its expiry. Lookups and callbacks run synchronously.
using CompactDraftTarget = std::function<Id(const Document &candidate)>;
using CompactDraftTargetLookup =
    std::function<CompactDraftTarget(const QString &handle, CompactTargetKind kind,
                                     const QString &draftHandle, int stageVersion)>;

// One instance per Automate connection. The session outlives the connection.
class CompactDrafts {
  public:
    CompactDrafts(AutomationSession &session, bool saveGranted, CompactDraftTargetLookup lookup);
    ~CompactDrafts();
    QJsonArray tools() const;
    // Returns an empty object for a hidden or unrecognized wrapper.
    QJsonObject describe(const QString &name) const;
    QJsonObject call(const QString &name, const QJsonObject &arguments);
    // Borrow on the owner thread for synchronous reading before any session mutation.
    const Document &snapshot(const QString &draftHandle, int expectedVersion) const;
    void close();

  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace sketchy
