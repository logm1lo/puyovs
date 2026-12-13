#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <qopengl.h>

#include "../Puyolib/Frontend.h"

class QOpenGLWidget;

class FImageGL : public ppvs::FeImage, public QObject {
public:
	FImageGL(const QString& fn, QOpenGLWidget* gl, QObject* parent);
	~FImageGL() override;

	int width() override;
	int height() override;
	// For drawing: the texture and its size, or 0 when the image could not be loaded.
	GLuint textureId() const { return valid() ? GLuint(id) : 0; }
	int textureWidth() const { return w; }
	int textureHeight() const { return h; }
	bool valid() const { return id != 0 && w > 0 && h > 0; }

	ppvs::FePixel pixel(int x, int y) override;

	bool error() override;
	void setFilter(ppvs::FilterType) override;

private:
	QImage tx;
	int w, h, id;
	QString fn;
};
