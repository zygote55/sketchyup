#pragma once
#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include <QStringList>
#include <functional>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace sketchy {
enum class CompactStepClass { Create, Modify, Check };
enum class CompactTargetKind { Body, Instance, Wall, Placement, Context };

struct CompactStepHandle {
    QString token;
    CompactTargetKind kind;
    QString fieldPath; // Relative to the step input.
};

bool matchesCompactTargetKind(const Document &document, Id id, CompactTargetKind kind);
std::vector<CompactStepHandle> compactStepHandles(const QJsonObject &input);

class CompactStepError : public InspectionError {
  public:
    CompactStepError(std::string code, std::string message, QString path = {},
                     bool evaluationStarted = false, QJsonObject details = {})
        : InspectionError(std::move(code), std::move(message), std::move(details)),
          path_(std::move(path)), evaluationStarted_(evaluationStarted) {}
    const QString &path() const { return path_; }
    bool evaluationStarted() const { return evaluationStarted_; }

  private:
    QString path_;
    bool evaluationStarted_;
};

// Closed compact registry. Hosts still check authorization before exposing a description.
QJsonObject compactCommandDescription(const QString &name);
QStringList compactCommandNames();

struct CompactStepBatch {
    QJsonArray steps; // Canonical symbolic inputs, including normalized defaults.
    qsizetype incomingOffset{};
};
CompactStepBatch compileCompactSteps(const QJsonArray &accepted, const QJsonArray &incoming,
                                    CompactStepClass wrapper);

// Resolve checked handle provenance in the private candidate. The index is in the cumulative batch.
using CompactTargetResolver =
    std::function<Id(const QString &, CompactTargetKind, const Document &, qsizetype)>;
// A hierarchy-restricted host checks the selected subtree or root creation (ID 0).
using CompactScopeCheck = std::function<void(const Document &, Id, qsizetype)>;

// Run the shared v1 executor once on the private staging document and return its created-ID result.
// The caller supplies trusted batch metadata. Resolved inputs are returned only on success.
QJsonObject executeCompactBatch(Document &draft, const QJsonObject &batch,
                                const CompactStepBatch &steps, const CompactTargetResolver &resolve,
                                QJsonArray &resolvedCommands,
                                const CompactScopeCheck &checkScope = {},
                                InstanceEditPolicy instanceEdits =
                                    InstanceEditPolicy::AllowImplicitPromotion);

namespace compact_detail {
// Used by the shared executor at the command boundary and the exact creation site.
class Preparation {
  public:
    Preparation(const CompactStepBatch &batch, const CompactTargetResolver &resolve,
                const CompactScopeCheck &checkScope)
        : batch_(batch), resolve_(resolve), checkScope_(checkScope) {}
    QJsonArray symbolicCommands() const;
    QJsonObject command(const Document &candidate, qsizetype index);
    void recordBody(const Document &candidate, qsizetype index, Id id);
    void recordWindowResize(const Document &candidate, qsizetype index, Id placement);
    void checkScope(const Document &candidate, qsizetype index, Id id,
                    bool reference = false, const QString &field = "/body") const;
    void checkArchitectureChanges(const Document &candidate, qsizetype index,
                                  const ChangeReport &changes);
    void rejectArchitectureFailure(qsizetype index, const std::runtime_error &error) const;
    void start() { started_ = true; }
    [[noreturn]] void reject(qsizetype index, const QString &field, std::string code,
                             std::string message, QJsonObject details = {}) const;
    const QJsonArray &resolvedCommands() const { return resolved_; }

  private:
    struct Output {
        Id id;
        qsizetype producer;
        Id placement;
        QJsonArray contextPath;
    };
    void recordOutput(const Document &candidate, qsizetype index, const QString &slot, Id id,
                      Id placement = 0);
    const CompactStepBatch &batch_;
    const CompactTargetResolver &resolve_;
    const CompactScopeCheck &checkScope_;
    std::map<std::pair<QString, QString>, Output> bodyOutputs_;
    QJsonArray resolved_;
    std::optional<Document> architectureBefore_;
    bool started_{};
};
} // namespace compact_detail
} // namespace sketchy
