#include "imageload.h"

#include <QFile>
#include <QImageReader>

namespace {

QImage readAs(QFile& file, const char* format)
{
	if (!file.seek(0)) {
		return {};
	}
	QImageReader reader(&file, format);
	// With a format set and detection off, QImageReader uses that one handler and no other.
	reader.setAutoDetectImageFormat(false);
	reader.setDecideFormatFromContent(false);
	if (!reader.canRead()) {
		return {};
	}
	const QSize size = reader.size();
	if (!size.isValid() || size.width() > kMaxPackImageSide || size.height() > kMaxPackImageSide) {
		return {};
	}
	return reader.read();
}

}

QImage loadPackImage(const QString& path)
{
	// A missing file is normal (an empty character slot); opening it here keeps that quiet.
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxPackImageFileSize) {
		return {};
	}
	QImage image = readAs(file, "png");
	if (image.isNull()) {
		image = readAs(file, "jpeg");
	}
	return image;
}
