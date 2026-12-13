#pragma once

#include "../Puyolib/Frontend.h"

#include <QObject>
#include <memory>
#include <string>

class FrontendGL;
class QOpenGLShaderProgram;

// A fragment shader from the game, linked with the frontend's vertex shader. The game's source
// reads v_texCoord (and may read v_color); FrontendGL::fragmentHeader() declares them.
class FShaderGL : public ppvs::FeShader, public QObject {
public:
	FShaderGL(const char* source, FrontendGL* frontend);
	~FShaderGL() override;

	bool setSource(const char* src) override;

	bool setParameter(const char* param, double value) override;
	bool setParameter(const char* param, double x, double y, double z, double w) override;
	bool setCurrentTexture(const char* param) override;

	bool compile() override;
	void bind() override;
	void unbind() override;

	// The linked program, or null if it did not build.
	QOpenGLShaderProgram* program() const { return mProgram.get(); }

private:
	// Runs f with the program bound, then binds back whatever program was in use.
	template <typename F>
	bool withProgram(const char* param, F f);

	FrontendGL* mFrontend;
	std::string mSource;
	std::unique_ptr<QOpenGLShaderProgram> mProgram;
	int mTextureLocation = -1;
};
