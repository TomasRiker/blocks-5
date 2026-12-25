#ifndef _RENDERLAYER_H
#define _RENDERLAYER_H

/*** The passes Level::render makes over the objects ***/

// A render layer is a pass, not a depth: Level::render walks these in the order
// written below - all but the last, which the level editor draws itself - and
// asks every object to draw what it has on that one. The order within a pass
// is Level::sortObjects' business.
//
// Single bits, so an object's set is the OR of the layers it draws on and a
// pass tests it with one AND (Object::getRenderLayers()); 32 at most. No file
// stores a layer, so the values can be renumbered freely.
enum RenderLayer
{
	RL_LAVA			= 0x001,	// the lava, all of it in one draw (Level::renderLava)
	RL_FLOOR		= 0x002,	// panels lying on the ground, under everything
	RL_WIRE			= 0x004,	// the electronics connections
	RL_MAIN			= 0x008,	// the middle ground, where nearly every object is
	RL_EFFECT		= 0x010,	// beams and shots, drawn over the middle ground
	RL_EDITOR		= 0x020,	// what only the level editor shows
	RL_LIGHT		= 0x040,	// the lights night vision accumulates
	RL_SPARKLE		= 0x080,	// the glints it adds to the picture and to them
	RL_OVERLAY		= 0x100,	// speech balloons and the hint note
	RL_HINT_PREVIEW	= 0x200		// the hint editor's own preview of a note
};

#endif
