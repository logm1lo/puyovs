#include "Animation.h"
#include "AssetPath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <utility>

namespace ppvs {

Animation::Animation()
{
	m_t = 1000;
	m_duration = 120;
	m_error = true;
}

Animation::~Animation()
{
	clearSprites();
	clearSounds();
}

namespace {

// Bind chains deeper than this are cut off when drawing (cycles are already refused at load).
constexpr int kMaxBindDepth = 32;
constexpr std::size_t kMaxPathNodes = 1024;

// Results of the easing functions go into float-to-int conversions in Sprite; keep them finite
// and in a range where those conversions are defined.
double clampCurve(double v, double fallback)
{
	if (!std::isfinite(v))
		return fallback;
	return std::clamp(v, -1.0e6, 1.0e6);
}

}

void Animation::reset(GameData* g, PosVectorFloat offsetPos, float scale, std::string folder, int maxTime)
{
	m_gameData = g;
	clearSprites();
	clearSounds();
	m_paths.clear();
	m_script = ScriptElement {};
	m_sourceFolder = std::move(folder);
	m_offset = offsetPos;
	m_globalScale = scale;
	m_duration = maxTime;
	m_error = true;
}

void Animation::init(GameData* g, PosVectorFloat offsetPos, float scale, std::string folder, const std::string& scriptName, int maxTime)
{
	reset(g, offsetPos, scale, std::move(folder), maxTime);

	// No animation folder: fail instead of loading a script from the working directory.
	if (m_sourceFolder.empty())
		return;

	std::string error;
	if (!loadAnimationScript(m_sourceFolder + scriptName, m_script, &error)) {
		std::cout << m_sourceFolder + scriptName + " could not be loaded: " + error << std::endl;
		return;
	}
	setup();
}

void Animation::initFromData(GameData* g, PosVectorFloat offsetPos, float scale, std::string folder, const char* data, std::size_t size, int maxTime)
{
	reset(g, offsetPos, scale, std::move(folder), maxTime);
	if (!parseAnimationScript(data, size, m_script))
		return;
	setup();
}

void Animation::setup()
{
	if (m_script.name != "animations")
		return;
	const ScriptElement* init = m_script.firstChild("init");
	if (!init)
		return;
	m_error = false;

	for (const ScriptElement& item : init->children) {
		const std::string* name = item.attribute("name");
		if (!name || name->empty())
			continue; // Must have a name!

		if (item.name == "sprite") {
			loadSprite(item, *name);
		} else if (item.name == "path") {
			Nodes& nodes = m_paths[*name];
			for (const ScriptElement& node : item.children) {
				int x, y;
				if (node.name == "node" && node.intAttribute("x", x) && node.intAttribute("y", y) && nodes.size() < kMaxPathNodes)
					nodes.emplace_back(static_cast<float>(x), static_cast<float>(y));
			}
		} else if (item.name == "sound") {
			for (const ScriptElement& file : item.children) {
				if (file.name == "file")
					newSound(*name, file.text);
			}
		}
	}
}

void Animation::loadSprite(const ScriptElement& element, const std::string& name)
{
	const std::string* before = element.attribute("before");

	for (const ScriptElement& child : element.children) {
		if (child.name == "image") {
			newSprite(name, child.text, before ? *before : std::string());
		} else if (child.name == "rect") {
			int x, y, width, height;
			if (child.intAttribute("x", x) && child.intAttribute("y", y) && child.intAttribute("width", width) && child.intAttribute("height", height))
				setRect(name, static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
		} else if (child.name == "center") {
			int x, y;
			if (child.intAttribute("x", x) && child.intAttribute("y", y))
				setCenter(name, static_cast<float>(x), static_cast<float>(y));
		} else if (child.name == "blend") {
			if (const std::string* mode = child.attribute("mode"))
				setBlendMode(name, *mode);
		}
	}

	// Binds are applied after the whole <sprite>, so <bind> may come before <image>.
	for (const ScriptElement& child : element.children) {
		int x, y;
		const std::string* parent = child.attribute("parent");
		if (child.name == "bind" && parent && child.intAttribute("x", x) && child.intAttribute("y", y))
			bindSprite(name, *parent, static_cast<float>(x), static_cast<float>(y));
	}
}

void Animation::bindSprite(const std::string& child, const std::string& parent, float x, float y)
{
	// Both sprites must exist, the parent defined earlier; a sprite binds once; no cycles.
	if (child == parent || !spriteExists(child) || !spriteExists(parent))
		return;
	if (!m_sprites[child].parent.empty())
		return;
	std::string up = parent;
	for (std::size_t steps = 0; !up.empty(); ++steps) {
		if (up == child || steps > m_sprites.size())
			return;
		up = m_sprites[up].parent;
	}
	m_sprites[child].parent = parent;
	addChild(parent, child, x, y);
}

void Animation::playAnimation()
{
	if (m_error) {
		return;
	}

	// The timer t runs from 0 to 120 (2 seconds)
	if (m_t <= m_duration) {
		// animationName must be set beforehand
		if (m_animationName.empty()) {
			return;
		}

		if (const ScriptElement* anim = m_script.firstChild(m_animationName.c_str())) {
			for (const ScriptElement& event : anim->children) {
				if (event.name != "event")
					continue;
				// Start time must be defined, and reached
				int startTime;
				if (!event.intAttribute("start", startTime) || startTime > m_t)
					continue;
				for (const ScriptElement& keyFrame : event.children)
					runKeyFrame(keyFrame, startTime);
			}
			m_t++;
		}
	}

	if (m_t > m_duration && m_t < 900) {
		// End animation: hide all sprites
		for (auto& sprite : m_sprites) {
			sprite.second.transparency = 0;
		}
		m_t = 1000;
	}
}

void Animation::runKeyFrame(const ScriptElement& keyFrame, const int startTime)
{
	const std::string& kind = keyFrame.name;

	// Play sound
	if (startTime == m_t && kind == "playSound") {
		if (const std::string* soundName = keyFrame.attribute("name"))
			playSound(*soundName);
	}

	// Set loop point
	if (kind == "loop") {
		int time = m_t;
		if (keyFrame.intAttribute("t", time))
			m_t = std::clamp(time, 0, std::max(m_duration, 0));
	}

	// All animation functions must point to a sprite name!
	const std::string* namePtr = keyFrame.attribute("name");
	if (!namePtr)
		return;
	const std::string& spriteName = *namePtr;

	// Instantly change sprite property
	if (kind == "rect") {
		int x, y, width, height;
		if (keyFrame.intAttribute("x", x) && keyFrame.intAttribute("y", y) && keyFrame.intAttribute("width", width) && keyFrame.intAttribute("height", height))
			setRect(spriteName, static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
	}
	if (kind == "center") {
		int x, y;
		if (keyFrame.intAttribute("x", x) && keyFrame.intAttribute("y", y))
			setCenter(spriteName, static_cast<float>(x), static_cast<float>(y));
	}
	if (kind == "position") {
		int x, y;
		if (keyFrame.intAttribute("x", x) && keyFrame.intAttribute("y", y))
			setPosition(spriteName, static_cast<float>(x), static_cast<float>(y));
	}
	if (kind == "blend") {
		if (const std::string* mode = keyFrame.attribute("mode"))
			setBlendMode(spriteName, *mode);
	}

	// Duration of a function must be defined, and not over yet
	int duration;
	if (!keyFrame.intAttribute("duration", duration))
		return;
	if (static_cast<long long>(m_t) > static_cast<long long>(startTime) + duration)
		return;

	std::string type = "none";
	if (const std::string* t = keyFrame.attribute("type"))
		type = *t;

	double startVal, endVal, alpha = 0, beta = 0;
	if (!keyFrame.doubleAttribute("startVal", startVal) || !keyFrame.doubleAttribute("endVal", endVal))
		return;
	keyFrame.doubleAttribute("alpha", alpha);
	keyFrame.doubleAttribute("beta", beta);
	const double progress = duration > 0 ? (static_cast<double>(m_t) - startTime) / duration : 1.0;
	const auto value = static_cast<float>(getLocalTimer(type, startVal, endVal, progress, alpha, beta));

	// Animation
	if (kind == "scaleX") {
		setScaleX(spriteName, value);
	} else if (kind == "scaleY") {
		setScaleY(spriteName, value);
	} else if (kind == "transparency") {
		setTransparency(spriteName, value);
	} else if (kind == "rotation") {
		setAngle(spriteName, value);
	} else if (kind == "move") {
		if (const std::string* path = keyFrame.attribute("path"))
			move(spriteName, *path, value);
	} else if (kind == "color") {
		if (const std::string* rgb = keyFrame.attribute("rgb"))
			setColor(spriteName, *rgb, value);
	}
}

// Draw all sprites
void Animation::draw()
{
	updateSprites();
	for (const auto& drawSprite : m_drawSprites) {
		drawSprite->sprite->draw(m_gameData->front);
	}
}

// Define new sprite
void Animation::newSprite(const std::string& name, const std::string& image, const std::string& before)
{
	if (!m_gameData || !m_gameData->front)
		return;

	// Image names must stay inside the pack folder.
	std::string path;
	if (!resolveAssetPath(m_sourceFolder, image, path)) {
		std::cout << "Animation: refused image name in " << m_sourceFolder << std::endl;
		return;
	}
	FeImage* img = m_gameData->front->loadImage(path);
	if (img)
		img->setFilter(FilterType::LinearFilter);

	AnimationSprite& entry = m_sprites[name];
	if (entry.sprite) {
		// A second <image> for the same sprite replaces the picture only.
		entry.sprite->setImage(img);
		return;
	}
	entry.sprite = std::make_unique<Sprite>();
	entry.sprite->setImage(img);
	entry.angle = 0;
	entry.transparency = 0;
	entry.position = PosVectorFloat(0, 0);
	entry.pathPos = PosVectorFloat(0, 0);
	entry.scale = PosVectorFloat(1, 1);
	entry.childOffset = PosVectorFloat(0, 0);
	entry.parent.clear();

	auto at = m_drawSprites.end();
	if (!before.empty() && before != name && spriteExists(before))
		at = std::find(m_drawSprites.begin(), m_drawSprites.end(), &m_sprites[before]);
	m_drawSprites.insert(at, &entry);
}

void Animation::newSound(const std::string& name, const std::string& buffer)
{
	if (!m_gameData || !m_gameData->front)
		return;
	std::string path;
	if (!resolveAssetPath(m_sourceFolder, buffer, path)) {
		std::cout << "Animation: refused sound name in " << m_sourceFolder << std::endl;
		return;
	}
	setBuffer(m_sounds[name], m_gameData->front->loadSound(path));
}

// Add child to parent. Both must exist.
void Animation::addChild(const std::string& parent, const std::string& child, const float x, const float y)
{
	if (!spriteExists(parent) || !spriteExists(child))
		return;
	m_sprites[parent].children.push_back(child);
	m_sprites[child].transparency = 1; // Child's transparency is 1 by default
	m_sprites[child].childOffset.x = x;
	m_sprites[child].childOffset.y = y;
}

void Animation::setRect(const std::string& name, const float x, const float y, const float width, const float height)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].sprite->setSubRect(
		static_cast<int>(x),
		static_cast<int>(y),
		static_cast<int>(width),
		static_cast<int>(height));
}

void Animation::setCenter(const std::string& name, const float x, const float y)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].sprite->setCenter(
		static_cast<int>(x),
		static_cast<int>(y));
}

