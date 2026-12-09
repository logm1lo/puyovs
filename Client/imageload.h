#pragma once

#include <QImage>
#include <QString>

// Largest width or height accepted for an image from a pack. The biggest image the game ships
// is 640x480.
inline constexpr int kMaxPackImageSide = 4096;

// Loads a game image (sprites, backgrounds, character art), which can come from a shared pack.
// Only PNG and JPEG content is decoded, whatever the file is named: QImage would otherwise pick
// any installed image plugin from the content (on Plasma that includes XCF, PSD, EXR, RAW, PDF
// and others). The size is read from the header and checked before anything is decoded.
// Returns a null image if the file is refused or cannot be read.
QImage loadPackImage(const QString& path);
