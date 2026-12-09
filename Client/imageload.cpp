#include "imageload.h"

#include <QImageReader>

namespace {

QImage readAs(const QString& path, const char* format)
{
	QImageReader reader(path, format);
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
	QImage image = readAs(path, "png");
	if (image.isNull()) {
		image = readAs(path, "jpeg");
	}
	return image;
}
