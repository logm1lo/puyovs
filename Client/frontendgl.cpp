#include "frontendgl.h"
#include "ffontgl.h"
#include "fimagegl.h"
#include "fshadergl.h"
#include "fsoundalib.h"

#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>

namespace {

// Attribute locations, the same in the built-in program and in the game's shaders.
constexpr GLuint kPosition = 0;
constexpr GLuint kTexCoord = 1;

// The fixed-function matrix stack was 32 deep; the game never goes near that.
constexpr size_t kMaxStackDepth = 64;

// Every caller runs with a context current (the client makes one current before it plays,
// draws or deletes a game); without one the call does nothing.
QOpenGLFunctions* glf()
{
	QOpenGLContext* context = QOpenGLContext::currentContext();
	return context ? context->functions() : nullptr;
}

const char* const kVertexShader = R"(
attribute vec2 a_pos;
attribute vec2 a_tex;
uniform mat4 u_mvp;
uniform vec4 u_color;
varying vec2 v_texCoord;
varying vec4 v_color;
void main()
{
	v_texCoord = a_tex;
	v_color = u_color;
	gl_Position = u_mvp * vec4(a_pos, 0.0, 1.0);
}
)";

// What the fixed-function pipeline did: texture times colour, then the alpha test.
const char* const kFragmentShader = R"(
uniform sampler2D u_tex;
uniform float u_useTexture;
uniform float u_alphaRef;
void main()
{
	vec4 c = v_color;
	if (u_useTexture > 0.5)
		c *= texture2D(u_tex, v_texCoord);
	if (c.a <= u_alphaRef)
		discard;
	gl_FragColor = c;
}
)";

}

FrontendGL::FrontendGL(QOpenGLWidget* gl, GameAudio* audio, ppvs::FeInput& input, QObject* parent)
	: QObject(parent)
	, gl(gl)
	, audio(audio)
	, input(input)
{
	mProjection.ortho(0.f, 640.f, 480.f, 0.f, -100.f, 100.f);
}

FrontendGL::~FrontendGL() = default;

void FrontendGL::setupContextState()
{
	QOpenGLFunctions* f = glf();
	if (!f)
		return;
	f->glEnable(GL_DEPTH_TEST);
	f->glDepthFunc(GL_ALWAYS);
	f->glEnable(GL_BLEND);
	f->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

const char* FrontendGL::vertexShaderSource()
{
	return kVertexShader;
}

QByteArray FrontendGL::fragmentHeader()
{
	// GLSL ES needs a default float precision in fragment shaders; desktop GLSL ignores the
	// block. Texture coordinates need more than mediump on big sprite sheets.
	return QByteArrayLiteral(
		"#ifdef GL_ES\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"precision highp float;\n"
		"#else\n"
		"precision mediump float;\n"
		"#endif\n"
		"#endif\n"
		"varying vec2 v_texCoord;\n"
		"varying vec4 v_color;\n");
}

bool FrontendGL::ensureProgram()
{
	if (mProgram)
		return true;
	if (mProgramFailed)
		return false;

	auto program = std::make_unique<QOpenGLShaderProgram>();
	const bool ok = program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader)
		&& program->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentHeader() + kFragmentShader);
	program->bindAttributeLocation("a_pos", kPosition);
	program->bindAttributeLocation("a_tex", kTexCoord);
	if (!ok || !program->link()) {
		qWarning().noquote() << "The game cannot draw: its OpenGL shader failed to build (OpenGL 2.0 or OpenGL ES 2.0 is needed)."
							 << program->log();
		mProgramFailed = true;
		return false;
	}
	mMvpLocation = program->uniformLocation("u_mvp");
	mColorLocation = program->uniformLocation("u_color");
	mUseTextureLocation = program->uniformLocation("u_useTexture");
	mAlphaRefLocation = program->uniformLocation("u_alphaRef");
	mTextureLocation = program->uniformLocation("u_tex");
	mProgram = std::move(program);
	return true;
}

ppvs::FeImage* FrontendGL::loadImage(const char* nameu8)
{
	return new FImageGL(nameu8, gl, this);
}

ppvs::FeImage* FrontendGL::loadImage(const std::string& nameu8)
{
	return loadImage(nameu8.c_str());
}

