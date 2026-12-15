#pragma once

#include "io/preview_projection.hpp"
#include "io/sheet_export.hpp"

namespace sketchy {

// The caller owns authorization, job admission, source revalidation and publication.
// The worker always runs without raster capture and refuses broken views.
SheetExport renderCompactSheetPdf(const Document &snapshot, const SheetExportOptions &options,
                                  const std::function<bool()> &canceled = {});

} // namespace sketchy
