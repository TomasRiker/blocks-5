#include "pch.h"
#include "object.h"
#include "conveyorbelt.h"
#include "elevator.h"
#include "player.h"
#include "tileset.h"
#include "presets.h"
#include "particlesystem.h"
#include "teleportspiral.h"
#include "engine.h"
#include "gui.h"
#include "font.h"

// How brightly an object that has called flash() lights up, and how fast that
// dies away: the decay of Level::update()'s flash, a fifth less per tick and
// off below 1/256 - 25 ticks, half a second. Both are taste. extern, because
// the HUD icons light up with the same numbers.
extern const float FLASH_STRENGTH = 1.0f;
extern const float FLASH_DECAY = 0.8f;

// The flight a collected item makes to whoever took it. It rides on the fade
// disappear(0.2f) already runs, ten ticks, and is a transform in render()
// alone: no position changes, so nothing the logic reads moves. All three are
// taste: EASE is the power the flight is eased with, 1 a straight line and
// higher lingering where the item lay before arriving faster; SHRINK is the
// share of its size left at the end; SPIN is the turn on the way, in degrees.
const float COLLECT_EASE = 2.0f;
const float COLLECT_SHRINK = 0.4f;
const float COLLECT_SPIN = 180.0f;

// Added to a beam's traced points when it is drawn. Laser and
// LightBarrierSender trace from getShownPositionInPixels() + 7.5, the centre
// of pixel 7, but the emitters' art (the laser's ruby, the light barrier's
// lens) is symmetric about the cell's centre line between pixels 7 and 8 in
// every shipped skin. The traced points cannot move, since the hit test reads
// them. Centred on that boundary, every cross-width must be an even number of
// pixels: an odd width puts both edges on pixel centres, where the fill rule
// decides, and a width below one pixel lights nothing.
extern const float BEAM_DRAW_OFFSET = 0.5f;

// What is left to see of a block at the end of the conversion. Not 0: it is
// solid until the last tick, and an invisible obstacle would be a bug and not
// an effect.
static const float CONVERSION_GHOST = 0.22f;

// The drawn position (updateGlide). A step whose start finds the object still
// at least GLIDE_MIN_LAG cells short of the cell it is leaving continues a
// movement, anything later is a step of its own and keeps the shown easing.
// GLIDE_STOP_LAG is the least distance, in ticks at the run's pace, that the
// drawn position keeps behind the logical one when the next step is due: what
// is left there when no step comes is the stop, so the larger it is, the
// softer the stop and the further behind the drawing walks. GLIDE_PACE_WEIGHT
// is the share the latest interval between steps has in the expected one,
// below 1 so that an enemy's uneven steps still make an even walk. All three
// are taste.
static const float GLIDE_MIN_LAG = 0.05f;
static const float GLIDE_STOP_LAG = 1.5f;
static const float GLIDE_PACE_WEIGHT = 0.5f;

// The shortest interval that counts as a pace, in ticks: a held key, gravity
// and ice all step every fourth. Anything sooner is two movements overlapping
// (a turn right after a step, a push over an edge, a walk on an elevator), and
// taken for a pace it would cover most of a cell in one tick.
static const float GLIDE_MIN_INTERVAL = 4.0f;

// How far behind the cell an object with a pace of its own (steadyInterval) is
// drawn at the end of every step, in ticks at that pace. At 1 it arrives in the
// very tick the next step is due in, and stops there at once if none comes.
// More makes the stop softer and the drawing trail further behind the shown
// position, which decides whether Bob still gets onto an elevator. Less than 1
// makes it wait on every cell.
static const float GLIDE_STEADY_LAG = 1.0f;

// How far an object that burns up is drawn towards its cell per tick, in cells,
// before it goes up in flames there: the pace of a walk. Taste, but the object
// is gone ten ticks after it died, so much less and it would never arrive.
static const float BURN_ARRIVAL_PACE = 0.25f;

int Object::nextFallingDepth = 1000000;

Object::Object(Level& level,
			   int depth) : level(level), depth(depth)
{
	level.addObject(this);
	position = shownPosition = Vec2i(0, 0);
	noCollect = 0.0f;
	flags = 0;
	ghost = false;
	destroyTime = 0;
	deathCountDown = 1.0f;
	fadeFrom = 1.0f;
	burnsOnArrival = false;
	collectFlight = false;
	collectorUID = 0;
	collectTarget = Vec2f(0.0f, 0.0f);
	passerUID = 0;
	passerDistSq = 0.0;
	passerCell = Vec2i(-1, -1);
	glowJitter = 0.0f;
	conversionProgress = 0.0f;
	deathSpeed = 0.0f;
	newDeathCountDown = 1.0f;
	newDeathSpeed = 0.0f;
	newDeathTime = -1;
	interpolation = 0.3;
	collisionSound = "";
	moved = false;
	lastMoveDir = Vec2i(0, 0);
	teleporting = 0.0f;
	teleportFailed = false;
	oldDepth = depth;
	falling = 0.0f;
	mass = 0;
	uid = 0;
	batchNumber = 0;
	fall = 0;
	lastHashedAt = -1;
	removed = false;
	flashAmount = 0.0f;
	flashLayer = RL_MAIN;
	renderLayers = 0;
	sayText = "";
	sayTime = 0.0f;
	sayAlpha = 0.0f;
	shadowPass = false;
	slideDir = -1;
	slideMove = false;
	onConveyorBelt = 0;
	glide.mode = GLIDE_FOLLOW;
	glide.offset = glide.correction = Vec2f(0.0f, 0.0f);
	for(int k = 0; k < GLIDE_TRAIL; k++) glide.trail[k] = position;
	glide.sinceStep = 1000;
	glide.interval = 0.0f;
	glide.behind = 0.0f;
	glide.speed = 0.0f;
	glide.decay = 0.0f;
	glide.carrier = 0;
	glide.before = Vec2f(0.0f, 0.0f);
	steadyInterval = 0;
}

Object::~Object()
{
}

