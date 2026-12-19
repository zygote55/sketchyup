#pragma once

#include "sketchyup/version.hpp"

#include <QByteArray>
#include <QtEndian>

namespace sketchy::preview {

inline constexpr char handshake[] = "SKPREV01/" SKETCHYUP_VERSION "\n";
inline constexpr int inputLimit = 32 * 1024 * 1024;
inline constexpr int diagnosticsLimit = 16 * 1024;
inline constexpr int pngLimit = 360 * 1024;
inline constexpr int dimensionLimit = 1024;
inline constexpr int digestSize = 32;
inline constexpr int frameHeaderSize = 5;
inline constexpr int pngHeaderSize = 8 + digestSize;

enum class Frame : char { qtStarting = 'Q', fontsStarting = 'F', ready = 'R', png = 'P', error = 'E' };
enum class Error : char {
    sandbox = 'S',
    offscreen = 'Q',
    fonts = 'F',
    invalidJob = 'J',
    dimensions = 'D',
    imageBytes = 'I'
};

inline QByteArray encodeNumber(quint32 number) {
    QByteArray bytes(4, Qt::Uninitialized);
    qToBigEndian(number, bytes.data());
    return bytes;
}

inline quint32 decodeNumber(const char *bytes) { return qFromBigEndian<quint32>(bytes); }

inline bool validDimensions(quint32 width, quint32 height) {
    return width >= 1 && width <= dimensionLimit && height >= 1 && height <= dimensionLimit;
}

} // namespace sketchy::preview
