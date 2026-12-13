#include "glmanager.h"
#include "imageload.h"

#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>
#include <QTransform>

GLManager* glMan = nullptr;

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

GLManager::GLManager() = default;

GLManager::~GLManager()
{
	if (mContext && QOpenGLContext::currentContext() == mContext.get()) {
		mContext->doneCurrent();
	}
}

bool GLManager::makeOffscreenCurrent()
{
	if (!mContext) {
		auto surface = std::make_unique<QOffscreenSurface>();
		surface->setFormat(QSurfaceFormat::defaultFormat());
		surface->create();
		auto context = std::make_unique<QOpenGLContext>();
		context->setFormat(QSurfaceFormat::defaultFormat());
		context->setShareContext(QOpenGLContext::globalShareContext());
		if (!surface->isValid() || !context->create()) {
			qWarning("Could not create an offscreen OpenGL context.");
			return false;
		}
		mSurface = std::move(surface);
		mContext = std::move(context);
	}
	return mContext->makeCurrent(mSurface.get());
}

GLTexture GLManager::loadTexture(const QString& name)
{
	const auto cached = mTextures.constFind(name);
	if (cached != mTextures.constEnd()) {
		return *cached;
	}

	GLTexture tx = { 0, 0, 0 };
	QOpenGLContext* context = QOpenGLContext::currentContext();
	const QImage loaded = loadPackImage(name);
	if (!context || loaded.isNull()) {
		return tx;
	}

	// QGLWidget::bindTexture flipped images vertically, and FrontendGL::drawRect's texture
	// coordinates expect that. RGBA8888 is laid out as GL_RGBA bytes on every platform.
	const QImage image = loaded.convertToFormat(QImage::Format_RGBA8888).transformed(QTransform().scale(1, -1));

	glGenTextures(1, &tx.id);
	glBindTexture(GL_TEXTURE_2D, tx.id);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4); // RGBA8888 rows are always a multiple of 4 bytes
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width(), image.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());

	// Mipmaps for scaled sprites, as bindTexture made them, when the driver has glGenerateMipmap.
	// OpenGL ES 2.0 has it, but only for power-of-two sizes; ES 3.0 and desktop OpenGL take any.
	const auto powerOfTwo = [](int n) { return n > 0 && (n & (n - 1)) == 0; };
	bool mipmaps = false;
	if (!context->isOpenGLES()) {
		// Core in OpenGL 3.0; OpenGL 2.x has it only with a framebuffer extension. Looking the
		// function up proves nothing: GLX returns an address for any name.
		mipmaps = context->format().version() >= qMakePair(3, 0)
			|| context->hasExtension(QByteArrayLiteral("GL_ARB_framebuffer_object"))
			|| context->hasExtension(QByteArrayLiteral("GL_EXT_framebuffer_object"));
	} else {
		mipmaps = context->format().majorVersion() >= 3 || (powerOfTwo(image.width()) && powerOfTwo(image.height()));
	}
	if (mipmaps) {
		context->functions()->glGenerateMipmap(GL_TEXTURE_2D);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	} else {
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	}
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	tx.w = GLuint(image.width());
	tx.h = GLuint(image.height());
	mTextures.insert(name, tx);
	return tx;
}

void GlobalGLInit()
{
	if (!glMan)
		glMan = new GLManager();
}

void GlobalGLDeInit()
{
	delete glMan;
	glMan = nullptr;
}
