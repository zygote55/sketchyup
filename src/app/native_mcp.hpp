#pragma once
#include <QJsonObject>
#include <QObject>
#include <functional>
#include <memory>
namespace sketchy {
class Viewport;
class NativeProposalService;
QJsonObject nativeMcpCapabilities();
class NativeMcpService : public QObject {
  public:
    NativeMcpService(Viewport &viewport, const QString &socketPath);
    NativeMcpService(Viewport &viewport, const QString &socketPath, bool allowThumbnails);
    NativeMcpService(Viewport &viewport, const QString &socketPath, bool allowThumbnails,
                     NativeProposalService &host);
    ~NativeMcpService() override;
    bool listening() const;
    int clientCount() const;
    // Called synchronously on the document owner thread after socket-originated changes.
    void setProposalChanged(std::function<void()> callback);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace sketchy
