#ifndef _PARTICLESYSTEM_H
#define _PARTICLESYSTEM_H

/*** Class for a particle system ***/

// For Vertex, which the scratch buffer below is made of.
#include "renderer.h"

class Texture;

class ParticleSystem
{
public:
	// The numbers are byte offsets. The blank line separates what render()
	// reads from what only update() needs: the first six members are enough
	// for a vertex and fit into one cache line together. A colour is a Vec4f:
	// one 16-byte access and a single vector addition. sizeof(Particle) = 84.
	struct Particle
	{
		float rotation;				//  0
		float size;					//  4
		Vec4f color;				//  8
		Vec2b positionOnTexture;	// 24
		Vec2b sizeOnTexture;		// 26
		Vec2f position;				// 28

		// Who this particle belongs to and how many ticks it has left, sharing
		// four bytes; 65535 ticks is twenty-two minutes. An id of 0, the normal
		// case, means nobody: whatever wants to find its own particles again
		// stamps one in here and looks them up through begin()/end().
		ushort id;					// 36
		ushort lifetime;			// 38
		float deltaSize;			// 40
		Vec2f velocity;				// 44
		float damping;				// 52
		float gravity;				// 56
		Vec4f deltaColor;			// 60
		float deltaRotation;		// 76

		// For one that has to fade in as well as out: with this many ticks
		// left its colour stops moving by deltaColor and fades to nothing over
		// the rest of its life instead. 0 leaves deltaColor alone.
		ushort fadeOutTicks;		// 80

		// For one with a film of pictures side by side: so many texels to the
		// right with every tick.
		uchar filmStep;				// 82

		// For one that rises from behind the objects (RP_BEHIND, RP_RISEN): the
		// upper edge of the cell it comes from, in steps of 2 pixels, which a
		// byte has room for. 0 is for all others and keeps it where it is. The
		// top row gets that too, but nothing stands above it.
		uchar edge;					// 83
									// 84

		// Everything to zero: the forty-nine callers of addParticle() declare
		// a Particle on the stack and set only what they need, so a member none
		// of them knows about would otherwise arrive as a random number. Vec's
		// own default constructor is empty, hence every member is named here.
		Particle()
			: rotation(0.0f), size(0.0f), color(0.0f),
			  positionOnTexture(0), sizeOnTexture(0), position(0.0f),
			  id(0), lifetime(0), deltaSize(0.0f), velocity(0.0f),
			  damping(0.0f), gravity(0.0f), deltaColor(0.0f), deltaRotation(0.0f),
			  fadeOutTicks(0), filmStep(0), edge(0)
		{
		}

		// Holds the particle back for some ticks, so that all of an effect can
		// be added at once while its parts begin one after the other: it starts
		// as many ticks further back on its way as it has to wait. Only for one
		// that moves straight on (no damping, no gravity) and fades in from an
		// alpha of 0, since waiting means an alpha below that.
		void delay(int ticks);
	};

	typedef std::list<Particle> ParticleList;

	// Which particles render() draws. A flame behind an object must not hide
	// it, but as soon as it has risen above its cell it is nearer to the viewer
	// than whoever stands up there and has to cover them. So the system behind
	// the objects is drawn twice, once before them and once after them.
	enum RenderPart
	{
		RP_ALL,
		RP_BEHIND,	// all but those that have risen above their edge
		RP_RISEN	// those alone; they fade in on the way out of it
	};

	ParticleSystem(Texture* p_sprites);
	~ParticleSystem();

	// fraction is how far past the last tick the frame stands
	// (Engine::getTickFraction), 0 for the tick's own picture.
	// strength scales every particle's alpha.
	void render(float fraction, float strength = 1.0f, RenderPart part = RP_ALL);
	void update();
	void addParticle(const Particle& particle);
	Particle* getNewParticle();
	void clear();

	// A new mark for the particles of an object that has to find them again
	// (Particle::id)
	static ushort nextId();

	// Hands every particle that carries this id over to another system.
	void moveParticles(ushort id, ParticleSystem* p_target);

	// The largest number of particles one system has had to draw since the
	// last call, and 0 again afterwards. It is what sizes the vertex buffer,
	// which every system shares, so which system it was does not matter. A
	// static and not an #ifdef, because a member that exists in some
	// translation units and not in others makes two different classes; the
	// cost is a comparison per system per frame.
	static uint takePeakCount();

	// The living particles, for direct access. Anything that wants only its
	// own checks id - filtering by it is an if and needs no method of its own.
	ParticleList::iterator begin() { return particles.begin(); }
	ParticleList::iterator end() { return particles.end(); }

private:
	Texture* p_sprites;
	ParticleList particles;
	MTRand mt;

	static uint peakCount;

	// Must be a multiple of 4, because each particle is a quad. 32768 is
	// 8192 particles and exactly one MiB, against a measured worst case of
	// 4354 in the whole campaign (level 31, while 31 of the 42 stay under
	// 400). Above it render() hands the particles to the renderer in several
	// pieces, which changes only the number of calls: nine bombs going off
	// together (LinuxBuild/test/particle_stress.xml) reach about 12000.
	static const uint VERTEX_BUFFER_SIZE = 32768;

	// One buffer for every particle system, which is what makes the size
	// above affordable: it is scratch, filled and handed on within a single
	// render() call, and rendering is single-threaded. The level editor holds
	// six Levels of seven systems each - the one being edited and the five
	// palettes - so a buffer per system would be forty megabytes, most of
	// it in palettes that never spawn a particle.
	static Vertex* vertexBuffer();
};

#endif