#pragma once
#include "automation/session.hpp"
#include <thread>
namespace sketchy {
// The full catalog fits in one LF-framed JSON-RPC response (ADR 0185).
inline constexpr int mcpToolLimit = 128;
inline constexpr int mcpToolListBytes = 512 * 1024;
inline constexpr const char *mcpProtocolVersion = "2026-07-28";
inline constexpr const char *mcpAdapter20251125Version = "2025-11-25";
enum class McpWireProtocol { Native, Adapter20251125 };
QJsonArray mcpToolCatalog();
QJsonObject mcpBaseCapabilities();
QJsonObject mcpCapabilities();
struct McpBackend {
    std::function<QJsonObject(const QJsonObject &)> call;
    std::function<QJsonObject()> state;
    std::function<void()> close;
    QJsonArray tools;
    // Exactly one of call or compactCall is set when the launcher binds a server.
    std::function<QJsonObject(const QString &, const QJsonObject &)> compactCall{};
    // The render-enabled binding installs and calls the probe on the owner thread.
    // An empty probe clears the active request.
    std::function<void(std::function<bool()>)> setRenderCanceled{};
};
class McpServer {
  public:
    explicit McpServer(AutomationSession &session);
    explicit McpServer(McpBackend backend);
    ~McpServer();
    QJsonArray handle(const QJsonObject &request);
    QJsonArray close();
    QJsonArray poll();
    static QJsonObject error(int code, QString message, QJsonValue id = QJsonValue::Undefined,
                             QJsonObject data = {});

  private:
    McpBackend backend_;
    QString uri_;
    QJsonObject state_;
    struct Subscription {
        QJsonValue id;
        bool resource{};
    };
    std::map<QString, Subscription> subscriptions_;
    std::thread::id owner_{std::this_thread::get_id()};
    bool closed_{}, active_{};
    double tokens_{120};
    StagingSession::Clock::time_point refilled_{StagingSession::Clock::now()};
    friend int runMcpStream(McpServer &server, QIODevice &input, QIODevice &output,
                            McpWireProtocol protocol);
    QJsonArray handle(const QJsonObject &request, const std::function<bool()> &renderCanceled,
                      bool renderBusy);
    QJsonArray dispatch(const QJsonObject &request, const std::function<bool()> &renderCanceled,
                        bool renderBusy);
    QJsonObject call(const QJsonObject &params, const std::function<bool()> &renderCanceled,
                     bool renderBusy);
    void updates(QJsonArray &messages);
    void owner() const;
};
int runMcpStream(McpServer &server, QIODevice &input, QIODevice &output,
                 McpWireProtocol protocol = McpWireProtocol::Native);
} // namespace sketchy
