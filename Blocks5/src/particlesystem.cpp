#include "pch.h"
#include "particlesystem.h"
#include "engine.h"
#include "texture.h"
#ifdef __EMSCRIPTEN__
#define _mm_prefetch(a, h) ((void)0)
#define _MM_HINT_T1 0
#else
#include <xmmintrin.h>
#endif

void ParticleSystem::Particle::delay(int ticks)
{
	const float t = static_cast<float>(ticks);
	lifetime = static_cast<ushort>(lifetime + ticks);
	position -= t * velocity;
	size -= t * deltaSize;
	color -= deltaColor * t;
	rotation -= t * deltaRotation;
}

ParticleSystem::ParticleSystem(Texture* p_sprites)
{
	p_sprites->addRef();
	this->p_sprites = p_sprites;
	p_sprites->keepInMemory();
}

ParticleSystem::~ParticleSystem()
{
	p_sprites->release();
}

uint ParticleSystem::peakCount = 0;

Vertex* ParticleSystem::vertexBuffer()
{
	// A function-local static: no allocation, no destruction order, and
	// zeroed storage is a valid starting state.
	static Vertex buffer[VERTEX_BUFFER_SIZE];
	return buffer;
}

uint ParticleSystem::takePeakCount()
{
	const uint peak = peakCount;
	peakCount = 0;
	return peak;
}

// #define PROFILE_PARTICLESYSTEM_RENDER
#define PREFETCH_RENDER

void ParticleSystem::render(float fraction,
							float strength,
							RenderPart part)
{
#ifdef PROFILE_PARTICLESYSTEM_RENDER
	BEGIN_PROFILE(renderParticleSystem)
#endif

	// TODO: parallelization: n threads each prepare a vertex buffer, which are then drawn one after another

	Renderer::inst().setTexture(p_sprites->ref());

	const uint count = static_cast<uint>(particles.size());
	if(count > peakCount) peakCount = count;

	// The texture is set above and the blend by the caller; the buffer is
	// filled and handed to the renderer in one piece, or in several where a
	// frame has more particles than it holds.
	Renderer& renderer = Renderer::inst();
	const RenderState state = renderer.state();
	Vertex* const p_vertexBuffer = vertexBuffer();
	Vertex* p_vertex = p_vertexBuffer;

	// The boxes of the sprite that was drawn last: many particles in a row have
	// the same.
	const Texture::Box* p_boxes = 0;
	Vec2b boxesAt, boxesSize;

#ifdef PREFETCH_RENDER
	static const uint PREFETCH_STRIDE = 2;
	ParticleList::const_iterator prefetch = particles.begin();
	for(uint i = 0; i < PREFETCH_STRIDE && prefetch != particles.end(); ++i) ++prefetch;
#endif

	for(ParticleList::const_iterator i = particles.begin(); i != particles.end(); ++i)
	{
#ifdef PREFETCH_RENDER
		if(prefetch != particles.end())
		{
			const char* p_addr = reinterpret_cast<const char*>(&*prefetch);
			_mm_prefetch(p_addr, _MM_HINT_T1);
			_mm_prefetch(p_addr + 64, _MM_HINT_T1);
			++prefetch;
		}
#endif

		// Each particle a share of a tick further on, by exactly what update()
		// adds next: the position before the damping, as the integrator moves
		// before it damps.
		const Particle& p = *i;
		const float rotation = p.rotation + fraction * p.deltaRotation;
		float size = p.size + fraction * p.deltaSize;
		if(size < 0.0f) size = 0.0f;
		Vec4f color = p.color + p.deltaColor * fraction;
		color.a *= strength;
		const Vec2f position = p.position + p.velocity * fraction;

		if(part != RP_ALL)
		{
			// It begins to come out when its middle passes the edge, and has
			// come out when all of it is above.
			const float halfHeight = max(1.0f, 0.5f * p.sizeOnTexture.y * size);
			const float risen = p.edge ? (2.0f * p.edge - position.y) / halfHeight : 0.0f;
			if(part == RP_BEHIND)
			{
				if(risen >= 1.0f) continue;
			}
			else
			{
				if(risen <= 0.0f) continue;
				color.a *= min(1.0f, risen);
			}
		}

		// Only as much of the sprite as can change a pixel by half a step of
		// 255 or more. That leaves out a lot of the smoke, the glow and the gas.
		const float faintest = ceilf(0.5f / max(color.a, 0.001f));
		if(faintest > 255.0f) continue;
		if(!p_boxes || boxesAt != p.positionOnTexture || boxesSize != p.sizeOnTexture)
		{
			boxesAt = p.positionOnTexture;
			boxesSize = p.sizeOnTexture;
			p_boxes = p_sprites->getBoxesByAlpha(boxesAt, boxesSize);
		}
		const Texture::Box& box = p_boxes[static_cast<int>(faintest)];
		if(box.from.x >= box.to.x) continue;

		const float sinR = sinf(rotation);
		const float cosR = cosf(rotation);

		// The box from the sprite's middle, which is what it turns around
		const Vec2f middle = static_cast<Vec2f>(p.positionOnTexture) + static_cast<Vec2f>(p.sizeOnTexture) * 0.5f;
		const Vec2f from = (box.from - middle) * size;
		const Vec2f to = (box.to - middle) * size;

		// Only the first corner is built from the axes; each of the others is
		// one vector addition onto a corner already built.
		const Vec2f edgeX((to.x - from.x) * cosR, (from.x - to.x) * sinR);
		const Vec2f edgeY((to.y - from.y) * sinR, (to.y - from.y) * cosR);
		const Vec2f corner0(position.x + from.x * cosR + from.y * sinR, position.y - from.x * sinR + from.y * cosR);
		const Vec2f corner1 = corner0 + edgeX;
		const Vec2f corner2 = corner1 + edgeY;
		const Vec2f corner3 = corner0 + edgeY;

		if(p_vertex - p_vertexBuffer >= VERTEX_BUFFER_SIZE)
		{
			renderer.quads(state, p_vertexBuffer, static_cast<uint>(p_vertex - p_vertexBuffer));
			p_vertex = p_vertexBuffer;
		}

		// A colour past 1 is deliberate - a bomb's embers reach a red of 2.0,
		// the three spark bursts' 5.5 to 25.5 - and the renderer's program
		// clamps it.
		p_vertex[0].color = p_vertex[1].color = p_vertex[2].color = p_vertex[3].color = color;
		p_vertex[0].position = corner0;
		p_vertex[0].uv = box.from;
		p_vertex[1].position = corner1;
		p_vertex[1].uv = Vec2f(box.to.x, box.from.y);
		p_vertex[2].position = corner2;
		p_vertex[2].uv = box.to;
		p_vertex[3].position = corner3;
		p_vertex[3].uv = Vec2f(box.from.x, box.to.y);
		p_vertex += 4;
	}

	if(p_vertex != p_vertexBuffer) renderer.quads(state, p_vertexBuffer, static_cast<uint>(p_vertex - p_vertexBuffer));

#ifdef PROFILE_PARTICLESYSTEM_RENDER
	END_PROFILE(renderParticleSystem)
#endif
}