void Object::render(RenderLayer layer,
					const Vec2i& offset,
					const Vec4f& color)
{
	// The counters a tick moves on by a fixed step, drawn on by the share of
	// a tick the frame stands past the last (getTickFraction), as far as the
	// next tick would take them if nothing else happened: the fade and the
	// fall, and the teleport in getShownTeleporting().
	const float fraction = level.getTickFraction();
	float shownDeathCountDown = deathCountDown;
	float shownFalling = falling;
	const float shownTeleporting = getShownTeleporting();
	if(fraction != 0.0f)
	{
		if(newDeathTime == -1) shownDeathCountDown -= deathSpeed * 0.02f * fraction;
		if(falling > 0.0f) shownFalling += 0.02f * fraction;
	}

	// Still on its way into the fire it is whole, and fades from there on in
	// what is left of its countdown.
	if(burnsOnArrival) shownDeathCountDown = 1.0f;
	else shownDeathCountDown /= fadeFrom;

	// A block being converted fades towards CONVERSION_GHOST.
	const float converting = 1.0f - conversionProgress * (1.0f - CONVERSION_GHOST);
	Vec4f realColor(color.r, color.g, color.b, color.a * shownDeathCountDown * converting);

	// The object's light fades along with its sprites.
	float shineScale = realColor.a;

	// Whether this pass draws the beams and the sparkles of a teleport too
	const bool spiralling = shownTeleporting != 0.0f && layer == RL_MAIN && !shadowPass;

	Renderer& renderer = Renderer::inst();
	renderer.push();

	if(!(flags & OF_PROXY))
	{
		if(layer == RL_WIRE) renderer.translate(static_cast<float>(offset.x), static_cast<float>(offset.y));
		else
		{
			Vec2i sp = getDrawnPositionInPixels() + offset;
			renderer.translate(static_cast<float>(sp.x), static_cast<float>(sp.y));
		}

		// Not the wires: they are drawn where their pins are, and a part
		// falling or teleported would swing them about the screen's corner.
		// The light shrinks down a hole with its object and flies with it to
		// whoever collected it, or a diamond's shine would stay behind.
		if(layer != RL_WIRE)
		{
			if(shownTeleporting != 0.0f)
			{
				// The sprites draw themselves as a spiral (rebuildSprites).
				// What is left is the beam it winds round, the other cell's
				// beam, the dust in both and the sparkles, from the back to
				// the front, and under it all the swirl on the floor. The
				// object's own light stays on the cell and fades, out on the
				// one and in on the other.
				const TeleportSpiral spiral(shownTeleporting, teleportFailed);
				const Vec2i corner = getDrawnPositionInPixels();
				const Vec2f from = static_cast<Vec2f>(teleportingFrom * 16 - corner);
				const Vec2f to = static_cast<Vec2f>(teleportingTo * 16 - corner);

				// One that leads to itself needs only the one beam.
				const float toAlpha = teleportingTo == teleportingFrom ? 0.0f : realColor.a;

				if(spiralling)
				{
					spiral.renderSparkles(level.getParticlesTexture(), realColor.a, false);
					sprites.setCoils(Sprites::COILS_BEHIND);
					onRender(layer, realColor);
					spiral.renderBeam(TeleportSpiral::START, from, realColor.a);
					spiral.renderBeam(TeleportSpiral::TARGET, to, toAlpha);
					spiral.renderDust(TeleportSpiral::START, from, realColor.a);
					spiral.renderDust(TeleportSpiral::TARGET, to, toAlpha);
					sprites.setCoils(Sprites::COILS_BEFORE);
				}
				else if(layer == RL_FLOOR) spiral.renderSwirl(realColor.a);
				else if(layer == RL_LIGHT)
				{
					const float jitter = 0.95f + 0.05f * glowJitter;
					spiral.renderBeamLight(TeleportSpiral::START, from, jitter * realColor.a);
					spiral.renderBeamLight(TeleportSpiral::TARGET, to, jitter * toAlpha);

					// for the sparks that fly from a target that was taken
					const float sparkShine = spiral.getSparkShine();
					if(sparkShine > 0.0f) level.renderShine(jitter * sparkShine, 1.0f, to);
					shineScale *= spiral.getShine();
				}
				else if(layer == RL_SPARKLE)
				{
					spiral.renderSwirl(realColor.a);
					spiral.renderDust(TeleportSpiral::START, from, realColor.a);
					spiral.renderDust(TeleportSpiral::TARGET, to, toAlpha);
					spiral.renderSparkles(level.getParticlesTexture(), realColor.a, false);
					spiral.renderSparkles(level.getParticlesTexture(), realColor.a, true);
				}
			}
			else if(shownFalling > 0.0f)
			{
				float f = 1.0f / (1.0f + 4.0f * shownFalling);
				float size = 16.0f * f;
				float add = (16.0f - size) * 0.5f;
				renderer.translate(add, add);
				renderer.scale(f, f);
				renderer.rotate(shownFalling * 120.0f);
				realColor.r *= f;
				realColor.g *= f;
				realColor.b *= f;

				// The light dims on the way down already, not only in the
				// short fade at the end.
				shineScale *= 1.0f - 0.5f * shownFalling;
			}
			else if(collectFlight)
			{
				// deathCountDown runs from 1 where the item was taken to 0
				// where it has gone, so 1 - it is how far along the flight is;
				// the fade above reads the same number. It starts at 0.9999,
				// so only the top end can be passed, by the tick that takes it
				// below zero. Not clamp(): it returns a reference to whichever
				// argument won, here a temporary.
				float t = 1.0f - shownDeathCountDown;
				if(t > 1.0f) t = 1.0f;
				const float e = powf(t, COLLECT_EASE);
				// Towards where the collector is drawn in this frame, which
				// between ticks is ahead of the target the tick took.
				Vec2f target = collectTarget;
				const Object* p_collector = collectorUID ? level.getObjectByUID(collectorUID) : 0;
				if(p_collector) target = p_collector->getDrawnPosition();
				const Vec2f d = (target - getDrawnPosition()) * 16.0f * e;
				const float f = 1.0f - (1.0f - COLLECT_SHRINK) * e;

				// About the cell's centre, not the matrix's corner, so the
				// item turns where it flies instead of swinging away.
				renderer.translate(d.x, d.y);
				renderer.translate(8.0f, 8.0f);
				renderer.rotate(e * COLLECT_SPIN);
				renderer.scale(f, f);
				renderer.translate(-8.0f, -8.0f);
			}
		}
	}

	level.setShineScale(shineScale);
	onRender(layer, realColor);
	sprites.setCoils(Sprites::COILS_ALL);
	level.setShineScale(1.0f);

	// The flash: the sprites once more, additively. The sprite colour cannot
	// carry it, since five of the seven switches are already white and the
	// vertex stage clamps colour at 1; the sprite's colour still scales the
	// addition, so a tinted switch lights up in its own colour. Only on
	// flashLayer, and not in the shadow pass, where it would be a bright spot
	// in the middle of the shadow.
	if(flashAmount > 0.0f && layer == flashLayer && !shadowPass)
	{
		renderer.setBlend(BM_ADDITIVE);
		Engine::inst().renderSprites(sprites, Vec4f(flashAmount, flashAmount, flashAmount, realColor.a));
		renderer.setBlend(BM_NORMAL);
	}

	if(spiralling) TeleportSpiral(shownTeleporting).renderSparkles(level.getParticlesTexture(), realColor.a, true);

	if(layer == RL_OVERLAY &&
	   sayTime > 0.0f &&
	   !sayText.empty())
	{
		Font* p_font = GUI::inst().getFont();

		Font::Options options = p_font->getOptions();
		options.italic = 4;
		p_font->pushOptions();
		p_font->setOptions(options);

		Vec2i dim;
		std::string str = localizeString(sayText);
		p_font->measureText(str, &dim, 0);
		dim += Vec2i(10, 10);

		Vec2i p(getShownPositionInPixels() + offset);
		int mirrorX = p.x + 20 + 15 + dim.x - 25 >= 640 ? -1 : 1;
		int mirrorY = p.y + 20 + 15 + dim.y >= 400 ? -1 : 1;

		renderer.push();

		renderer.translate(8.0f, 8.0f);
		if(mirrorX == -1) renderer.scale(-1.0f, 1.0f);
		if(mirrorY == -1) renderer.scale(1.0f, -1.0f);
		renderer.translate(8.0f, 8.0f);

		// The tail is a triangle: a quad with its last corner doubled draws
		// it and a second triangle of no area.
		const float top = 0.85f * sayAlpha;
		const float bottom = 0.6f * sayAlpha;
		const Vec4f fill(0.75f, 0.75f, 1.0f, top);
		const float right = static_cast<float>(15 + dim.x - 25);
		const float low = static_cast<float>(15 + dim.y);
		const Vec2f tail[4] = {Vec2f(2.0f, 2.0f), Vec2f(15.0f, 15.0f), Vec2f(5.0f, 15.0f), Vec2f(5.0f, 15.0f)};
		const Vec2f flat[4] = {Vec2f(8.5f, 8.5f), Vec2f(8.5f, 8.5f), Vec2f(8.5f, 8.5f), Vec2f(8.5f, 8.5f)};
		renderer.quad(renderer.state(), tail, flat, fill);
		const Vec2f body[4] = {Vec2f(-10.0f, 15.0f), Vec2f(right, 15.0f), Vec2f(right, low), Vec2f(-10.0f, low)};
		const Vec4f bodyColors[4] = {fill, fill, Vec4f(0.75f, 0.75f, 1.0f, bottom), Vec4f(0.75f, 0.75f, 1.0f, bottom)};
		renderer.quad(renderer.state(), body, flat, bodyColors);

		std::vector<Vec2f> outline;
		outline.push_back(Vec2f(2.0f, 2.0f));
		outline.push_back(Vec2f(15.0f, 15.0f));
		outline.push_back(Vec2f(right, 15.0f));
		outline.push_back(Vec2f(right, low));
		outline.push_back(Vec2f(-10.0f, low));
		outline.push_back(Vec2f(-10.0f, 15.0f));
		outline.push_back(Vec2f(5.0f, 15.0f));
		renderer.polyline(outline, 1.0f, Vec4f(0.0f, 0.0f, 0.0f, 0.9f * sayAlpha), true);

		renderer.pop();

		Vec2i textPosition(3 * mirrorX, 28 * mirrorY);
		if(mirrorX == -1) textPosition.x -= dim.x - 10;
		if(mirrorY == -1) textPosition.y -= dim.y - 10;
		p_font->renderText(str, Vec2i(8, 7) + textPosition, Vec4f(1.0f, 1.0f, 1.0f, sayAlpha));

		p_font->popOptions();
	}

	renderer.pop();
}

