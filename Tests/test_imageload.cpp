// Game images can come from shared packs: only PNG and JPEG content is decoded, and only up to
// kMaxPackImageSide on each side.

#include "../Client/imageload.h"
#include "check.h"

#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>

#include <cstdint>

namespace {

QImage solid(int w, int h)
{
	QImage image(w, h, QImage::Format_ARGB32);
	image.fill(QColor(10, 20, 30, 255));
	return image;
}

bool writeBytes(const QString& path, const QByteArray& bytes)
{
	QFile f(path);
	return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

void appendBigEndian(QByteArray& out, uint32_t v)
{
	out.append(char(v >> 24)).append(char(v >> 16)).append(char(v >> 8)).append(char(v));
}

uint32_t crc32(const QByteArray& data)
{
	uint32_t crc = 0xFFFFFFFFu;
	for (const char c : data) {
		crc ^= uint8_t(c);
		for (int k = 0; k < 8; ++k)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

void appendChunk(QByteArray& out, const char* type, const QByteArray& data)
{
	appendBigEndian(out, uint32_t(data.size()));
	QByteArray typed(type);
	typed.append(data);
	out.append(typed);
	appendBigEndian(out, crc32(typed));
}

// A PNG whose header claims width x height, with no pixel data behind it.
QByteArray pngHeaderOnly(uint32_t width, uint32_t height)
{
	QByteArray png("\x89PNG\r\n\x1a\n", 8);
	QByteArray ihdr;
	appendBigEndian(ihdr, width);
	appendBigEndian(ihdr, height);
	ihdr.append(char(8)).append(char(6)).append(char(0)).append(char(0)).append(char(0)); // RGBA, 8 bits
	appendChunk(png, "IHDR", ihdr);
	appendChunk(png, "IEND", QByteArray());
	return png;
}

}

int main(int argc, char** argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);

	QTemporaryDir dir;
	CHECK(dir.isValid());
	const auto path = [&](const char* name) { return dir.filePath(QString::fromLatin1(name)); };

	// Normal PNG and JPEG content loads.
	CHECK(solid(2, 3).save(path("small.png"), "PNG"));
	const QImage small = loadPackImage(path("small.png"));
	CHECK(!small.isNull() && small.width() == 2 && small.height() == 3);
	CHECK(solid(8, 8).save(path("photo.png"), "JPEG")); // JPEG content under a .png name
	CHECK(!loadPackImage(path("photo.png")).isNull());

	// The content decides, not the name.
	CHECK(solid(4, 4).save(path("real-png.bmp"), "PNG"));
	CHECK(!loadPackImage(path("real-png.bmp")).isNull());
	CHECK(solid(4, 4).save(path("bitmap.png"), "BMP"));
	CHECK(loadPackImage(path("bitmap.png")).isNull());

	// The size limit, at the edge.
	CHECK(solid(kMaxPackImageSide, 1).save(path("edge.png"), "PNG"));
	CHECK(!loadPackImage(path("edge.png")).isNull());
	CHECK(solid(kMaxPackImageSide + 1, 1).save(path("wide.png"), "PNG"));
	CHECK(loadPackImage(path("wide.png")).isNull());
	CHECK(solid(1, kMaxPackImageSide + 1).save(path("tall.png"), "PNG"));
	CHECK(loadPackImage(path("tall.png")).isNull());

	// A header that claims a huge image is refused before any pixels are decoded.
	CHECK(writeBytes(path("huge.png"), pngHeaderOnly(20000, 20000)));
	CHECK(loadPackImage(path("huge.png")).isNull());
	CHECK(writeBytes(path("max.png"), pngHeaderOnly(0x7FFFFFFFu, 0x7FFFFFFFu)));
	CHECK(loadPackImage(path("max.png")).isNull());

	// Not an image, or no file.
	CHECK(writeBytes(path("text.png"), QByteArray("not an image\n")));
	CHECK(loadPackImage(path("text.png")).isNull());
	CHECK(loadPackImage(path("missing.png")).isNull());

	// A file over the size limit is refused before it is read, even if it is a valid PNG.
	{
		QFile big(path("big.png"));
		CHECK(big.open(QIODevice::WriteOnly));
		QFile smallFile(path("small.png"));
		CHECK(smallFile.open(QIODevice::ReadOnly));
		const QByteArray png = smallFile.readAll();
		CHECK(big.write(png) == png.size());
		CHECK(big.resize(kMaxPackImageFileSize + 1)); // trailing zeros after IEND
		big.close();
		CHECK(loadPackImage(path("big.png")).isNull());
		CHECK(QFile::resize(path("big.png"), kMaxPackImageFileSize)); // at the limit it loads
		CHECK(!loadPackImage(path("big.png")).isNull());
	}

	TEST_MAIN_END();
}