ppvs::FeShader* FrontendGL::loadShader(const char* source)
{
	// A shader that does not build is no shader: the game then draws without the effect.
	auto shader = std::make_unique<FShaderGL>(source, this);
	if (!shader->program())
		return nullptr;
	return shader.release();
}

ppvs::FeFont* FrontendGL::loadFont(const char* nameu8, double fontSize)
{
	return new FFontGL(nameu8, fontSize, gl, this);
}

ppvs::FeSound* FrontendGL::loadSound(const char* nameu8)
{
	return new FSoundAlib(nameu8, audio, this);
}

ppvs::FeSound* FrontendGL::loadSound(const std::string& nameu8)
{
	return loadSound(nameu8.c_str());
}

void FrontendGL::musicEvent(ppvs::FeMusicEvent event)
{
	emit musicStateChanged(int(event));
}

void FrontendGL::musicVolume(float volume, bool fever)
{
	emit musicVolumeChanged(volume, fever);
}

ppvs::FeInput FrontendGL::inputState(int pl)
{
	if (pl == 0)
		return input;
	return ppvs::FeInput();
}

void FrontendGL::pushMatrix()
{
	if (mStack.size() < kMaxStackDepth)
		mStack.push_back(mModelView);
}

void FrontendGL::popMatrix()
{
	if (mStack.empty())
		return;
	mModelView = mStack.back();
	mStack.pop_back();
}

void FrontendGL::identity()
{
	mModelView.setToIdentity();
}

void FrontendGL::translate(float x, float y, float z)
{
	mModelView.translate(x, y, z);
}

void FrontendGL::rotate(float v, float x, float y, float z)
{
	mModelView.rotate(v, x, y, z);
}

void FrontendGL::scale(float x, float y, float z)
{
	mModelView.scale(x, y, z);
}

ppvs::ViewportGeometry FrontendGL::viewport()
{
	return ppvs::ViewportGeometry(gl->width(), gl->height());
}

bool FrontendGL::hasShaders()
{
	return true;
}

void FrontendGL::setBlendMode(ppvs::BlendingMode b)
{
	QOpenGLFunctions* f = glf();
	if (!f)
		return;
	switch (b) {
	case ppvs::BlendingMode::NoBlending:
		f->glDisable(GL_BLEND);
		break;
	case ppvs::BlendingMode::AlphaBlending:
		f->glEnable(GL_BLEND);
		f->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		break;
	case ppvs::BlendingMode::AdditiveBlending:
		f->glEnable(GL_BLEND);
		f->glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		break;
	case ppvs::BlendingMode::MultiplyBlending:
		f->glEnable(GL_BLEND);
		f->glBlendFunc(GL_DST_COLOR, GL_ZERO);
		break;
	}
}

void FrontendGL::setColor(int r, int g, int b, int a)
{
	mColor = QVector4D(float(r) / 255.f, float(g) / 255.f, float(b) / 255.f, float(a) / 255.f);
}

void FrontendGL::unsetColor()
{
	mColor = QVector4D(1.f, 1.f, 1.f, 1.f);
}

void FrontendGL::setDepthFunction(ppvs::DepthFunction d)
{
	QOpenGLFunctions* f = glf();
	if (!f)
		return;
	switch (d) {
	case ppvs::DepthFunction::Always:
		f->glDisable(GL_DEPTH_TEST);
		f->glDepthFunc(GL_ALWAYS);
		break;
	case ppvs::DepthFunction::LessOrEqual:
		f->glEnable(GL_DEPTH_TEST);
		f->glDepthFunc(GL_LEQUAL);
		break;
	case ppvs::DepthFunction::GreaterOrEqual:
		f->glEnable(GL_DEPTH_TEST);
		f->glDepthFunc(GL_GEQUAL);
		break;
	case ppvs::DepthFunction::Equal:
		f->glEnable(GL_DEPTH_TEST);
		f->glDepthFunc(GL_EQUAL);
		break;
	}
}

void FrontendGL::clearDepth()
{
	if (QOpenGLFunctions* f = glf())
		f->glClear(GL_DEPTH_BUFFER_BIT);
}

void FrontendGL::enableAlphaTesting(float tolerance)
{
	mAlphaRef = tolerance;
}