void Object::update()
{
	if(noCollect > 0.0f)
	{
		noCollect -= 0.02f;
		if(noCollect < 0.0f) noCollect = 0.0f;
	}

	if(sayTime > 0.0f)
	{
		if(sayTime < 0.25f) sayAlpha = sayTime * 4.0f;
		else
		{
			sayAlpha += 4.0f * 0.02f;
			sayAlpha = min(sayAlpha, 1.0f);
		}

		sayTime -= 0.02f;
		if(sayTime < 0.0f)
		{
			sayText = "";
			sayTime = 0.0f;
			sayAlpha = 0.0f;
		}
	}

	if((flags & OF_PROXY))
	{
		// update the object
		onUpdate();

		// run the death countdown down
		deathCountDown -= deathSpeed * 0.02f;
		return;
	}

	if(isAlive() &&
	   teleporting == 0.0f &&
	   falling == 0.0f)
	{
		if(fall == -1)
		{
			fall = 0;

			// play the collision sound
			Engine::inst().playSound(collisionSound, false, 0.15f, -100);

			// The object has collided with another object. Which one is it?
			Object* p_obj = level.getFrontObjectAt(position + Vec2i(0, 1));
			if(p_obj)
			{
				if(flags & OF_DEADLY)
				{
					// Can the object burst?
					if(p_obj->flags & OF_BURSTABLE)
					{
						// Yes - then let it do that now.
						p_obj->burst();
					}
				}

				this->onCollision(p_obj);
				p_obj->onCollision(this);
			}
		}

		if(!(level.counter % 4))
		{
			if(flags & OF_GRAVITY)
			{
				// gravity
				move(Vec2i(0, 1));
			}

			if(slideDir != -1)
			{
				// sliding
				slideMove = true;
				if(type == "Player") static_cast<Player*>(this)->move(intToDir(slideDir));
				else move(intToDir(slideDir), mass);
				slideMove = false;
			}
		}

		// Is the object collectable, and is a player here?
		if(flags & OF_COLLECTABLE && noCollect == 0.0f)
		{
			std::vector<Object*> objects = level.getObjectsAt2(position);
			for(std::vector<Object*>::const_iterator it = objects.begin();
				it != objects.end();
				++it)
			{
				if((*it)->getType() == "Player")
				{
					Player* p_player = static_cast<Player*>(*it);
					Vec2i d = p_player->getShownPositionInPixels() - getShownPositionInPixels();
					if(d.lengthSq() <= 36)
					{
						collectBy(p_player);
						break;
					}
				}
			}

			if(isAlive()) takeFromPasser();
		}

		// update the object
		onUpdate();
	}

	// update the shown position. The logic reads it, so this stays exactly as
	// it is, in double (object.h says why). shownEasing() and easeShown() repeat
	// it for the drawing, in float.
	const Vec2f drawnBefore = getDrawnPosition();
	double i;
	if(level.isElectricityOn() && level.getElevatorAt(position)) i = 0.12;
	else i = interpolation;

	if(onConveyorBelt)
	{
		i = 0.12;
		onConveyorBelt--;
	}

	if(i == -1.0)
	{
		Vec2d dir = Vec2d(position) - shownPosition;
		double l = dir.length();
		double stepSize = 0.02 * (50.0 / 15.0);

		if(l >= stepSize)
		{
			dir /= l;
			shownPosition += stepSize * dir;
		}
	}
	else
	{
		shownPosition = shownPosition * (1.0 - i) + Vec2d(position) * i;
	}

	glide.before = drawnBefore;
	const float drawnEasing = static_cast<float>(i);
	if(!rideElevator(drawnBefore, drawnEasing)) updateGlide(glide, shownPosition, drawnBefore, drawnEasing);

	// run the death countdown down
	if(newDeathTime != -1 && level.time >= newDeathTime)
	{
		deathCountDown = newDeathCountDown;
		deathSpeed = newDeathSpeed;
		newDeathTime = -1;
	}

	deathCountDown -= deathSpeed * 0.02f;

	// At the latest in its last tick, wherever it is drawn by then.
	if(burnsOnArrival && (hasArrived() || toBeRemoved())) goUpInFlames();

	// The flight's target, in cells like shownPosition, is read every tick
	// because the collector walks on during the ten ticks. One removed in the
	// meantime leaves the target where it was last seen.
	if(collectFlight)
	{
		const Object* p_collector = level.getObjectByUID(collectorUID);
		if(p_collector) collectTarget = p_collector->getDrawnPosition();
		else collectorUID = 0;
	}

	if(teleporting != 0.0f)
	{
		// Teleport: up from 0 to 1, then from -1 back to 0, in steps of 0.02.
		// Both ends are tested half a step early, because fifty of these steps
		// in float add up to a hair less than 1, and waiting for the exact
		// value would cost another tick each way. That tick matters: gravity
		// acts on every fourth only, so it decides whether a block queued at a
		// teleporter finds its target free, and level 23 cannot be solved when
		// it does not.
		if(teleporting > 0.0f)
		{
			teleporting += 0.02f;
			if(teleporting > 0.99f)
			{
				// change the position
				if(level.isFreeAt(teleportingTo))
				{
					warpTo(teleportingTo);
					teleportFailed = false;
					fall = 0;
					slideDir = -1;
				}
				else
				{
					teleportFailed = true;
					Engine::inst().playSound("teleport_failed.ogg", false, 0.0f, 100);

					// glowing particles
					ParticleSystem* const p_particleSystem = level.getParticleSystem();
					for(int i = 0; i < 100; i++)
					{
						ParticleSystem::Particle p;
						p.lifetime = 100;
						p.damping = 0.9f;
						p.gravity = 0.05f;
						p.positionOnTexture = Vec2b(32, 32);
						p.sizeOnTexture = Vec2b(16, 16);
						p.position = teleportingTo * 16 + Vec2i(random(6, 10), random(6, 10));
						const float r = random(0.0f, 6.283f);
						p.velocity = random(3.0f, 6.0f) * Vec2f(sinf(r), cosf(r));
						p.color = Vec4f(random(0.5f, 1.0f), random(0.5f, 1.0f), 0.0f, 0.9f);
						p.deltaColor = Vec4f(0.5f, 0.0f, 0.0f, -p.color.a / p.lifetime);
						p.rotation = random(0.0f, 10.0f);
						p.deltaRotation = random(-0.1f, 0.1f);
						p.size = random(0.15f, 0.25f);
						p.deltaSize = random(-0.01f, -0.005f);
						p_particleSystem->addParticle(p);
					}
				}

				teleporting = -1.0f;
				Engine::inst().playSound("teleport_end.ogg", false, 0.0f, 100);
			}
		}
		else if(teleporting < 0.0f)
		{
			teleporting += 0.02f;
			if(teleporting > -0.01f)
			{
				teleporting = 0.0f;
				setDepth(oldDepth);
			}
		}
	}

	if(teleporting == 0.0f && falling == 0.0f && isAlive() && !ghost)
	{
		// Is there a hole below us?
		uint tileID = level.getTileAt(0, position);
		const TileSet::TileInfo& tileInfo = level.getTileSet()->getTileInfo(tileID);
		if(tileInfo.type == 3)
		{
			bool dontFall = false;

			if(flags & OF_DONT_FALL) dontFall = true;

			// Rails do not fall.
			else if(flags & OF_RAIL) dontFall = true;

			// Objects on elevators do not fall.
			else if(!(flags & OF_ELEVATOR) && (flags & OF_TRANSPORTABLE) && level.getElevatorAt(position)) dontFall = true;

			// Elevators on rails do not fall.
			else if(flags & OF_ELEVATOR)
			{
				Object* p_back = level.getBackObjectAt(position);
				if(p_back)
				{
					if(p_back->flags & OF_RAIL) dontFall = true;
				}
			}

			// Objects that just missed an elevator get another chance.
			else if(flags & OF_TRANSPORTABLE)
			{
				// search the 4 surrounding fields for elevators
				std::list<Elevator*> elevators;
				Elevator* p_elevator = level.getElevatorAt(position + Vec2i(-1, 0)); if(p_elevator) elevators.push_back(p_elevator);
				p_elevator = level.getElevatorAt(position + Vec2i(1, 0)); if(p_elevator) elevators.push_back(p_elevator);
				p_elevator = level.getElevatorAt(position + Vec2i(0, -1)); if(p_elevator) elevators.push_back(p_elevator);
				p_elevator = level.getElevatorAt(position + Vec2i(0, 1)); if(p_elevator) elevators.push_back(p_elevator);

				// work out the distances
				Elevator* p_closestElevator = 0;
				double closestDist = 0.0;
				for(std::list<Elevator*>::const_iterator i = elevators.begin(); i != elevators.end(); ++i)
				{
					if((*i)->getPosition() != position - lastMoveDir)
					{
						double dist = ((*i)->shownPosition - position).lengthSq();
						if(!p_closestElevator || dist < closestDist) p_closestElevator = *i, closestDist = dist;
					}
				}

				if(p_closestElevator)
				{
					// Is the nearest elevator close enough?
					if(closestDist <= 0.5)
					{
						Vec2i d = p_closestElevator->getPosition() - position;
						Vec2i d1, d2;
						if(lastMoveDir.x) d1 = Vec2i(0, d.y), d2 = Vec2i(d.x, 0);
						else d1 = Vec2i(d.x, 0), d2 = Vec2i(0, d.y);

						// push the object onto the elevator
						moved = false;
						if(getType() == "Player")
						{
							Player* p_this = static_cast<Player*>(this);
							if(p_this->move(d1))
							{
								moved = false;
								if(p_this->move(d2)) dontFall = true;
							}
						}
						else
						{
							if(move(d1))
							{
								moved = false;
								if(move(d2)) dontFall = true;
							}
						}

						position = p_closestElevator->getPosition();
						level.hashObject(this);
					}
				}
			}

			if(!dontFall)
			{
				// Yes, fall!
				Engine::inst().playSound("falling.ogg", false, 0.0f, 100);
				falling = 0.0001f;
				ghost = true;
				setDepth(nextFallingDepth--);
			}
		}
	}
	else if(falling > 0.0f)
	{
		falling += 0.02f;
		if(falling > 1.0f && isAlive()) disappear(0.2f);
	}
}

void Object::onRemove()
{
}

void Object::onRender(RenderLayer layer,
					  const Vec4f& color)
{
}

void Object::onUpdate()
{
}

void Object::onElectricitySwitch(bool on)
{
}

void Object::collectBy(Player* p_player)
{
	onCollect(p_player);

	// Only an item that was really taken flies: an onCollect() may refuse
	// (StdObject's leaves a second gas mask lying), and disappear() is the one
	// thing every accepting path does.
	if(!isAlive()) beginCollectFlight(p_player);
}

// The 6 px in Object::update can miss: a player who turns off the cell within
// three ticks of stepping onto it cuts the corner, and his eased position never
// comes that close. So the last player on the cell is followed after he leaves
// it, and once his eased position can come no nearer with the item still lying,
// he takes it. Up to that tick nothing differs from the 6 px alone, which is
// why this waits rather than taking at the step off the cell: on an elevator
// the easing is slow enough for the 6 px to come a tick after he has left.
//
// The eased position heads straight for his cell. Either it goes past the item,
// and the distance grows again, or it stops short, his cell being the nearest
// point of the way: on a row of elevators it trails by more than a cell, and he
// can step onto the item and back again before it has come as far as either.
//
// Not an enemy: it is collectable so that it eats whoever comes near, and
// walking past one is no item left lying.
void Object::takeFromPasser()
{
	if(type == "Enemy") return;

	const std::vector<Object*>& here = level.getAllObjectsAt(position);
	for(std::vector<Object*>::const_iterator it = here.begin(); it != here.end(); ++it)
	{
		Object* p_obj = *it;
		if(p_obj->getType() == "Player" && p_obj->isAlive() && !p_obj->isGhost())
		{
			passerUID = p_obj->getUID();
			passerDistSq = (p_obj->shownPosition - shownPosition).lengthSq();
			passerCell = Vec2i(-1, -1);
			return;
		}
	}

	if(passerCell.x != -1)
	{
		// after a hotel save: the player is found by the cell he stood on
		const std::vector<Object*>& there = level.getAllObjectsAt(passerCell);
		for(std::vector<Object*>::const_iterator it = there.begin(); it != there.end(); ++it)
		{
			if((*it)->getType() == "Player") passerUID = (*it)->getUID();
		}

		passerCell = Vec2i(-1, -1);
	}

	if(!passerUID) return;

	Object* p_passer = level.getObjectByUID(passerUID);
	if(!p_passer || !p_passer->isAlive() || p_passer->isGhost())
	{
		passerUID = 0;
		return;
	}

	const Vec2d toItem = shownPosition - p_passer->shownPosition;
	const Vec2d toCell = Vec2d(p_passer->position) - p_passer->shownPosition;
	const bool stopsShort = (toCell ^ toItem) >= toCell.lengthSq();
	const double distSq = toItem.lengthSq();
	if(distSq <= passerDistSq && !stopsShort)
	{
		passerDistSq = distSq;
		return;
	}

	passerUID = 0;
	collectBy(static_cast<Player*>(p_passer));
}

