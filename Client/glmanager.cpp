#include "glmanager.h"
#include "imageload.h"

#include <QMessageBox>
#include <QOffscreenSurface>
#include <QOpenGLContext>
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
	using GenerateMipmap = void (*)(GLenum);
	const auto generateMipmap = reinterpret_cast<GenerateMipmap>(context->getProcAddress("glGenerateMipmap"));
	if (generateMipmap) {
		generateMipmap(GL_TEXTURE_2D);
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

QString GLManager::errorString(GLenum errorCode)
{
	switch (errorCode) {
	case GL_NO_ERROR:
		return "No error.";
	case GL_INVALID_ENUM:
		return "GL_INVALID_ENUM: An unacceptable value was specified for an enumerated argument.";
	case GL_INVALID_VALUE:
		return "GL_INVALID_VALUE: A numeric argument was out of range.";
	case GL_INVALID_OPERATION:
		return "GL_INVALID_OPERATION: The specified operation was not allowed in the current state.";
	case GL_INVALID_FRAMEBUFFER_OPERATION:
		return "GL_INVALID_FRAMEBUFFER_OPERATION: The framebuffer object was not complete.";
	case GL_OUT_OF_MEMORY:
		return "GL_OUT_OF_MEMORY: There was not enough memory left to execute the command.";
	case GL_STACK_UNDERFLOW:
		return "GL_STACK_UNDERFLOW: An attempt was made to perform an operation that would cause an internal stack underflow.";
	case GL_STACK_OVERFLOW:
		return "GL_STACK_OVERFLOW: An attempt was made to perform an operation that would cause an internal stack overflow.";
	default:
		return "An unknown error was encountered.";
	}
}

bool GLManager::checkError(bool silent)
{
	bool haveErrors = false;
	GLenum errorCode = GL_NO_ERROR;
	while ((errorCode = glGetError()) != GL_NO_ERROR) {
		if (!silent) {
			QMessageBox(QMessageBox::Warning, "Puyo VS", QString("GL error: ") + errorString(errorCode), QMessageBox::Ok).exec();
		}
		haveErrors = true;
	}

	return haveErrors;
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
