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

private:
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
	int time;
	int load;
	bool soundPlayed;
	float logoSize;
	float logoSizeVel;
	float cameraShake;
	float flash;
#ifdef __EMSCRIPTEN__
	bool waitingForClick;   // the browser blocks audio until the first gesture
	int waitTime;           // wait time in ms, drives the pulsing too
	int gestureTime;        // waitTime of the first input, -1 before it; only its sign is read
#endif
};

#endif