void Object::onCollect(Player* p_player)
{
	disappear(0.2f);
}

void Object::onTouchedByPlayer(Player* p_player)
{
}

void Object::onCollision(Object* p_obj)
{
}

void Object::onExplosion()
{
	if(flags & OF_DESTROYABLE)
	{
		// destroy the object
		disappear(0.2f);
	}
}

// simulate takes every decision and performs none: each path returns where it
// would otherwise commit, and the push recurses in simulate mode, so the
// answer covers a whole chain of pushable objects against a wall. The mouse
// drag asks before it holds a direction key, because trying is not free: a
// walk into a switch or a magnet works it.
//
// Asking skips two early-outs on purpose. Having moved this tick and sliding
// decide when a step lands, not whether the way is open, and an answer that
// flickered with the tick would hand the drag's leg to the other axis and
// back. A push from ice is answered generously: a pusher on ice that nothing
// presses down (handleSliding()) stays put while the pushed object moves, so
// the real move() reports false although the way opened.
bool Object::move(const Vec2i& dir,
				  uint force,
				  bool simulate)
{
	if(!simulate && slideDir != -1 && !slideMove) return false;

	if(dir.isZero()) return true;
	if(force < mass || teleporting != 0.0f) return false;
	if(!simulate && moved) return false;
	if(!level.isValidPosition(position + dir)) return false;

	if(dir.x && !dir.y && isPushedFromAbove() && level.isElectricityOn())
	{
		// Is the object lying on a conveyor belt?
		Object* p_obj = level.getFrontObjectAt(position + Vec2i(0, 1));
		if(p_obj)
		{
			if(p_obj->getType() == "ConveyorBelt")
			{
				ConveyorBelt* p_cb = reinterpret_cast<ConveyorBelt*>(p_obj);
				if(p_cb->getDir() != dir.x)
				{
					// Pushing against the conveyor belt's direction is not allowed!
					return false;
				}
			}
		}
	}

	Vec2i oldPosition = position;

	Vec2i np = position + dir;
	int tileType = 0;
	if(level.isFreeAt(np, &tileType))
	{
		if(simulate) return true;
		position = np;
		moved = true;
	}
	else if(tileType != 1 && tileType != 2)
	{
		Object* p_obj = level.getFrontObjectAt(position + dir);
		if(p_obj)
		{
			// Are we a collectable object and the other object the player?
			if((flags & OF_COLLECTABLE) && p_obj->getType() == "Player")
			{
				// Then it is OK.
				if(simulate) return true;
				position += dir;
				moved = true;
			}
			// Are we an elevator and the other object transportable?
			else if((flags & OF_ELEVATOR) && (p_obj->getFlags() & OF_TRANSPORTABLE))
			{
				// Then it is OK.
				if(simulate) return true;
				position += dir;
				moved = true;
			}
			// Can this object move?
			else if(!(p_obj->getFlags() & OF_FIXED) && !p_obj->isPushedWithDeadlyWeight())
			{
				if(p_obj->isPushedFromAbove() && dir.y < 0)
				{
					// Pushing upward does not work while the object is being pushed down!
				}
				else
				{
					// The push, and the whole chain behind it: whatever stands
					// there is asked the same question with what is left of the
					// force.
					if(simulate) return p_obj->move(dir, force - mass, true);

					p_obj->onConveyorBelt = max(onConveyorBelt, p_obj->onConveyorBelt);

					if(p_obj->move(dir, force - mass))
					{
						lastMoveDir = dir;
						handleSliding();

						if(slideDir < 0)
						{
							position += dir;
							moved = true;
						}
						else
						{
							slideDir = -2;
						}
					}
				}
			}

			if(!moved && !dir.x && dir.y == 1)
			{
				// Is the object being pushed with extreme force?
				if(isPushedWithDeadlyWeight())
				{
					// Is there an object below the "deadly" one?
					Object* p_obj = level.getFrontObjectAt(position + Vec2i(0, 1));
					if(p_obj)
					{
						if(p_obj->getType() == "Player")
						{
							Player* p = static_cast<Player*>(p_obj);
							if(!p->move(Vec2i(0, 1), true))
							{
								if(p_obj->flags & OF_BURSTABLE) p->burst();
							}
							else
							{
								position += dir;
								moved = true;
							}

							p->moved = false;
						}
						else if(!(p_obj->flags & OF_FIXED))
						{
							if(!p_obj->move(Vec2i(0, 1)))
							{
								if(p_obj->flags & OF_BURSTABLE) p_obj->burst();
							}
							else
							{
								position += dir;
								moved = true;
							}

							p_obj->moved = false;
						}
					}
				}
			}
		}
	}

	// Nothing above said yes, and everything below here is what a move does -
	// or does instead of moving, which a question must not do either.
	if(simulate) return false;

	if(moved)
	{
		level.hashObject(this);
	}

	// Has the object been moved sideways?
	if(moved && dir.x && !dir.y)
	{
		// Is there another object above this one (a stack)?
		Object* p_obj = level.getFrontObjectAt(oldPosition - Vec2i(0, 1));
		if(p_obj)
		{
			if(p_obj->isPushedFromAbove())
			{
				// move that object too
				p_obj->onConveyorBelt = max(onConveyorBelt, p_obj->onConveyorBelt);
				p_obj->move(dir, force);
			}
		}
	}

	// Is this object an elevator?
	if(moved && (flags & OF_ELEVATOR))
	{
		// Every object above it has to move along with it.
		std::vector<Object*> objectsOnMe = level.getObjectsAt(position - dir);
		for(std::vector<Object*>::const_iterator i = objectsOnMe.begin(); i != objectsOnMe.end(); ++i)
		{
			if((*i)->depth < this->depth && ((*i)->flags & OF_TRANSPORTABLE))
			{
				(*i)->moved = false;
				if((*i)->getType() == "Player") static_cast<Player*>(*i)->move(dir);
				else
				{
					if(!(*i)->move(dir))
					{
						if((*i)->getFlags() & OF_FIXED)
						{
							// Reverse!
							position -= dir;
							level.hashObject(this);
							moved = false;
						}
					}
				}

				(*i)->moved = false;
			}
		}
	}

	if(moved)
	{
		lastMoveDir = dir;

		if(dir.y > 0)
		{
			// The object is falling.
			fall = 1;
		}

		handleSliding();
	}
	else
	{
		slideDir = -1;

		if(fall == 1 && dir.y > 0)
		{
			// The object has fallen onto another object.
			fall = -1;
		}
	}

	return moved;
}

void Object::handleSliding()
{
	if(slideDir == -2)
	{
		slideDir = -1;
		return;
	}

	if(!isPushedFromAbove())
	{
		if(!level.getElevatorAt(position))
		{
			// Are we on ice?
			uint l0 = level.getTileAt(0, position);
			const TileSet::TileInfo& t0 = level.getTileSet()->getTileInfo(l0);
			if(t0.type == 4)
			{
				// Yes!
				slideDir = dirToInt(lastMoveDir);
			}
			else slideDir = -1;
		}
		else
		{
			slideDir = -1;
		}
	}
	else slideDir = -1;
}

bool Object::allowMovement(const Vec2i& dir)
{
	return true;
}

bool Object::reflectLaser(Vec2i& dir,
						  bool lightBarrier)
{
	return false;
}

bool Object::reflectProjectile(Vec2f& velocity)
{
	return false;
}

void Object::onFire()
{
}

