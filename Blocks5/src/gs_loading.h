#ifndef _GS_LOADING_H
#define _GS_LOADING_H

/*** Class for the loading screen ***/

#include "gamestate.h"
#include "engine.h"

class Font;
class Texture;
class ParticleSystem;

class GS_Loading : public GameState
{
public:
	GS_Loading();
	~GS_Loading();

	void onRender();
	void onUpdate();
	void onEnter(const ParameterBlock& context);
	void onLeave(const ParameterBlock& context);
	void onGetFocus();
	void onLoseFocus();

	static const int NUM_LOGO_PARTS = 8;

private:
	// How big a part of the logo is and how far on its way from the bomb,
	// 0 to 1, once a tick.
	struct Spring
	{
		float size;
		float velocity;

		Spring() : size(0.0f), velocity(0.0f) {}
		void update();
	};

	void playIntroSounds();
	void updateBomb();
	void explode();
	void updateStar(int tick);
	void loadGraphics();
	void loadSounds();

	Engine& engine;
	Font* p_font;
	Texture* p_logo;
	Texture* p_sprites;
	ParticleSystem* p_particleSystem;       // 0 where the intro falls away
	ParticleSystem* p_fireParticleSystem;   // drawn additively, as a level's
	ParticleSystem* p_glowParticleSystem;   // the same, but over the others
	int time;
	int load;
	bool soundPlayed;
	Spring logoSprings[NUM_LOGO_PARTS];
	float cameraShake;
	float flash;
#ifdef __EMSCRIPTEN__
	bool waitingForClick;   // the browser blocks audio until the first gesture
	int waitTime;           // wait time in ms, drives the pulsing too
	int gestureTime;        // waitTime of the first input, -1 before it; only its sign is read
#endif
};

#endif