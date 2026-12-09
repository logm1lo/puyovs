#pragma once

#include <QImage>
#include <QString>

// Largest width or height accepted for an image from a pack. The biggest image the game ships
// is 640x480.
inline constexpr int kMaxPackImageSide = 4096;

// Largest image file accepted, checked before reading. Pack images are a few hundred KiB at most.
inline constexpr qint64 kMaxPackImageFileSize = 32LL * 1024 * 1024;

// Loads a game image (sprites, backgrounds, character art), which can come from a shared pack.
// Only PNG and JPEG content is decoded, whatever the file is named: QImage would otherwise pick
// any installed image plugin from the content (on Plasma that includes XCF, PSD, EXR, RAW, PDF
// and others). The file size and the image size from the header are checked before anything is
// decoded. Returns a null image, without a warning, if the file is missing, refused or unreadable.
QImage loadPackImage(const QString& path);