// Off like every other PROFILE_ toggle: switched on, every call logs a line,
// which during play means continuously.
// #define PROFILE_PARTICLESYSTEM_UPDATE
#define PREFETCH_UPDATE

void ParticleSystem::update()
{
#ifdef PROFILE_PARTICLESYSTEM_UPDATE
	BEGIN_PROFILE(updateParticleSystem)
#endif

#ifdef PREFETCH_UPDATE
	static const uint PREFETCH_STRIDE = 2;
	ParticleList::const_iterator prefetch = particles.begin();
	for(uint i = 0; i < PREFETCH_STRIDE && prefetch != particles.end(); ++i) ++prefetch;
#endif

	for(ParticleList::iterator i = particles.begin(); i != particles.end();)
	{
#ifdef PREFETCH_UPDATE
		if(prefetch != particles.end())
		{
			const char* p_addr = reinterpret_cast<const char*>(&*prefetch);
			_mm_prefetch(p_addr, _MM_HINT_T1);
			_mm_prefetch(p_addr + 64, _MM_HINT_T1);
			++prefetch;
		}
#endif

		Particle& p = *i;
		p.size += p.deltaSize;
		--p.lifetime;

		// delete old and too small particles
		if(!p.lifetime || p.size <= 0.0f) i = particles.erase(i);
		else
		{
			p.position += p.velocity;
			p.velocity *= p.damping;
			p.velocity.y += p.gravity;
			p.color += p.deltaColor;
			p.rotation += p.deltaRotation;
			p.positionOnTexture.x = static_cast<uchar>(p.positionOnTexture.x + p.filmStep);
			if(p.lifetime == p.fadeOutTicks) p.deltaColor = Vec4f(0.0f, 0.0f, 0.0f, -p.color.a / p.lifetime);
			++i;
		}
	}

#ifdef PROFILE_PARTICLESYSTEM_UPDATE
	END_PROFILE(updateParticleSystem)
#endif
}

void ParticleSystem::addParticle(const Particle& particle)
{
	const float particleDensity = Engine::inst().getParticleDensity();
	if(particleDensity != 1.0f && mt.rand() > 0.25f + 0.75f * particleDensity) return;

	particles.push_back(particle);
}

ParticleSystem::Particle* ParticleSystem::getNewParticle()
{
	const float particleDensity = Engine::inst().getParticleDensity();
	if(particleDensity != 1.0f && mt.rand() > 0.25f + 0.75f * particleDensity) return 0;

	particles.push_back(Particle());
	return &particles.back();
}

void ParticleSystem::clear()
{
	particles.clear();
}

ushort ParticleSystem::nextId()
{
	// The high bit stays clear, which the diamond machine's sparks have set,
	// and 0 would be no mark at all.
	static uint counter = 0;
	return static_cast<ushort>(1 + counter++ % 0x7FFF);
}

void ParticleSystem::moveParticles(ushort id,
								   ParticleSystem* p_target)
{
	for(ParticleList::iterator i = particles.begin(); i != particles.end();)
	{
		ParticleList::iterator next = i;
		++next;
		if(i->id == id) p_target->particles.splice(p_target->particles.end(), particles, i);
		i = next;
	}
}