void Animation::setPosition(const std::string& name, const float x, const float y)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].position.x = x;
	m_sprites[name].position.y = y;
}

void Animation::setBlendMode(const std::string& name, std::string blend)
{
	if (!spriteExists(name))
		return;
	blend = Lower(blend);
	if (blend == "none")
		m_sprites[name].sprite->setBlendMode(BlendingMode::NoBlending);
	else if (blend == "add")
		m_sprites[name].sprite->setBlendMode(BlendingMode::AdditiveBlending);
	else if (blend == "multiply")
		m_sprites[name].sprite->setBlendMode(BlendingMode::MultiplyBlending);
	else if (blend == "alpha")
		m_sprites[name].sprite->setBlendMode(BlendingMode::AlphaBlending);
}

void Animation::setScaleX(const std::string& name, const float x)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].scale.x = x;
}

void Animation::setScaleY(const std::string& name, const float y)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].scale.y = y;
}

void Animation::setAngle(const std::string& name, const float x)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].angle = x;
}

void Animation::setTransparency(const std::string& name, const float x)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].transparency = x;
}

void Animation::setVisible(const std::string& name, const bool x)
{
	if (!spriteExists(name))
		return;
	m_sprites[name].sprite->setVisible(x);
}

static int hexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

bool parseColorPair(const std::string& text, unsigned int (&out)[6])
{
	// The rgb attribute comes from character packs. sscanf("#%2x...") also took one-digit
	// groups, spaces, signs and 0x prefixes; the format only ever meant two hex digits each.
	if (text.size() != 14 || text[0] != '#' || text[7] != '#')
		return false;
	for (int i = 0; i < 6; ++i) {
		const size_t at = static_cast<size_t>(1 + i * 2 + (i >= 3 ? 1 : 0));
		const int hi = hexDigit(text[at]);
		const int lo = hexDigit(text[at + 1]);
		if (hi < 0 || lo < 0)
			return false;
		out[i] = static_cast<unsigned int>(hi * 16 + lo);
	}
	return true;
}

