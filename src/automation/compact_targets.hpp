#pragma once

#include "core/model.hpp"
#include <QJsonObject>
#include <chrono>
#include <functional>
#include <memory>

namespace sketchy {

enum class CompactTargetKind;

inline constexpr int compactFindDefaultLimit = 25;
inline constexpr int compactFindPageLimit = 100;
inline constexpr std::size_t compactCursorLimit = 128;

class CompactTargetError : public std::runtime_error {
  public:
    CompactTargetError(const char *code, const char *message, QString path = {},
                       QJsonObject details = {});
    QString code;
    QString path;
    QJsonObject details;
};

// One owner-thread instance per compact connection and immutable grant.
class CompactTargets {
  public:
    using Clock = std::chrono::steady_clock;
    using Now = std::function<Clock::time_point()>;
    using Target = std::function<Id(const Document &candidate)>;

    explicit CompactTargets(const Document &document, Now now = Clock::now);
    ~CompactTargets();

    // The caller validates the wire schema and explicit document/revision fields.
    QJsonObject find(const QJsonObject &request, std::size_t otherActiveCursors = 0);
    std::size_t activeCursors();
    // Authenticate at admission. The returned value keeps exact entity/hierarchy
    // provenance and can validate it again on a prepared candidate independently
    // of token expiry. The caller still owns draft scope and authorization checks.
    Target lookup(const QString &handle, CompactTargetKind kind, QString path = "/targetHandle");
    Target lookup(const QString &handle, bool requireInstance, QString path = "/targetHandle");
    void close();

  private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace sketchy
