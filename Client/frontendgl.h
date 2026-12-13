#pragma once

#include "../Puyolib/Frontend.h"
#include "fshadergl.h"
#include "gameaudio.h"

#include <QMatrix4x4>
#include <QObject>
#include <QPointer>
#include <QVector4D>
#include <qopengl.h>

#include <memory>
#include <vector>

class QOpenGLShaderProgram;
class QOpenGLWidget;

// Draws the game with OpenGL 2.0 or OpenGL ES 2.0: every quad goes through a shader, and the
// matrix stack is kept here instead of in the driver. The same code runs on desktops and phones.
class FrontendGL : public QObject, public ppvs::Frontend {
	Q_OBJECT

public:
	FrontendGL(QOpenGLWidget* gl, GameAudio* audio, ppvs::FeInput& input, QObject* parent = nullptr);
	~FrontendGL() override;

	// State the renderer expects in each context it draws with. Every game window has its own
	// context (the objects in it are shared, the state is not).
	static void setupContextState();

	ppvs::FeImage* loadImage(const char* nameu8) override;
	ppvs::FeImage* loadImage(const std::string& nameu8) override;
	ppvs::FeShader* loadShader(const char* source) override;
	ppvs::FeFont* loadFont(const char* nameu8, double fontSize) override;
	ppvs::FeSound* loadSound(const char* nameu8) override;
	ppvs::FeSound* loadSound(const std::string& nameu8) override;

	void musicEvent(ppvs::FeMusicEvent event) override;
	void musicVolume(float volume, bool fever) override;
	ppvs::FeInput inputState(int pl) override;

	void pushMatrix() override;
	void popMatrix() override;
	void identity() override;
	void translate(float x, float y, float z) override;
	void rotate(float v, float x, float y, float z) override;
	void scale(float x, float y, float z) override;

	ppvs::ViewportGeometry viewport() override;
	bool hasShaders() override;

	void setBlendMode(ppvs::BlendingMode b) override;
	void setColor(int r, int g, int b, int a) override;
	void unsetColor() override;
	void setDepthFunction(ppvs::DepthFunction d) override;
	void clearDepth() override;
	void enableAlphaTesting(float tolerance) override;
	void disableAlphaTesting() override;
	void drawRect(ppvs::FeImage* image, double subx, double suby, double subw, double subh) override;

	void clear() override;
	void swapBuffers() override;

	// Draws a whole texture (id 0: none) as a w x h quad at the current position.
	void drawTexture(GLuint texture, float w, float h);

	// The game shader drawRect uses instead of the built-in one, or none.
	void setActiveShader(FShaderGL* shader);

	// Vertex shader for the built-in program and the game's shaders, and the header put in
	// front of every fragment shader.
	static const char* vertexShaderSource();
	static QByteArray fragmentHeader();

signals:
	void musicStateChanged(int);
	void musicVolumeChanged(float, bool);

private:
	// A quad: x, y, u, v for each corner, as a triangle strip.
	void drawQuad(GLuint texture, const float (&vertices)[16]);
	bool ensureProgram();

	QOpenGLWidget* gl;
	GameAudio* audio;
	ppvs::FeInput& input;

	std::unique_ptr<QOpenGLShaderProgram> mProgram;
	bool mProgramFailed = false;
	int mMvpLocation = -1;
	int mColorLocation = -1;
	int mUseTextureLocation = -1;
	int mAlphaRefLocation = -1;
	int mTextureLocation = -1;

	QPointer<FShaderGL> mActiveShader;

	QMatrix4x4 mProjection;
	QMatrix4x4 mModelView;
	std::vector<QMatrix4x4> mStack;
	QVector4D mColor { 1.f, 1.f, 1.f, 1.f };
	float mAlphaRef = -1.f; // alpha testing is off when negative
};