void Animation::setColor(const std::string& name, const std::string& color, float x)
{
	if (!spriteExists(name))
		return;

	// Get rgb values from string
	unsigned int c[6];
	if (!parseColorPair(color, c))
		return;
	const unsigned int r1 = c[0], g1 = c[1], b1 = c[2], r2 = c[3], g2 = c[4], b2 = c[5];

	// Set color
	m_sprites[name].sprite->setColor(
		static_cast<float>(r1) + x * (static_cast<float>(r2) - static_cast<float>(r1)),
		static_cast<float>(g1) + x * (static_cast<float>(g2) - static_cast<float>(g1)),
		static_cast<float>(b1) + x * (static_cast<float>(b2) - static_cast<float>(b1)));
}

// Set position according to path
void Animation::move(const std::string& name, const std::string& path, float x)
{
	// Check if path has more than 1 node
	if (!spriteExists(name)) {
		return;
	}

	const auto pathIt = m_paths.find(path);
	if (pathIt == m_paths.end() || pathIt->second.empty()) {
		return;
	}

	if (m_paths[path].size() == 1) {
		m_sprites[name].pathPos.x = m_paths[path][0].x;
		m_sprites[name].pathPos.y = m_paths[path][0].y;
		return;
	}

	// Get total distance of path
	const float totalDist = getTotalDistance(path);
	if (totalDist == 0) // NOLINT(clang-diagnostic-float-equal)
		return; // Danger of dividing by 0

	// x must be between 0 and 1
	if (!std::isfinite(x)) {
		return;
	} else if (x >= 0 && x < 1) {
		const PosVectorFloat pv = getPosition(path, x * totalDist);
		m_sprites[name].pathPos.x = pv.x;
		m_sprites[name].pathPos.y = pv.y;
	} else if (x < 0) {
		// Extrapolate from start
		const PosVectorFloat pv = getPositionExtra(path, x, totalDist, true);
		m_sprites[name].pathPos.x = pv.x;
		m_sprites[name].pathPos.y = pv.y;
	} else if (x >= 1) {
		// Extrapolate from end
		const PosVectorFloat pv = getPositionExtra(path, x - 1, totalDist, false);
		m_sprites[name].pathPos.x = pv.x;
		m_sprites[name].pathPos.y = pv.y;
	}
}

