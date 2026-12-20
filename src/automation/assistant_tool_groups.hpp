#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <map>

namespace sketchy {
namespace assistant_detail {
inline constexpr auto searchTools = "assistant.search_tools";
inline constexpr auto loadToolGroups = "assistant.load_tool_groups";
QJsonObject commandSchema(const QJsonObject &entry);
QJsonObject clarificationTool();
} // namespace assistant_detail

// Bound to one task. The registries passed here have already been intersected with host grants.
class AssistantToolGroups {
  public:
    AssistantToolGroups(const QJsonArray &queries, const QJsonArray &commands,
                        bool clarification, int taskSeconds, bool reportSelectionBound);
    QJsonArray tools() const;
    QJsonObject search(const QJsonObject &args) const;
    QJsonObject load(const QJsonArray &groups);
    void authorizeQuery(const QString &name) const;
    void authorizeCommands(const QJsonArray &commands) const;

  private:
    struct Entry {
        QString group, description;
        QJsonObject schema;
    };
    std::map<QString, Entry> queries_, commands_;
    QStringList available_, loaded_;
    QJsonArray review_;
    bool clarification_, reportSelectionBound_;
    bool active(const Entry &entry) const;
    void authorizeCommands(const QJsonArray &commands, bool nested) const;
};
} // namespace sketchy
