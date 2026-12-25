#include "pch.h"
#include "lightbarriersender.h"
#include "engine.h"

LightBarrierSender::LightBarrierSender(Level& level,
									   const Vec2i& position,
									   int dir) : Object(level, 1)
{
	renderLayers = RL_MAIN | RL_EFFECT | RL_LIGHT | RL_SPARKLE;
	warpTo(position);
	flags = OF_MASSIVE | OF_FIXED | OF_TRANSPORTABLE;
	this->dir = wrapIndex(dir, 4);
	counter = 0;
}

LightBarrierSender::~LightBarrierSender()
{
}

void LightBarrierSender::updateSprites()
{
	sprites.add(Vec2i(64, 608)).rotation = 90.0f * dir;
}

void LightBarrierSender::onRender(RenderLayer layer,
								  const Vec4f& color)
{
	Vec2i sp = getDrawnPositionInPixels();

	if(layer == RL_MAIN) Engine::inst().renderSprites(sprites, color);
	else if(layer == RL_EFFECT || layer == RL_SPARKLE)
	{
		if(!beam.empty())
		{
			Vec2f oldDir(0.0f);
			Vec2f oldP(0.0f);
			Vec2f dir(0.0f);
			Vec2f p(0.0f);

			beamPoints.clear();

			// The corners are chosen on the traced points and taken from
			// the drawn ones.
			std::list<Vec2f> drawnBeam;
			level.getDrawnBeam(beam, beamAnchors, &drawnBeam);
			std::list<Vec2f>::const_iterator drawn = drawnBeam.begin();
			Vec2f drawnP(0.0f);

			std::list<Vec2f>::const_iterator last = beam.end();
			last--;
			uint n = 0;
			for(std::list<Vec2f>::const_iterator i = beam.begin(); i != beam.end(); ++i, ++drawn, ++n)
			{
				oldP = p;
				oldDir = dir;
				p = *i;
				drawnP = *drawn;
				dir = p - oldP;

				// The first two points and the last always: the second is
				// where the first real direction exists, and only from the
				// third on does a point that keeps it add nothing.
				if(n < 2 || i == last || dir != oldDir)
				{
					beamPoints.push_back(drawnP);
				}
			}

			// render the inner and the outer beam
			Renderer& renderer = Renderer::inst();
			renderer.push();
			// Onto the cell's centre line, where the lens is - see
			// BEAM_DRAW_OFFSET. The widths below are pixel counts: two for
			// the core, four for the glow.
			renderer.translate(-sp.x + BEAM_DRAW_OFFSET, -sp.y + BEAM_DRAW_OFFSET);

			// The sparkle pass is what night vision shows of the beam: it adds
			// to the light field as well, so it is seen where nothing else
			// shines, and white, since only its brightness counts there. The
			// daylight beam is faint beside the laser's on purpose, and scaling
			// it down again as the laser scales its own would leave nothing to
			// see in the dark, so this is the laser's sparkle and only a little
			// weaker, with this beam's own widths kept.
			float x = static_cast<float>(counter) * 0.8f;
			Vec4f color;
			if(layer == RL_EFFECT) color = Vec4f(1.0f, 0.1f, 0.0f, 0.2f + 0.05f * sinf(x));
			else color = Vec4f(0.25f, 0.25f, 0.25f, 0.2f * (0.2f + 0.05f * sinf(x)));
			renderer.polyline(beamPoints, 4.0f, color);
			renderer.point(drawnP, 4.0f, color);

			const float bright = 0.625f + 0.025f * glowJitter;
			if(layer == RL_EFFECT) color = Vec4f(1.0f, 0.225f + 0.025f * glowJitter, 0.0f, 0.3f + 0.1f * cosf(x));
			else color = Vec4f(bright, bright, bright, 0.2f * (0.9f + 0.1f * cosf(x)));
			renderer.polyline(beamPoints, 2.0f, color);
			renderer.point(drawnP, 2.0f, color);

			renderer.pop();
		}
	}
	else if(layer == RL_LIGHT)
	{
		// A size of 0.3 against the laser's 0.4, which by the relation
		// renderBeamShines describes is three quarters of its light.
		std::list<Vec2f> drawnBeam;
		level.getDrawnBeam(beam, beamAnchors, &drawnBeam);
		level.renderBeamShines(beam, drawnBeam, sp, 0.25f, 0.3f, 0.05f, glowJitter);
	}
}

void LightBarrierSender::onUpdate()
{
	beam.clear();
beamAnchors.clear();

	// compute the beam
	Vec2i beamDir = numberToDir(dir);
	Vec2f beamPos = Vec2f(7.5f, 7.5f) + getShownPositionInPixels();
	Vec2i beamPosF;
	BeamAnchor anchor;
	anchor.uidX = anchor.uidY = getUID();
	anchor.shownAt = getShownPositionInPixels();
	beam.push_back(beamPos);
	beamAnchors.push_back(anchor);
	beamPos += beamDir;

	int z = 0;

	while(true)
	{
		beamPosF = beamPos / 16;

		beam.push_back(beamPos);
		beamAnchors.push_back(anchor);
		if(!level.isValidPosition(beamPosF))
		{
			break;
		}

		bool reflected = false;

		// Is there something at this spot?
		Object* p_obj = 0;
		Vec2i tileHit;
		if(z > 2 && !level.isFreeAt2(beamPos, 0, &p_obj, &tileHit))
		{
			if(p_obj)
			{
				// An object blocks the way.
				const Vec2i objectAt = p_obj->getShownPositionInPixels();
				if(beamDir.x)
				{
					beamPos.x = 7.5f + objectAt.x;
					anchor.uidX = p_obj->getUID();
					anchor.shownAt.x = objectAt.x;
				}
				else if(beamDir.y)
				{
					beamPos.y = 7.5f + objectAt.y;
					anchor.uidY = p_obj->getUID();
					anchor.shownAt.y = objectAt.y;
				}
				beam.back() = beamPos;
				beamAnchors.back() = anchor;

				if(p_obj->reflectLaser(beamDir, true))
				{
					// OK, the object deflected the beam!
					reflected = true;
				}
				else
				{
					beamPos -= 5 * beamDir;
					beam.back() = beamPos;
				}
			}
			else
			{
				// A tile blocks the way. The beam ends at the tile hit, which
				// is not always the beam's own cell: the test reaches a pixel
				// either side, and a sender or a mirror on the move puts the
				// beam on a cell's edge.
				if(beamDir.x)
				{
					beamPos.x = 7.5f + tileHit.x * 16;
					anchor.uidX = 0;
				}
				else if(beamDir.y)
				{
					beamPos.y = 7.5f + tileHit.y * 16;
					anchor.uidY = 0;
				}
				beamPos -= 5 * beamDir;
				beam.back() = beamPos;
				beamAnchors.back() = anchor;
			}

			if(reflected && !beamDir.isZero())
			{
				if(p_obj)
				{
					Object* p_newObjectHit;
					do
					{
						beamPos += beamDir;
						p_newObjectHit = 0;
						level.isFreeAt2(beamPos, 0, &p_newObjectHit, &tileHit);
					} while(p_newObjectHit == p_obj);
				}
			}
			else break;
		}

		beamPos += beamDir * 4;
		z++;
	}

	// Once per tick, as the laser's: the pulse in onRender() runs at one
	// rate whatever the beam's length.
	counter++;
}

bool LightBarrierSender::changeInEditor(int mod)
{
	dir++;
	dir %= 4;

	return true;
}

void LightBarrierSender::saveAttributes(TiXmlElement* p_target)
{
	p_target->SetAttribute("dir", dir);
}