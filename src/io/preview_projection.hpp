#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <functional>
#include <stdexcept>

namespace sketchy {
class Document;

inline constexpr int previewMaxDimension = 1024;
inline constexpr qsizetype previewMaxPixels = 1048576, previewMaxPngBytes = 360 * 1024,
                           previewMaxJobBytes = 32 * 1024 * 1024;

struct PreviewError : std::runtime_error {
    PreviewError(QString code, QString reason, const char *message);
    const QString code, reason;
};

struct PreparedPreview {
    QByteArray job;
    QJsonObject view;
    QJsonObject omissions;
};

struct PreviewRaster {
    QByteArray png;
    QString sha256;
    int width{}, height{};
};

// Properties and validation for the view request, independent of source authorization.
QJsonObject previewViewSchema();
// Project a caller-resolved immutable document on its owner thread. Only the private,
// bounded pixel-space job goes to the renderer. View metadata stays with the caller.
PreparedPreview preparePreview(const Document &snapshot, const QJsonObject &request,
                               const std::function<bool()> &canceled = {});
// Paint a single versioned private job to an sRGB PNG, with no fonts or display calls.
PreviewRaster rasterPreview(const QByteArray &job);
} // namespace sketchy