void Animation::playSound(const std::string& name)
{
	// Unknown names (no <sound> with that name in <init>) are ignored.
	const auto it = m_sounds.find(name);
	if (it != m_sounds.end() && m_gameData && m_gameData->playSounds)
		it->second.play(m_gameData);
}

// A sprite exists once its <image> has been loaded.
bool Animation::spriteExists(const std::string& name)
{
	const auto it = m_sprites.find(name);
	return it != m_sprites.end() && it->second.sprite;
}

void Animation::clearSprites()
{
	m_drawSprites.clear();
	m_sprites.clear();
}

void Animation::clearSounds()
{
	m_sounds.clear();
}

// Updates all properties of the sprite
void Animation::updateSprites()
{
	for (auto& [name, sprite] : m_sprites) {
		// Do not update if it's a child, or if it never got an image
		if (!sprite.parent.empty() || !sprite.sprite) {
			continue;
		}

		sprite.sprite->setPosition(
			(sprite.position.x + sprite.pathPos.x) * m_globalScale + m_offset.x,
			(sprite.position.y + sprite.pathPos.y) * m_globalScale + m_offset.y);
		sprite.sprite->setScaleX(sprite.scale.x * m_globalScale);
		sprite.sprite->setScaleY(sprite.scale.y * m_globalScale);
		sprite.sprite->setRotation(sprite.angle);
		sprite.sprite->setTransparency(sprite.transparency);
		updateChildren(name, 0);
	}
}

