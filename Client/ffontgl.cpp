#include "ffontgl.h"
#include "frontendgl.h"
#include <QFontMetrics>
#include <QImage>
#include <QOpenGLWidget>
#include <QPainter>

FTextGL::FTextGL(GLuint id, GLuint w, GLuint h, FrontendGL* frontend, QObject* parent)
	: QObject(parent)
	, id(id)
	, w(w)
	, h(h)
	, frontend(frontend)
{
}

FTextGL::~FTextGL()
{
	glDeleteTextures(1, &id);
}

void FTextGL::draw(float x, float y)
{
	frontend->pushMatrix();
	frontend->translate(x, y, 0);
	frontend->drawTexture(id, float(w), float(h));
	frontend->popMatrix();
}

FFontGL::FFontGL(const QString& fn, double fontSize, QOpenGLWidget* gl, FrontendGL* frontend)
	: QObject(frontend)
	, gl(gl)
	, frontend(frontend)
	, font(fn, fontSize)
{
}

QImage FFontGL::renderTextline(const QString& line) const
{
	QFontMetrics fm(font);
	QImage image;
	image = QImage(
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
		fm.horizontalAdvance(line) + 4,
#else
		fm.width(line) + 4,
#endif
		fm.lineSpacing(),
		QImage::Format_ARGB32);
	image.fill(0);

	QPainter p;
	p.begin(&image);
	p.setFont(font);
	p.setPen(QColor(Qt::black));
	p.drawText(3, fm.ascent() + 3, line);
	p.setPen(QColor(Qt::white));
	p.drawText(1, fm.ascent() + 1, line);
	p.end();

	return image;
}

ppvs::FeText* FFontGL::render(const char* str)
{
	QFontMetrics fm(font);
	int lineSpacing = fm.lineSpacing();
	QStringList lines = QString(str).split('\n');
	QList<QImage> images;
	int blockHeight = lines.count() * lineSpacing;
	int maxWidth = 0;

	for (int i = 0; i < lines.count(); ++i) {
		QString line = lines.at(i);
		QImage image = renderTextline(line);
		if (image.width() > maxWidth)
			maxWidth = image.width();
		images.append(image);
	}

	QImage blockImage(maxWidth, blockHeight, QImage::Format_ARGB32);
	blockImage.fill(0);
	int blockCursor = 0;
	QPainter p;
	p.begin(&blockImage);
	for (int i = 0; i < images.count(); ++i) {
		p.drawImage(0, blockCursor, images.at(i));
		blockCursor += lineSpacing;
	}
	p.end();

	// RGBA bytes in memory order on every platform; OpenGL ES has no BGRA upload.
	const QImage rgba = blockImage.convertToFormat(QImage::Format_RGBA8888);

	gl->makeCurrent();
	GLuint id = 0;
	glGenTextures(1, &id);
	glBindTexture(GL_TEXTURE_2D, id);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4); // RGBA8888 rows are always a multiple of 4 bytes
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba.width(), rgba.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	// Any texture size works in OpenGL ES 2.0 only with clamping and no mipmaps.
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	return new FTextGL(id, rgba.width(), rgba.height(), frontend, this);
}
