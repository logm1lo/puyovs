#pragma once

#include <QMap>
#include <QString>
#include <qopengl.h>

#include <memory>

class QOffscreenSurface;
class QOpenGLContext;

class GLManager;

extern GLManager* glMan;

struct GLTexture {
	GLuint id, w, h;
};

// Texture cache shared by every game window. Qt::AA_ShareOpenGLContexts (set in main) puts all
// QOpenGLWidget contexts in one share group, so a texture made in one window works in all of them.
class GLManager {
public:
	GLManager();
	~GLManager();

	// Makes a hidden context in the same share group current. A game window has no context of its
	// own until it is first shown, but games are set up (and challenge games run hidden) before
	// that; textures and shaders made here work in every window.
	bool makeOffscreenCurrent();

	// Needs a current OpenGL context. Returns a texture with id 0 if the image cannot be used.
	GLTexture loadTexture(const QString& name);

	static QString errorString(GLenum errorCode);
	static bool checkError(bool silent = false);

private:
	QMap<QString, GLTexture> mTextures;
	std::unique_ptr<QOffscreenSurface> mSurface;
	std::unique_ptr<QOpenGLContext> mContext;
};

void GlobalGLInit();
void GlobalGLDeInit();