void Animation::updateChildren(const std::string& parent, const int depth)
{
	if (depth > kMaxBindDepth || !spriteExists(parent))
		return;
	AnimationSprite& parentSprite = m_sprites[parent];
	for (size_t i = 0; i < parentSprite.children.size(); i++) {
		const std::string& child = parentSprite.children[i];
		if (!spriteExists(child))
			continue;
		const AnimationSprite& childSprite = m_sprites[child];

		// Scale
		const float psx = parentSprite.sprite->getScaleX();
		const float psy = parentSprite.sprite->getScaleY();
		const float csx = childSprite.scale.x;
		const float csy = childSprite.scale.y;
		childSprite.sprite->setScaleX(psx * csx);
		childSprite.sprite->setScaleY(psy * csy);

		// Rotation
		const float pr = parentSprite.sprite->getAngle();
		const float cr = childSprite.angle;
		childSprite.sprite->setRotation(pr + cr);

		// Transparency
		const float pt = parentSprite.sprite->getTransparency();
		const float ct = childSprite.transparency;
		childSprite.sprite->setTransparency(pt * ct);

		// Position
		const float px = (parentSprite.sprite->getX() - m_offset.x) / m_globalScale;
		const float py = (parentSprite.sprite->getY() - m_offset.y) / m_globalScale;
		const float cx = childSprite.position.x + childSprite.pathPos.x + childSprite.childOffset.x;
		const float cy = childSprite.position.y + childSprite.pathPos.y + childSprite.childOffset.y;
		const float r = sqrt(cx * cx * psx * psx + cy * cy * psy * psy);
		const float a = atan2(-cy * psy, cx * psx) * 180 / kPiF;
		childSprite.sprite->setPosition(
			m_offset.x + (px + r * cos((pr + a) * kPiF / 180)) * m_globalScale,
			m_offset.y + (py + r * sin((pr + a) * kPiF / -180)) * m_globalScale);

		// Update children
		updateChildren(child, depth + 1);
	}
}

