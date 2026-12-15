#pragma once
#include "automation/inspection_session.hpp"
namespace sketchy {
class Viewport;
QJsonObject desktopInspectionCapabilities();
QJsonArray compactDesktopViewTools(bool allowThumbnails);
QByteArray desktopInspectionStamp(const Viewport &viewport);
class DesktopInspection {
  public:
    explicit DesktopInspection(Viewport &viewport) : viewport_(viewport) {}
    QJsonObject execute(const QJsonObject &request);
    QJsonObject executeCompactView(const QString &tool, const QJsonObject &arguments,
                                   bool allowThumbnails);

  private:
    Viewport &viewport_;
    InspectionSession session_;
    QByteArray compactViewScope_;
    std::optional<Document::SaveStamp> compactViewDocument_;
};
} // namespace sketchy