void FrontendGL::disableAlphaTesting()
{
	mAlphaRef = -1.f;
}

void FrontendGL::setActiveShader(FShaderGL* shader)
{
	mActiveShader = shader;
}

void FrontendGL::drawRect(ppvs::FeImage* image, double subx, double suby, double subw, double subh)
{
	const auto* qimg = static_cast<FImageGL*>(image);
	const float w = float(subw);
	const float h = float(subh);
	float u1 = 0.f, v1 = 0.f, u2 = 0.f, v2 = 0.f;
	GLuint texture = 0;

	if (qimg && qimg->valid()) {
		texture = qimg->textureId();
		// The texture is stored upside down (row 0 is the bottom of the image), as the old
		// QGLWidget::bindTexture made it. A quarter pixel in from each edge keeps neighbouring
		// sprites on the sheet from bleeding in.
		const double tw = qimg->textureWidth(), th = qimg->textureHeight();
		u1 = float((subx + 0.25) / tw);
		v1 = float(1. - (suby + subh - 0.5) / th);
		u2 = float((subx + subw - 0.25) / tw);
		v2 = float(1. - (suby + 0.5) / th);
	}

	const float vertices[16] = {
		0.f + 0.25f, 0.f + 0.25f, u1, v2,
		w - 0.25f, 0.f + 0.25f, u2, v2,
		0.f + 0.25f, h + 0.25f, u1, v1,
		w - 0.25f, h + 0.25f, u2, v1,
	};
	drawQuad(texture, vertices);
}

void FrontendGL::drawTexture(GLuint texture, float w, float h)
{
	const float vertices[16] = {
		0.f, 0.f, 0.f, 0.f,
		w, 0.f, 1.f, 0.f,
		0.f, h, 0.f, 1.f,
		w, h, 1.f, 1.f,
	};
	drawQuad(texture, vertices);
}

void FrontendGL::drawQuad(GLuint texture, const float (&vertices)[16])
{
	if (!QOpenGLContext::currentContext() || !ensureProgram())
		return;
	QOpenGLFunctions* f = glf();
	if (!f)
		return;
	const QMatrix4x4 mvp = mProjection * mModelView;

	QOpenGLShaderProgram* program = mProgram.get();
	if (mActiveShader && mActiveShader->program()) {
		program = mActiveShader->program();
		// The game's shader draws with its own uniforms; it only gets the position and colour.
		// FShaderGL::bind() bound it already; binding again costs nothing and keeps the uniforms
		// below from going to another program.
		program->bind();
		program->setUniformValue("u_mvp", mvp);
		program->setUniformValue("u_color", mColor);
	} else {
		program->bind();
		program->setUniformValue(mMvpLocation, mvp);
		program->setUniformValue(mColorLocation, mColor);
		program->setUniformValue(mUseTextureLocation, texture != 0 ? 1.f : 0.f);
		program->setUniformValue(mAlphaRefLocation, mAlphaRef);
		program->setUniformValue(mTextureLocation, 0);
	}

	f->glActiveTexture(GL_TEXTURE0);
	f->glBindTexture(GL_TEXTURE_2D, texture);
	// Vertices come from client memory, so no buffer may be bound.
	f->glBindBuffer(GL_ARRAY_BUFFER, 0);
	f->glVertexAttribPointer(kPosition, 2, GL_FLOAT, GL_FALSE, GLsizei(4 * sizeof(float)), vertices);
	f->glVertexAttribPointer(kTexCoord, 2, GL_FLOAT, GL_FALSE, GLsizei(4 * sizeof(float)), vertices + 2);
	f->glEnableVertexAttribArray(kPosition);
	f->glEnableVertexAttribArray(kTexCoord);
	f->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	f->glDisableVertexAttribArray(kPosition);
	f->glDisableVertexAttribArray(kTexCoord);

	if (program == mProgram.get())
		program->release();
}

void FrontendGL::clear()
{
	if (QOpenGLFunctions* f = glf())
		f->glClear(GL_COLOR_BUFFER_BIT);
}

void FrontendGL::swapBuffers()
{
	// Nothing to do: the game draws inside QOpenGLWidget::paintGL, and Qt shows the frame after it.
}