void Animation::resetSprites()
{
	for (auto& sprite : m_sprites) {
		sprite.second.pathPos.x = 0;
		sprite.second.pathPos.y = 0;
		sprite.second.position.x = 0;
		sprite.second.position.y = 0;
		sprite.second.scale.x = 1;
		sprite.second.scale.y = 1;
		sprite.second.angle = 0;
		sprite.second.transparency = 0;
		if (!sprite.second.parent.empty()) {
			sprite.second.transparency = 1;
		}
	}
}

double Animation::getLocalTimer(const std::string& type, const double startVal, const double endVal, const double t, const double alpha, const double beta) const
{
	// Input t must go from 0 to 1
	double out = 0;
	if (type == "linear")
		out = (endVal - startVal) * t + startVal;
	else if (type == "quadratic")
		out = (endVal - startVal) * t * t + startVal;
	else if (type == "squareroot")
		out = (endVal - startVal) * pow(t, 0.5) + startVal;
	else if (type == "cubic")
		out = (endVal - startVal) * t * t * t + startVal;
	else if (type == "cuberoot")
		out = (endVal - startVal) * pow(t, 1.0 / 3.0) + startVal;
	else if (type == "exponential")
		out = (endVal - startVal) / (exp(alpha) - 1) * exp(alpha * t) + startVal - (endVal - startVal) / (exp(alpha) - 1);
	else if (type == "elastic") // beta=wave number
		out = (endVal - startVal) / (exp(alpha) - 1) * cos(beta * t * 2 * kPiD) * exp(alpha * t) + startVal - (endVal - startVal) / (exp(alpha) - 1);
	else if (type == "sin")
		out = startVal + endVal * sin(alpha * t * 2 * kPiD); // s=offset, e=amplitude, alpha=wave number
	else if (type == "cos")
		out = startVal + endVal * cos(alpha * t * 2 * kPiD); // s=offset, e=amplitude, alpha=wave number
	// exponential/elastic divide by exp(alpha) - 1, which is 0 for alpha = 0.
	return clampCurve(out, clampCurve(startVal, 0));
}

float Animation::getTotalDistance(const std::string& path)
{
	if (m_paths.count(path) == 0 || m_paths[path].size() <= 1) {
		return 0;
	}
	float distance = 0;

	for (auto it = m_paths[path].begin() + 1; it < m_paths[path].end(); ++it) {
		const PosVectorFloat diff = *(it - 1) - *it;
		distance += sqrt(diff.x * diff.x + diff.y * diff.y);
	}
	return distance;
}

PosVectorFloat Animation::getPosition(const std::string& path, const float target)
{
	float distance = 0;

	for (auto it = m_paths[path].begin() + 1; it < m_paths[path].end(); ++it) {
		const PosVectorFloat diff = *(it - 1) - *it;
		const float nodeDistance = sqrt(diff.x * diff.x + diff.y * diff.y);
		distance += nodeDistance;

		// Distance reached: interpolate
		if (distance > target) {
			const float overshoot = distance - target;
			const float ratio = overshoot / nodeDistance;
			PosVectorFloat out;
			out.x = (*it).x - ratio * ((*it).x - (*(it - 1)).x);
			out.y = (*it).y - ratio * ((*it).y - (*(it - 1)).y);
			return out;
		}
	}

	return {};
}

PosVectorFloat Animation::getPositionExtra(const std::string& path, const float target, const float totalDist, const bool start)
{
	PosVectorFloat diff;
	std::vector<PosVectorFloat>::iterator it;
	int x = 0;
	if (start) {
		// Get first nodes
		it = m_paths[path].begin() + 1;
		diff = *(it - 1) - *it;
		x = -1;
	} else {
		// Get end nodes
		it = m_paths[path].end() - 1;
		diff = *(it - 1) - *it;
	}

	// Get ratio of difference
	const float nodeDistance = sqrt(diff.x * diff.x + diff.y * diff.y);
	const float ratio = nodeDistance / totalDist;

	// Get direction
	PosVectorFloat out;
	out.x = (*(it + x)).x - target / ratio * diff.x;
	out.y = (*(it + x)).y - target / ratio * diff.y;
	return out;
}

}
