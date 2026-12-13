#include "fshadergl.h"
#include "frontendgl.h"

#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>

FShaderGL::FShaderGL(const char* source, FrontendGL* frontend)
	: QObject(frontend)
	, mFrontend(frontend)
{
	if (source)
		setSource(source);
}

// The frontend holds the active shader in a QPointer, which clears itself when this is deleted.
FShaderGL::~FShaderGL() = default;

bool FShaderGL::setSource(const char* src)
{
	mSource = src;
	return compile();
}

template <typename F>
bool FShaderGL::withProgram(const char* param, F f)
{
	if (!mProgram)
		return false;
	const int location = mProgram->uniformLocation(param);
	if (location == -1)
		return false;

	QOpenGLContext* context = QOpenGLContext::currentContext();
	if (!context)
		return false;
	QOpenGLFunctions* gl = context->functions();
	GLint current = 0;
	gl->glGetIntegerv(GL_CURRENT_PROGRAM, &current);
	mProgram->bind();
	f(location);
	gl->glUseProgram(GLuint(current));
	return true;
}

bool FShaderGL::setParameter(const char* param, double value)
{
	return withProgram(param, [&](int location) { mProgram->setUniformValue(location, GLfloat(value)); });
}

bool FShaderGL::setParameter(const char* param, double x, double y, double z, double w)
{
	return withProgram(param, [&](int location) {
		mProgram->setUniformValue(location, GLfloat(x), GLfloat(y), GLfloat(z), GLfloat(w));
	});
}

bool FShaderGL::setCurrentTexture(const char* param)
{
	if (!mProgram)
		return false;
	mTextureLocation = mProgram->uniformLocation(param);
	return mTextureLocation != -1;
}

bool FShaderGL::compile()
{
	mProgram.reset();
	mTextureLocation = -1;

	auto program = std::make_unique<QOpenGLShaderProgram>();
	const bool ok = program->addShaderFromSourceCode(QOpenGLShader::Vertex, FrontendGL::vertexShaderSource())
		&& program->addShaderFromSourceCode(QOpenGLShader::Fragment, FrontendGL::fragmentHeader() + mSource.c_str());
	// The same attribute locations as the frontend's own program.
	program->bindAttributeLocation("a_pos", 0);
	program->bindAttributeLocation("a_tex", 1);
	if (!ok || !program->link()) {
		// The game draws without the effect.
		qWarning().noquote() << "A game shader failed to build:" << program->log();
		return false;
	}
	mProgram = std::move(program);
	return true;
}

void FShaderGL::bind()
{
	if (!mProgram)
		return;
	mProgram->bind();
	if (mTextureLocation != -1)
		mProgram->setUniformValue(mTextureLocation, 0);
	mFrontend->setActiveShader(this);
}

void FShaderGL::unbind()
{
	if (mProgram)
		mProgram->release();
	mFrontend->setActiveShader(nullptr);
}
