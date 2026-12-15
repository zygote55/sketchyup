#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>

#include <functional>

namespace sketchy {

// The caller owns authorization, single-job admission and source revalidation.
QByteArray renderPreviewJob(const QByteArray &job, const std::function<bool()> &canceled = {},
                            QString *runtimeFingerprint = nullptr,
                            QSize expectedDimensions = {});

} // namespace sketchy
