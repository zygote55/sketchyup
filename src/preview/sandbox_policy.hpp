#pragma once

#include <QString>

namespace sketchy::preview {

// The paths come from the installation and the supervisor's private runtime.
bool sandboxPreview(const QString &platforms, const QString &fontDirectory,
                    const QString &runtime);

} // namespace sketchy::preview
