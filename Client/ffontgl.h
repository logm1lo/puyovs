#pragma once

#include <QFont>
#include <QObject>
#include <qopengl.h>

#include "../Puyolib/Frontend.h"

class FrontendGL;
class QOpenGLWidget;

class FTextGL : public ppvs::FeText, public QObject {
public:
	FTextGL(GLuint id, GLuint w, GLuint h, FrontendGL* frontend, QObject* parent = nullptr);
	~FTextGL() override;

	void draw(float x, float y) override;

private:
	GLuint id, w, h;
	FrontendGL* frontend;
};

class FFontGL : public ppvs::FeFont, public QObject {
public:
	FFontGL(const QString& fn, double fontSize, QOpenGLWidget* gl, FrontendGL* frontend);

	QImage renderTextline(const QString& line) const;
	ppvs::FeText* render(const char* str) override;

private:
	QOpenGLWidget* gl;
	FrontendGL* frontend;
	QFont font;
};
