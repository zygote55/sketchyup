#pragma once

#include "preview/protocol.hpp"

namespace sketchy::pdf_worker {

using preview::decodeNumber;
using preview::diagnosticsLimit;
using preview::digestSize;
using preview::encodeNumber;
using preview::frameHeaderSize;
using preview::inputLimit;

inline constexpr char handshake[] = "SKPDF001/" SKETCHYUP_VERSION "\n";
inline constexpr qsizetype pdfLimit = 64 * 1024 * 1024;
inline constexpr qsizetype reportLimit = 4 * 1024 * 1024;

enum class Frame : char {
    qtStarting = 'Q',
    fontsStarting = 'F',
    ready = 'R',
    error = 'E',
    blocked = 'B',
    report = 'M',
    pdf = 'P'
};

enum class Error : char {
    sandbox = 'S',
    offscreen = 'Q',
    fonts = 'F',
    invalidJob = 'J',
    pdfBytes = 'P',
    reportBytes = 'M',
    rendering = 'R'
};

} // namespace sketchy::pdf_worker
