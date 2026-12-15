#pragma once
#include "automation/mcp.hpp"
#include "automation/compact_drafts.hpp"
#include "automation/compact_export.hpp"
#include <optional>

namespace sketchy {
enum class CompactMcpProfile { Inspect, Automate };

struct CompactMcpProposal {
    QJsonArray tools;
    QStringList commands;
    std::function<QJsonObject(const QString &, const QJsonObject &, const CompactDraftTargetLookup &)> call;
    std::function<const Document &(const QString &, int)> snapshot;
};

struct CompactMcpDesktop {
    QJsonArray tools;
    std::function<QJsonObject(const QString &, const QJsonObject &)> call;
    std::optional<CompactMcpProposal> proposal = std::nullopt;
};

// The document and, for Automate, its launcher-owned session outlive the backend.
// Each backend owns one connection's discovery state. Its callbacks run on the
// document owner thread.
McpBackend compactMcpBackend(const Document &document, CompactMcpProfile profile,
                             AutomationSession *session = nullptr, bool saveGranted = false,
                             bool imagesGranted = false,
                             std::optional<CompactMcpDesktop> desktop = std::nullopt,
                             std::optional<CompactExportDestination> destination = std::nullopt);
QJsonObject compactMcpFailure(QString code, QString message, QString path = {},
                             QJsonObject details = {});
QJsonObject compactMcpFailure(const std::exception &error);
} // namespace sketchy