void Object::burst()
{
	// burst
	Engine::inst().playSound(burstSound, false, 0.1f, 100);
	ParticleSystem* p_particleSystem = level.getParticleSystem();
	ParticleSystem::Particle p;
	const Sprites& debris = getSprites();
	const int numTries = debris.getTryCount(75);
	for(int i = 0; i < numTries; i++)
	{
		p.lifetime = static_cast<ushort>(random(20, 50));
		p.damping = 0.85f;
		p.gravity = 0.1f;
		p.positionOnTexture = Vec2b(96, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		// Take the colour and the spot from the image. If the try lands on a
		// transparent spot, no particle is created - a small object therefore
		// throws less debris than a big one, without that having to be set
		// anywhere. The spot doubles as the starting point, which keeps the
		// cloud in the object's shape.
		Vec4f sampled;
		Vec2i offset;
		if(!debris.sample(&sampled, &offset)) continue;

		p.position = getDrawnPositionInPixels() + offset;
		const float r = random(0.0f, 6.283f);
		p.velocity = random(2.0f, 5.0f) * Vec2f(sinf(r), cosf(r));
		p.color = sampled + Vec4f(0.0f, 0.0f, 0.0f, 0.5f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.1f, 0.1f);
		p.size = random(0.5f, 0.8f);
		p.deltaSize = random(0.0f, -0.005f);
		p_particleSystem->addParticle(p);
	}

	disappear(0.2f);
}

// The flames of a burning object: how many there are, the ticks the fire takes
// from the bottom of the object to its top, the ticks each spot then goes on
// catching fire, and how long the longest of the flames lives. The whole lasts
// a second and a half. All four are taste.
static const int NUM_FLAMES = 140;
static const float CLIMB_TICKS = 25.0f;
static const float BURN_TICKS = 25.0f;
static const float FLAME_TICKS = 42.0f;

// The flare at the very start: how many flames shoot up, how long the longest
// of them lives, and how many pixels it rises.
static const int NUM_FLARE_FLAMES = 90;
static const float FLARE_TICKS = 26.0f;
static const float FLARE_HEIGHT = 66.0f;

// Destroyed by fire or lava. That happens in the tick it steps onto the cell,
// when it is still drawn almost where it came from, so the flames wait until it
// is drawn in the middle of the fire (updateGlide). The logic waits for nothing.
void Object::burnUp()
{
	disappear(0.2f);

	if(hasArrived()) goUpInFlames();
	else burnsOnArrival = true;
}

bool Object::hasArrived() const
{
	return (Vec2f(position) - (shownPosition + glide.offset)).length() < 0.01f;
}

// What puts a fire out does not burn, it turns to steam.
void Object::goUpInFlames()
{
	burnsOnArrival = false;
	fadeFrom = max(deathCountDown, 0.1f);

	const bool steams = (flags & OF_KILL_FIRE) != 0;
	Engine::inst().playSound(steams ? "vaporize.ogg" : "burn.ogg", false, 0.15f);
	if(steams) addSteam();
	else addFlames();
}

void Object::addFlames()
{
	ParticleSystem* const p_particleSystem = level.getParticleSystem();
	ParticleSystem* const p_glowParticleSystem = level.getGlowParticleSystem();
	ParticleSystem* const p_backParticleSystem = level.getBackParticleSystem();
	const Vec2f corner = static_cast<Vec2f>(getDrawnPositionInPixels());
	const Sprites& body = getSprites();
	ParticleSystem::Particle p;
	Vec4f sampled;
	Vec2i offset;
	p.edge = static_cast<uchar>(8 * position.y);

	// Random spots of the object, taken from its picture as the debris is, so
	// that it burns in its own shape. They are as the object is seen on the
	// screen, turned as it is, and the fire climbs from the lowest of them to
	// the highest: this is what each has to wait for it, from 0 to 1.
	std::vector<Vec2i> spots;
	int left = 1000, right = -1000, top = 1000, bottom = -1000;
	for(int tries = 20 * NUM_FLAMES; tries > 0 && spots.size() < NUM_FLAMES; tries--)
	{
		if(!body.sample(&sampled, &offset)) continue;

		spots.push_back(offset);
		left = min(left, offset.x);
		right = max(right, offset.x);
		top = min(top, offset.y);
		bottom = max(bottom, offset.y);
	}
	const float perPixel = 1.0f / max(1, bottom - top);
	const float middle = 0.5f * (left + right);
	const float halfWidth = 0.5f * max(1, right - left);

	// The charred remains: the object's own picture in small pieces, which turn
	// black where they are and crumble, the lowest first. They take over from
	// the object, which fades within ten ticks, so they start in its own colours and
	// little larger than a pixel: where the picture is half transparent the
	// tries find a piece half as often, and larger ones would fill it up.
	p.damping = 1.0f;
	p.gravity = 0.0f;
	for(int i = body.getTryCount(130); i > 0; i--)
	{
		if(!body.sample(&sampled, &offset)) continue;

		const float wait = clamp((bottom - offset.y) * perPixel, 0.0f, 1.0f);
		p.lifetime = static_cast<ushort>(random(18, 35) + wait * CLIMB_TICKS);
		p.positionOnTexture = Vec2b(37, 37);
		p.sizeOnTexture = Vec2b(6, 6);
		p.position = corner + offset + Vec2f(0.5f, 0.5f);
		p.velocity = Vec2f(random(-0.02f, 0.02f), random(-0.06f, 0.02f));
		p.color = Vec4f(sampled.r, sampled.g, sampled.b, 1.0f);
		p.deltaColor = Vec4f(-1.5f * p.color.r, -2.0f * p.color.g, -2.0f * p.color.b, -0.4f) / p.lifetime;
		p.rotation = 0.0f;
		p.deltaRotation = 0.0f;
		p.size = random(0.2f, 0.3f);
		p.deltaSize = -0.7f * p.size / p.lifetime;
		p_particleSystem->addParticle(p);
	}

	// The smoke, which rises out of it at a pace of its own, swells and thins
	// out above the flames. It is almost black. Like the ash below it goes
	// behind the objects, or it would hide this one before it has burnt.
	for(size_t i = 0; i < spots.size(); i += 3)
	{
		p.lifetime = static_cast<ushort>(random(80, 190));
		p.damping = 0.95f;
		p.gravity = random(-0.032f, -0.01f);
		p.positionOnTexture = Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = corner + spots[i] + Vec2f(0.5f, 0.5f);
		p.velocity = Vec2f(random(-0.25f, 0.25f), 0.0f);
		const float grey = random(0.05f, 0.16f);
		p.color = Vec4f(grey, 0.95f * grey, 0.9f * grey, random(0.25f, 0.42f));
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.03f, 0.03f);
		p.size = random(0.35f, 0.65f);
		p.deltaSize = random(0.006f, 0.014f);
		p_backParticleSystem->addParticle(p);
	}

	// The ash it leaves behind, which the flames hide until they die down.
	// Every other flake settles somewhere on the ground the object stood on, an
	// ellipse as it is seen at an angle, and lies there for a while: the damping
	// stops it after velocity / (1 - damping) pixels. The rest lingers where it
	// is until the heat has picked it up, and drifts away.
	for(size_t i = 0; i < spots.size(); i += 4)
	{
		const bool settles = i % 8 == 0;
		p.lifetime = static_cast<ushort>(settles ? random(150, 300) : random(90, 170));
		p.damping = settles ? 0.95f : 0.985f;
		p.gravity = settles ? 0.0f : random(-0.012f, -0.005f);
		p.positionOnTexture = Vec2b(32, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = corner + spots[i] + Vec2f(0.5f, 0.5f);
		if(settles)
		{
			// The root spreads them evenly over the ellipse.
			const float r = random(0.0f, 6.283f);
			const float reach = sqrtf(random(0.0f, 1.0f));
			const Vec2f ground(middle + 12.0f * reach * sinf(r), bottom - 4.5f + 7.0f * reach * cosf(r));
			p.velocity = (1.0f - p.damping) * (ground - static_cast<Vec2f>(spots[i]));
		}
		else p.velocity = Vec2f(random(-0.2f, 0.2f), 0.0f);
		const float grey = random(0.2f, 0.55f);
		p.color = Vec4f(grey, 0.95f * grey, 0.9f * grey, 2.0f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = 0.0f;
		p.deltaRotation = 0.0f;
		p.size = random(0.12f, 0.22f);
		p.deltaSize = 0.0f;
		p_backParticleSystem->addParticle(p);
	}

	// The moment it catches fire the flames shoot up around it, higher than they
	// burn at any other time, and are down again when the object itself is on
	// fire. Behind it, or they would hide it, but before whoever stands above
	// (ParticleSystem::RP_RISEN).
	p.damping = 1.0f;
	p.gravity = 0.0f;
	for(int i = 0; i < NUM_FLARE_FLAMES; i++)
	{
		const float across = random(-1.0f, 1.0f);
		const float strength = 1.0f - 0.6f * across * across;
		const float speed = random(0.3f, 1.0f);
		p.lifetime = static_cast<ushort>(strength * random(0.7f, 1.0f) * FLARE_TICKS);
		p.positionOnTexture = Vec2b(34, 2);
		p.sizeOnTexture = Vec2b(12, 12);
		p.position = corner + Vec2f(8.0f + 10.0f * across, random(7.0f, 14.0f));
		p.velocity = Vec2f(-0.12f * across + random(-0.12f, 0.12f), -strength * speed * FLARE_HEIGHT / FLARE_TICKS);
		p.color = Vec4f(1.0f, random(0.8f, 1.0f), random(0.4f, 0.8f), 0.0f);
		p.deltaColor = Vec4f(-0.05f, -0.75f, -0.6f, 1.6f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.05f, 0.05f);
		p.size = strength * (1.25f - 0.4f * speed) * random(0.8f, 1.1f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		p.delay(random(0, 6));
		p_backParticleSystem->addParticle(p);
	}

	// The flames, one from each spot, which rise from it, the highest over the
	// object's middle, so that they end in a tip. Like the fire's own
	// (Fire::onUpdate) each fades in while it shrinks and out again halfway.
	// However small the object, it burns with the same number of them.
	for(size_t i = 0; i < spots.size(); i++)
	{
		const float wait = (bottom - spots[i].y) * perPixel;
		const float late = random(0.0f, 1.0f);
		const int delay = static_cast<int>(wait * CLIMB_TICKS + late * BURN_TICKS);
		const float across = (spots[i].x - middle) / halfWidth;
		const float strength = (1.0f - 0.4f * late) * (1.0f - 0.45f * across * across);
		const float speed = random(0.3f, 1.35f);
		p.lifetime = static_cast<ushort>(strength * random(0.6f, 1.0f) * FLAME_TICKS);
		p.positionOnTexture = Vec2b(34, 2);
		p.sizeOnTexture = Vec2b(12, 12);
		p.position = corner + spots[i] + Vec2f(0.5f, 0.5f);
		p.velocity = Vec2f(-0.08f * across + random(-0.08f, 0.08f), -strength * speed);
		p.color = Vec4f(1.0f, random(0.8f, 1.0f), random(0.4f, 0.8f), 0.0f);
		p.deltaColor = Vec4f(-0.05f, -0.75f, -0.6f, 1.4f) / p.lifetime;
		p.fadeOutTicks = p.lifetime / 2;
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.04f, 0.04f);
		p.size = strength * (0.95f - 0.35f * speed) * random(0.8f, 1.1f);
		p.deltaSize = -0.85f * p.size / p.lifetime;
		p.delay(delay);
		p_particleSystem->addParticle(p);

		// the white heat of the object itself, which stays where it is
		if(i % 3 == 0)
		{
			p.lifetime = static_cast<ushort>(strength * random(14, 28));
			p.fadeOutTicks = 0;
			p.position = corner + spots[i] + Vec2f(0.5f, 0.5f);
			p.velocity = Vec2f(0.0f, -0.1f);
			p.color = Vec4f(1.0f, 0.8f, 0.6f, 0.0f);
			p.deltaColor = Vec4f(0.0f, -0.4f, -0.4f, 0.4f) / p.lifetime;
			p.size = random(0.4f, 0.6f);
			p.deltaSize = -0.8f * p.size / p.lifetime;
			p.delay(delay);
			p_glowParticleSystem->addParticle(p);
		}
	}

	// Sparks that fly off as it burns, cut out of the middle of the flame
	// picture, as a white disc would not take on the colours of the skin.
	p.fadeOutTicks = 0;
	for(size_t i = 0; i < spots.size(); i += 9)
	{
		p.lifetime = static_cast<ushort>(random(25, 60));
		p.positionOnTexture = Vec2b(37, 5);
		p.sizeOnTexture = Vec2b(6, 6);
		p.position = corner + spots[i];
		p.velocity = Vec2f(random(-0.35f, 0.35f), random(-1.1f, -0.4f));
		p.color = Vec4f(2.0f, 1.8f, 1.2f, 0.0f);
		p.deltaColor = Vec4f(-1.0f, -1.3f, -0.9f, 1.5f) / p.lifetime;
		p.size = random(0.25f, 0.45f);
		p.deltaSize = -0.8f * p.size / p.lifetime;
		p.delay(static_cast<int>((bottom - spots[i].y) * perPixel * CLIMB_TICKS + random(0.0f, 15.0f)));
		p_glowParticleSystem->addParticle(p);
	}

	// The light it all casts, in the colours of the skin's fire: it spreads as
	// the flames blaze up and goes down with them. What fades first is the
	// brightest, as the flare lights up more than what burns after it.
	Sprites fire;
	level.getPresets()->getPresetSprites("Fire", &fire);
	p.positionOnTexture = Vec2b(32, 32);
	p.sizeOnTexture = Vec2b(16, 16);
	p.position = corner + Vec2f(8.0f, 6.0f);
	p.velocity = Vec2f(0.0f, 0.0f);
	p.rotation = 0.0f;
	p.deltaRotation = 0.0f;
	for(int i = 0; i < 16; i++)
	{
		if(!fire.sample(&sampled, &offset)) continue;

		p.lifetime = static_cast<ushort>(20 + 4 * i);
		p.color = Vec4f(sampled.r, sampled.g, sampled.b, i < 6 ? 0.07f : 0.035f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.size = random(0.5f, 1.5f);
		p.deltaSize = random(3.0f, 6.0f) / p.lifetime;
		p_glowParticleSystem->addParticle(p);
	}
}

void Object::addSteam()
{
	ParticleSystem* const p_particleSystem = level.getParticleSystem();
	const Vec2f corner = static_cast<Vec2f>(getDrawnPositionInPixels());
	const Sprites& body = getSprites();
	ParticleSystem::Particle p;
	Vec4f sampled;
	Vec2i offset;

	// The steam: a burst to the sides, thick and white at first, whose puffs
	// slow down, swell and rise at a pace of their own, so that the cloud
	// tears apart.
	for(int i = 0; i < 70; i++)
	{
		const float r = random(0.0f, 6.283f);
		const float thin = random(0.0f, 1.0f);
		p.lifetime = static_cast<ushort>(random(40, 80) + 50.0f * thin);
		p.damping = 0.92f;
		p.gravity = -0.015f - 0.06f * thin;
		p.positionOnTexture = i % 3 ? Vec2b(96, 0) : Vec2b(0, 0);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = corner + Vec2f(random(2.0f, 14.0f), random(5.0f, 14.0f));
		p.velocity = random(0.2f, 1.2f) * Vec2f(1.4f * sinf(r), 0.6f * cosf(r));
		const float white = random(0.85f, 1.0f);
		p.color = Vec4f(white, white, 1.0f, i % 3 ? random(0.18f, 0.3f) : random(0.3f, 0.6f));
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
		p.rotation = random(0.0f, 10.0f);
		p.deltaRotation = random(-0.03f, 0.03f);
		p.size = i % 3 ? random(0.8f, 1.6f) : random(0.4f, 0.8f);
		p.deltaSize = random(0.005f, 0.02f);
		p_particleSystem->addParticle(p);
	}

	// drops of it that splash up and fall
	for(int i = body.getTryCount(18); i > 0; i--)
	{
		if(!body.sample(&sampled, &offset)) continue;

		p.lifetime = static_cast<ushort>(random(20, 45));
		p.damping = 0.97f;
		p.gravity = 0.09f;
		p.positionOnTexture = Vec2b(32, 32);
		p.sizeOnTexture = Vec2b(16, 16);
		p.position = corner + offset;
		p.velocity = Vec2f(0.12f * (offset.x - 7.5f) + random(-0.3f, 0.3f), random(-2.2f, -0.6f));
		p.color = Vec4f(sampled.r, sampled.g, sampled.b, 1.0f);
		p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -0.8f / p.lifetime);
		p.rotation = 0.0f;
		p.deltaRotation = 0.0f;
		p.size = random(0.12f, 0.25f);
		p.deltaSize = -0.3f * p.size / p.lifetime;
		p_particleSystem->addParticle(p);
	}
}

bool Object::changeInEditor(int mod)
{
	return false;
}

void Object::saveAttributes(TiXmlElement* p_target)
{
}

void Object::saveExtendedAttributes(TiXmlElement* p_target)
{
	char temp[256] = "";
	sprintf(temp, "%f", shownPosition.x);
	p_target->SetAttribute("shownPositionX", temp);
	sprintf(temp, "%f", shownPosition.y);
	p_target->SetAttribute("shownPositionY", temp);

	const Object* p_passer = passerUID ? level.getObjectByUID(passerUID) : 0;
	if(p_passer)
	{
		p_target->SetAttribute("passerX", p_passer->position.x);
		p_target->SetAttribute("passerY", p_passer->position.y);
		sprintf(temp, "%f", passerDistSq);
		p_target->SetAttribute("passerDistSq", temp);
	}
}

void Object::loadExtendedAttributes(TiXmlElement* p_element)
{
	// A missing attribute leaves the value alone, which is then the grid
	// position the preset warped the object to.
	p_element->QueryDoubleAttribute("shownPositionX", &shownPosition.x);
	p_element->QueryDoubleAttribute("shownPositionY", &shownPosition.y);
	resetGlide();

	Vec2i passer(-1, -1);
	if(p_element->QueryIntAttribute("passerX", &passer.x) == TIXML_SUCCESS &&
	   p_element->QueryIntAttribute("passerY", &passer.y) == TIXML_SUCCESS &&
	   level.isValidPosition(passer))
	{
		passerCell = passer;
		p_element->QueryDoubleAttribute("passerDistSq", &passerDistSq);
	}
}

void Object::frameBegin()
{
	moved = false;

	// Cleared every tick and set again by the machine (see
	// setConversionProgress()), but kept once the block is dying, or the
	// ghost would stand there as a full block again over the finished
	// diamond. A death recorded by disappearNextFrame() counts: it takes
	// effect only in update(), after this, so isAlive() alone would clear
	// the value in exactly that tick.
	if(isAlive() && newDeathTime == -1) conversionProgress = 0.0f;

	// Per tick and not in onBeforeRender(), which runs per frame: the flash
	// would otherwise last longer on a machine that drops frames.
	if(flashAmount > 0.0f)
	{
		flashAmount *= FLASH_DECAY;
		if(flashAmount < 1.0f / 256.0f) flashAmount = 0.0f;
	}

	// See glowJitter. Drawn for every object, glowing or not, so the number
	// of draws from the shared generator does not depend on what is shown.
	glowJitter = random(-1.0f, 1.0f);
}

void Object::flash()
{
	flashAmount = FLASH_STRENGTH;

	// render() draws the flash on flashLayer, which the class's own mask need
	// not name. The bit is added and never removed (see getRenderLayers()).
	renderLayers |= flashLayer;
}

// Called from Object::update() where the collect is noticed, not from
// onCollect(), which subclasses override and which may refuse. The collector
// is held by UID, not by pointer: it can be blown up within the ten ticks,
// and a UID is never reused, so a lookup answering 0 means it is gone.
void Object::beginCollectFlight(const Object* p_collector)
{
	collectFlight = true;
	collectorUID = p_collector->getUID();
	collectTarget = p_collector->getDrawnPosition();
}

void Object::disappear(float duration)
{
	if(duration == 0.0f)
	{
		deathCountDown = -1.0f;
		deathSpeed = 0.0f;
	}
	else
	{
		deathCountDown = 0.9999f;
		deathSpeed = 1.0f / duration;
	}
}

void Object::disappearNextFrame(float duration)
{
	if(duration == 0.0f)
	{
		newDeathCountDown = -1.0f;
		newDeathSpeed = 0.0f;
	}
	else
	{
		newDeathCountDown = 0.9999f;
		newDeathSpeed = 1.0f / duration;
	}

	newDeathTime = level.time + 1;
}

bool Object::isPushedFromAbove()
{
	if(moved) return false;
	if(flags & OF_GRAVITY) return true;
	if(flags & OF_FIXED) return false;

	for(int y = position.y - 1; y >= 0; y--)
	{
		Object* p_onTop = level.getFrontObjectAt(Vec2i(position.x, y));
		if(p_onTop)
		{
			if(p_onTop->hasMoved()) return false;
			else if(p_onTop->getFlags() & OF_GRAVITY) break;
			else if(p_onTop->getFlags() & OF_FIXED) return false;
		}
		else return false;
	}

	return true;
}

bool Object::isPushedWithDeadlyWeight()
{
	if(moved) return false;
	if(flags & OF_DEADLY_WEIGHT) return true;
	if(flags & OF_FIXED) return false;

	for(int y = position.y - 1; y >= 0; y--)
	{
		Object* p_onTop = level.getFrontObjectAt(Vec2i(position.x, y));
		if(p_onTop)
		{
			if(p_onTop->hasMoved()) return false;
			else if(p_onTop->getFlags() & OF_DEADLY_WEIGHT) return true;
			else if(p_onTop->getFlags() & OF_FIXED) return false;
		}
		else return false;
	}

	return false;
}

void Object::say(const std::string& text,
				 float duration)
{
	sayText = text;
	sayTime = duration;

	// The balloon is drawn by render(), not onRender(), so the class's own
	// mask does not name it. As in flash(), the bit is never removed.
	renderLayers |= RL_OVERLAY;
}

const std::string& Object::getType() const
{
	return type;
}

void Object::setType(const std::string& type)
{
	this->type = type;
}

const Vec2i& Object::getPosition() const
{
	return position;
}

void Object::moveTo(const Vec2i& position)
{
	this->position = position;
	level.hashObject(this);
}

void Object::warpTo(const Vec2i& position)
{
	this->position = this->shownPosition = position;
	resetGlide();
	level.hashObject(this);
}

void Object::teleportTo(const Vec2i& position)
{
	if(teleporting != 0.0f) return;

	teleporting = 0.02f;
	teleportingFrom = this->position;
	teleportingTo = position;

	// The swirl lies on the floor, and the beams and the sparkles shine in
	// night vision, whether or not the class's own mask names these layers. As
	// in flash(), the bits are never removed.
	renderLayers |= RL_FLOOR | RL_LIGHT | RL_SPARKLE;

	// Or a player still followed from this cell would take it from where it
	// comes out (takeFromPasser).
	passerUID = 0;

	// While teleporting the object has to be in front of all the others.
	oldDepth = depth;
	setDepth(-100);

	Engine::inst().playSound("teleport_begin.ogg", false, 0.0f, 100);
}

bool Object::hasMoved() const
{
	return moved;
}

const Vec2d& Object::getRealShownPosition() const
{
	return shownPosition;
}

Vec2i Object::getShownPosition() const
{
	return Vec2d(0.5, 0.5) + shownPosition;
}

Vec2i Object::getShownPositionInPixels() const
{
	return Vec2d(0.5, 0.5) + shownPosition * 16.0;
}

// The next tick's easing of the shown position as update() works it out, for
// the drawing alone: the share of the way to the cell it closes, or -1 for a
// constant pace.
float Object::shownEasing() const
{
	if(onConveyorBelt) return 0.12f;
	if(level.isElectricityOn() && level.getElevatorAt(position)) return 0.12f;
	return static_cast<float>(interpolation);
}

Vec2f Object::easeShown(float i) const
{
	if(i == -1.0f)
	{
		Vec2f dir = Vec2f(position) - shownPosition;
		float l = dir.length();
		float stepSize = 0.02f * (50.0f / 15.0f);

		if(l >= stepSize)
		{
			dir /= l;
			return shownPosition + stepSize * dir;
		}
		return shownPosition;
	}

	return shownPosition * (1.0f - i) + Vec2f(position) * i;
}

Vec2f Object::getDrawnPosition() const
{
	const Vec2f drawn = shownPosition + glide.offset;

	// Between two ticks, drawn on towards where the next tick will draw it
	// if it changes nothing: the same easing and glide, run on a copy. A
	// proxy's update moves nothing.
	const float fraction = level.getTickFraction();
	if(fraction == 0.0f || (flags & OF_PROXY)) return drawn;

	const float i = shownEasing();

	const Object* p_carrier = getCarrier();
	if(p_carrier)
	{
		const Vec2f apart = drawn - (p_carrier->shownPosition + p_carrier->glide.offset);
		return p_carrier->getDrawnPosition() + apart * (1.0f - i * fraction);
	}

	const Vec2f nextShown = easeShown(i);
	Glide next = glide;
	updateGlide(next, nextShown, drawn, i);
	return drawn + (nextShown + next.offset - drawn) * fraction;
}

Vec2i Object::getDrawnPositionInPixels() const
{
	return Vec2f(0.5f, 0.5f) + getDrawnPosition() * 16.0f;
}

void Object::resetGlide()
{
	resetGlide(glide);
}

void Object::resetGlide(Glide& g) const
{
	g.mode = GLIDE_FOLLOW;
	g.offset = g.correction = Vec2f(0.0f, 0.0f);
	for(int k = 0; k < GLIDE_TRAIL; k++) g.trail[k] = position;
	g.sinceStep = 1000;
	g.interval = 0.0f;
	g.behind = g.speed = g.decay = 0.0f;
	g.carrier = 0;
}

// How long the easing takes to come within GLIDE_MIN_LAG, in ticks. A pause
// longer than that is not a pace.
float Object::longestInterval(float decay)
{
	return logf(GLIDE_MIN_LAG) / logf(decay);
}

// The elevator this object is drawn along with, 0 if there is none.
const Object* Object::getCarrier() const
{
	if(!glide.carrier || !isAlive()) return 0;
	const Object* p_elevator = level.getElevatorAt(position);
	return (p_elevator && p_elevator->uid == glide.carrier) ? p_elevator : 0;
}

// What an elevator carries is drawn along with it: the elevator's glide is
// that of a run while its rider's would be that of whatever brought it there,
// and the two would slide about on each other for the length of a step. From
// the first step that takes the object along until it leaves, what was between
// the two when they set off dies away like the easing. Elevators are updated
// before what they carry (their depth), so this tick's glide is there to read.
bool Object::rideElevator(const Vec2f& drawnBefore,
						  float i)
{
	const Vec2i step = position - glide.trail[0];
	const Object* p_elevator = 0;
	if(isAlive() && teleporting == 0.0f && falling == 0.0f &&
	   (flags & OF_TRANSPORTABLE) && !(flags & OF_ELEVATOR))
	{
		p_elevator = level.getElevatorAt(position);
	}

	if(!p_elevator ||
	   (p_elevator->uid != glide.carrier && !(p_elevator->moved && step == p_elevator->lastMoveDir)))
	{
		// Getting off after standing there is a step of its own, not the next
		// one of the walk that got on.
		if(glide.carrier && static_cast<float>(glide.sinceStep) > longestInterval(1.0f - i)) glide.sinceStep = 1000;
		glide.carrier = 0;
		return false;
	}

	const int sinceStep = glide.sinceStep;
	resetGlide();
	glide.sinceStep = min(sinceStep + 1, 1000);
	glide.carrier = p_elevator->uid;
	const Vec2f apart = drawnBefore - p_elevator->glide.before;
	glide.offset = p_elevator->shownPosition + p_elevator->glide.offset + apart * (1.0f - i) - shownPosition;
	return true;
}

// The point behind cells back along the way the object came: trail[0] is
// where it is, every further entry one step earlier.
Vec2f Object::glidePoint(const Glide& g, float behind)
{
	int k = static_cast<int>(behind);
	if(k > GLIDE_TRAIL - 2) k = GLIDE_TRAIL - 2;
	const float f = behind - static_cast<float>(k);
	return Vec2f(g.trail[k]) + Vec2f(g.trail[k + 1] - g.trail[k]) * f;
}

// The shown position eases into every step, fast at its start and slow at its
// end, so a walk of many steps visibly pulses. The drawn position goes the
// same way at an even pace instead, and nothing but drawing reads it.
//
// Between steps it FOLLOWs the shown position, so a lone step looks as it
// always did. A step that comes while the object is still under way starts or
// continues a RUN: the drawn position moves along the cells the object
// passed (the trail, so it turns corners where the object did rather than
// cutting them like the shown position) at a speed planned at each step to
// arrive, when the next step is due, about as far behind as the shown
// position will be. If no step comes then it STOPs, slowing down by a
// constant factor per tick that ends exactly on the cell, and follows again.
// Whatever the trail cannot account for - the corner the shown position cut
// before a run began - is a correction that dies away like the easing.
//
// What keeps a pace of its own (steadyInterval, the elevators) RUNs from its
// first step on, since more are to come. It does not ease into the first one:
// the shown position is at its fastest at the start of a step, and an elevator
// that seemed to set off slowly would drop Bob while it still looked near.
void Object::updateGlide(Glide& g,
						 const Vec2f& shown,
						 const Vec2f& drawnBefore,
						 float i) const
{
	// What is dying stays where it was drawn: its fade and its debris belong
	// to that spot, while the logic may still carry it on into the cell a
	// step had already reached. What burns up is the exception: the fire is in
	// that cell, so it is still drawn all the way there.
	if(!isAlive())
	{
		Vec2f drawn = drawnBefore;
		if(burnsOnArrival)
		{
			const Vec2f way = Vec2f(position) - drawn;
			const float l = way.length();
			drawn = l > BURN_ARRIVAL_PACE ? drawn + way * (BURN_ARRIVAL_PACE / l) : Vec2f(position);
		}

		resetGlide(g);
		g.offset = drawn - shown;
		return;
	}

	// Only -1 is used outside (0, 1), for an even pace of its own.
	const float decay = (i > 0.0f && i < 1.0f) ? 1.0f - i : 0.0f;

	if(g.sinceStep < 1000) g.sinceStep++;

	const Vec2i step = position - g.trail[0];
	const int numSteps = abs(step.x) + abs(step.y);
	if(numSteps)
	{
		// A jump, a teleport or a fall is drawn just as it is shown.
		if(numSteps >= GLIDE_TRAIL || decay == 0.0f || teleporting != 0.0f || falling != 0.0f)
		{
			resetGlide(g);
			return;
		}

		const bool firstStep = g.sinceStep >= 1000;
		const float interval = static_cast<float>(g.sinceStep);
		g.sinceStep = 0;

		// One tick can take several steps, an elevator's and the rider's own
		// or an anvil's through what it crushes. They go onto the trail cell
		// by cell, the way of the last move at the end.
		for(int n = 0; n < numSteps; n++)
		{
			const Vec2i left = position - g.trail[0];
			for(int k = GLIDE_TRAIL - 1; k > 0; k--) g.trail[k] = g.trail[k - 1];
			if(left.x && (!left.y || !lastMoveDir.x)) g.trail[0].x += left.x > 0 ? 1 : -1;
			else g.trail[0].y += left.y > 0 ? 1 : -1;
		}

		// Asked of a run too: a stop can crawl on for a long time over its
		// last hundredth of a cell, and a step after it is a step of its own.
		// So is the first there has been, wherever an elevator took the
		// object before it.
		if(!steadyInterval &&
		   (firstStep || (drawnBefore - Vec2f(g.trail[numSteps])).length() < GLIDE_MIN_LAG)) g.mode = GLIDE_FOLLOW;
		else
		{
			// Where on the new trail the drawn position is. A projection
			// rather than the old distance plus one, because it also gets a
			// step back right, and a run starting from the shown position.
			float bestDistSq = -1.0f;
			for(int k = 0; k < GLIDE_TRAIL - 1; k++)
			{
				const Vec2f a(g.trail[k]);
				const Vec2f ab = Vec2f(g.trail[k + 1]) - a;
				const float lenSq = ab.lengthSq();
				float t = 0.0f;
				if(lenSq > 0.0f)
				{
					t = ((drawnBefore - a) ^ ab) / lenSq;
					if(t < 0.0f) t = 0.0f;
					else if(t > 1.0f) t = 1.0f;
				}

				const float distSq = (drawnBefore - (a + ab * t)).lengthSq();
				if(bestDistSq < 0.0f || distSq < bestDistSq)
				{
					bestDistSq = distSq;
					g.behind = static_cast<float>(k) + t;
				}
			}

			// Turned back before the drawing came to the cell left: it need
			// not go there and back.
			if(g.trail[0] == g.trail[2] && g.behind >= 2.0f)
			{
				g.behind -= 2.0f;
				for(int k = 0; k < GLIDE_TRAIL; k++) g.trail[k] = g.trail[min(k + 2, GLIDE_TRAIL - 1)];
			}

			g.correction = drawnBefore - glidePoint(g, g.behind);

			if(steadyInterval)
			{
				// A step that starts with the lag the one before it ended
				// with has exactly a cell to go, the first the lag less.
				g.interval = static_cast<float>(steadyInterval);
				g.speed = (g.behind - GLIDE_STEADY_LAG / g.interval) / g.interval;
			}
			else
			{
				// No longer than the longest that is a pace: a pause taken for
				// one would plan a crawl over the whole of it.
				const float longest = longestInterval(decay);
				float paced = interval < longest ? interval : longest;
				if(paced < GLIDE_MIN_INTERVAL) paced = GLIDE_MIN_INTERVAL;
				if(g.mode == GLIDE_RUN) g.interval += GLIDE_PACE_WEIGHT * (paced - g.interval);
				else g.interval = paced;

				// How far behind the shown position will be when the next step
				// is due, and never so little that the stop would be abrupt.
				const float shownLag = (Vec2f(position) - shown).length() * powf(decay, g.interval - 1.0f);
				const float stopLag = GLIDE_STOP_LAG * g.behind / (g.interval + GLIDE_STOP_LAG);
				// Nor more than the easing would leave from here, or the speed
				// can come out as nothing and the run stand still.
				const float easedLag = g.behind * powf(decay, g.interval);
				float targetLag = shownLag > stopLag ? shownLag : stopLag;
				if(targetLag > easedLag) targetLag = easedLag;
				g.speed = (g.behind - targetLag) / g.interval;
				if(g.speed < 0.0f) g.speed = 0.0f;
			}
			g.mode = GLIDE_RUN;
		}
	}

	if(g.mode == GLIDE_FOLLOW)
	{
		// The shown position closes in on the cell by the same factor, so
		// a drawn position already there stays there.
		g.offset *= decay;
		return;
	}

	// Half a tick of slack, since the expected interval is an average. A steady
	// one is exact, and its run goes on for the tick the next step is due in:
	// the frames before that tick are drawn towards it without knowing whether
	// the step comes, and would brake a little ahead of every one.
	const float slack = steadyInterval ? -0.5f : 0.5f;
	if(g.mode == GLIDE_RUN && static_cast<float>(g.sinceStep) + slack >= g.interval)
	{
		// v, vk, vk^2 ... adds up to exactly behind.
		g.decay = (g.behind + g.speed > 0.0f) ? g.behind / (g.behind + g.speed) : 0.0f;
		g.mode = GLIDE_STOP;
	}

	if(g.mode == GLIDE_STOP)
	{
		// Never slower than the easing itself, so a stop always ends.
		g.speed *= g.decay;
		const float eased = g.behind * decay;
		g.behind -= g.speed;
		if(g.behind > eased) g.behind = eased;
	}
	else g.behind -= g.speed;
	if(g.behind < 0.0f) g.behind = 0.0f;

	g.correction *= decay;
	g.offset = glidePoint(g, g.behind) + g.correction - shown;

	if(g.mode == GLIDE_STOP && g.behind < 0.002f) g.mode = GLIDE_FOLLOW;
}

uint Object::getFlags() const
{
	return flags;
}

void Object::setFlags(uint flags)
{
	this->flags = flags;
}

int Object::getDepth() const
{
	return depth;
}

void Object::setDepth(int depth)
{
	this->depth = depth;
}

bool Object::isGhost() const
{
	return ghost;
}

void Object::setGhost(bool ghost)
{
	this->ghost = ghost;
}

int Object::getDestroyTime() const
{
	return destroyTime;
}

void Object::setDestroyTime(int destroyTime)
{
	this->destroyTime = destroyTime;
}

bool Object::isAlive() const
{
	return deathCountDown == 1.0f;
}

bool Object::toBeRemoved() const
{
	return deathCountDown <= 0.0f;
}

void Object::setCollisionSound(const std::string& collisionSound)
{
	this->collisionSound = collisionSound;
}

bool Object::isTeleporting() const
{
	return teleporting != 0.0f;
}

bool Object::hasTeleportFailed() const
{
	return teleportFailed;
}

bool Object::isFalling() const
{
	return falling > 0.0f;
}

void Object::onBeforeRender()
{
	rebuildSprites();
}

void Object::updateSprites()
{
}

const Sprites& Object::getSprites()
{
	rebuildSprites();
	return sprites;
}

void Object::rebuildSprites()
{
	sprites.clear();
	sprites.setTexture(level.getSpritesTexture());
	sprites.setTeleporting(getShownTeleporting());
	updateSprites();
}

float Object::getShownTeleporting() const
{
	const float fraction = level.getTickFraction();
	if(fraction == 0.0f || teleporting == 0.0f) return teleporting;
	return min(teleporting > 0.0f ? 1.0f : 0.0f, teleporting + 0.02f * fraction);
}

uint Object::getMass() const
{
	return mass;
}

void Object::setMass(uint mass)
{
	this->mass = mass;
}

uint Object::getUID() const
{
	return uid;
}

void Object::setUID(uint uid)
{
	this->uid = uid;
}

uint Object::getBatchNumber() const
{
	return batchNumber;
}

void Object::setBatchNumber(uint batchNumber)
{
	this->batchNumber = batchNumber;
}

std::string Object::getToolTip() const
{
	return toolTip;
}

void Object::setToolTip(const std::string& toolTip)
{
	this->toolTip = toolTip;
}

Vec4f Object::getStdColor(uint color)
{
	switch(color % 6)
	{
	case 0:
		return Vec4f(0.9f, 0.9f, 0.9f, 1.0f);
	case 1:
		return Vec4f(0.4f, 0.9f, 0.4f, 1.0f);
	case 2:
		return Vec4f(0.4f, 0.4f, 0.9f, 1.0f);
	case 3:
		return Vec4f(0.4f, 0.9f, 0.9f, 1.0f);
	case 4:
		return Vec4f(0.9f, 0.9f, 0.4f, 1.0f);
	case 5:
		return Vec4f(0.9f, 0.4f, 0.9f, 1.0f);
	}

	return Vec4f(0.0f, 0.0f, 0.0f, 0.0f);
}

Vec2i Object::intToDir(int dir)
{
	switch(dir % 4)
	{
	case 0: return Vec2i(0, -1);
	case 1: return Vec2i(1, 0);
	case 2: return Vec2i(0, 1);
	case 3: return Vec2i(-1, 0);
	default: return Vec2i(0, 0);
	}
}

int Object::dirToInt(const Vec2i& dir)
{
	Vec2i a(abs(dir.x), abs(dir.y));
	if(a.x >= a.y) return dir.x < 0 ? 3 : 1;
	else return dir.y < 0 ? 0 : 2;
}