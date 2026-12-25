#include "pch.h"
#include "streamedsound.h"
#include "sound.h"
#include "audiostream.h"
#include "engine.h"

StreamedSound::StreamedSound(const std::string& filename, int) : Resource(filename)
{
	p_stream = 0;
	p_buffer = 0;
	sourceID = 0;
	p_thread = 0;
	p_streamLock = SDL_CreateMutex();
	playing = false;
	finish = false;
#ifndef __EMSCRIPTEN__
	p_stopSignal = 0;
#endif
	menuMusic = false;
	volume = pitch = 1.0f;
	volumeSlideSpeed = 0.0f;
	pitchSlideSpeed = 0.0f;
	stopAtSlideEnd = false;
	loopBegin = 0.0f;
	loopBeginInSlices = 0;

	p_stream = AudioStream::open(filename);
	if(!p_stream)
	{
		printfLog("+ ERROR: Could not create audio stream for audio file \"%s\".\n",
				  filename.c_str());
		error = 1;
		return;
	}

	// compute the buffer size in bytes (1/4 second)
	bufferSize = p_stream->getSampleRate() / 4 * p_stream->getSliceSize();

	if(!p_stream->getOpenALBufferFormat())
	{
		printfLog("+ ERROR: Format of audio file \"%s\" is not supported.\n",
				  filename.c_str());
		error = 2;
		return;
	}

	// allocate the buffer
	p_buffer = new char[bufferSize];

	// create the OpenAL buffers
	alGenBuffers(4, buffers);
}

StreamedSound::~StreamedSound()
{
	stop();
	delete p_stream;
	delete[] p_buffer;
	if(p_streamLock) SDL_DestroyMutex(p_streamLock);
}

void StreamedSound::play(bool loop)
{
	this->loop = loop;
	if(playing) return;

	// get an audio source
	sourceID = Sound::getFreeSource();
	setVolume(getVolume());
	setPitch(getPitch());

	// decode one buffer and queue it
	stream(buffers[0]);

	// play
	alSourcePlay(sourceID);

	finish = false;
	playing = true;
	startDecoderThread();
}

void StreamedSound::stop()
{
	if(!playing) return;

	// Join the thread first, then stop the source: pumpBuffers() restarts a
	// source it finds AL_STOPPED and would undo a stop issued before.
	joinDecoderThread();
	playing = false;

	alSourceStop(sourceID);

	// delete the sound source
	alDeleteSources(1, &sourceID);
	sourceID = 0;

	// delete all buffers
	alDeleteBuffers(4, buffers);
}

void StreamedSound::pause()
{
	alSourcePause(sourceID);
}

void StreamedSound::resume()
{
	alSourcePlay(sourceID);
}

float StreamedSound::getVolume() const
{
	return volume;
}

void StreamedSound::setVolume(float volume)
{
	this->volume = volume;
	if(sourceID)
	{
		const Engine& engine = Engine::inst();
		alSourcef(sourceID, AL_GAIN, volume * (menuMusic ? engine.getEffectiveMenuMusicVolume()
														  : engine.getEffectiveMusicVolume()));
	}
}

bool StreamedSound::isMenuMusic() const
{
	return menuMusic;
}

void StreamedSound::setMenuMusic(bool menuMusic)
{
	this->menuMusic = menuMusic;
	setVolume(getVolume());
}

float StreamedSound::getGain() const
{
	float gain = 0.0f;
	if(sourceID) alGetSourcef(sourceID, AL_GAIN, &gain);
	return gain;
}

float StreamedSound::getPitch() const
{
	return pitch;
}

void StreamedSound::setPitch(float pitch)
{
	this->pitch = pitch;
	if(sourceID) alSourcef(sourceID, AL_PITCH, pitch);
}

float StreamedSound::getLoopBegin() const
{
	return loopBegin;
}

void StreamedSound::setLoopBegin(float loopBegin)
{
	this->loopBegin = loopBegin;
	loopBeginInSlices = secondsToSlices(loopBegin);
}

uint StreamedSound::tellStream() const
{
	SDL_mutexP(p_streamLock);
	const uint position = p_stream->tell();
	SDL_mutexV(p_streamLock);
	return position;
}

void StreamedSound::seekStream(uint position)
{
	SDL_mutexP(p_streamLock);
	p_stream->seek(position);
	SDL_mutexV(p_streamLock);
}

uint StreamedSound::secondsToSlices(float t) const
{
	// A negative time is 0: a loop begin of -1 means "does not loop", and a
	// negative float converted to uint is undefined.
	return t > 0.0f ? static_cast<uint>(t * p_stream->getSampleRate()) : 0;
}

void StreamedSound::slideVolume(float targetVolume,
								float volumeSlideSpeed)
{
	if(targetVolume < 0.0f)
	{
		// Stop afterwards!
		targetVolume = 0.0f;
		stopAtSlideEnd = true;
	}
	else stopAtSlideEnd = false;

	this->targetVolume = targetVolume;
	this->volumeSlideSpeed = volumeSlideSpeed;
}

void StreamedSound::slidePitch(float targetPitch,
							   float pitchSlideSpeed)
{
	this->targetPitch = targetPitch;
	this->pitchSlideSpeed = pitchSlideSpeed;
}

bool StreamedSound::update()
{
	if(Engine::inst().wasVolumeChanged()) setVolume(getVolume());

#ifdef __EMSCRIPTEN__
	// There is no decoder thread here; the queue is filled from the logic
	// tick.
	if(playing && !finish) pumpBuffers();
#endif

	if(volumeSlideSpeed > 0.0f)
	{
		float currentVolume = getVolume();
		float newVolume = currentVolume * (1.0f - volumeSlideSpeed) + targetVolume * volumeSlideSpeed;
		if(abs(targetVolume - newVolume) < 0.01f)
		{
			newVolume = targetVolume;
			volumeSlideSpeed = 0.0f;

			if(stopAtSlideEnd)
			{
				// Stop now!
				return false;
			}
		}

		setVolume(newVolume);
	}

	if(pitchSlideSpeed > 0.0f)
	{
		float currentPitch = getPitch();
		float newPitch = currentPitch * (1.0f - pitchSlideSpeed) + targetPitch * pitchSlideSpeed;
		if(abs(targetPitch - newPitch) < 0.01f)
		{
			newPitch = targetPitch;
			pitchSlideSpeed = 0.0f;
		}

		setPitch(newPitch);
	}

	return true;
}

// One pass through the OpenAL queue: collect what has been played and refill
// it. Under Windows/Linux the decoder thread calls this on its own interval;
// in the browser there are no threads, and update() does it every logic tick.
void StreamedSound::pumpBuffers()
{
	// With its output gone, OpenAL counts every buffer as played at once, and
	// the music would run on ten times as fast with nobody to hear it.
	if(!Engine::inst().isOutputConnected()) return;

	// any buffers finished?
	int n = 0;
	alGetSourcei(sourceID, AL_BUFFERS_PROCESSED, &n);
	if(n > 0)
	{
		// get the buffers
		uint* p_buffers = new uint[n];
		alSourceUnqueueBuffers(sourceID, n, p_buffers);

		// refill these buffers
		for(int i = 0; i < n; i++) stream(p_buffers[i]);

		delete[] p_buffers;
	}

	// how many buffers are in the queue?
	n = 0;
	alGetSourcei(sourceID, AL_BUFFERS_QUEUED, &n);
	if(!n)
	{
		// play the sound again
		alSourcePlay(sourceID);
		return;
	}

	// A queue that runs dry stops the source, and refilling it does not start
	// it again. In the browser a tab switch does that: a hidden page gets no
	// requestAnimationFrame, and the queue holds one second. Only AL_STOPPED
	// is restarted, so a source paused on purpose stays paused.
	int state = AL_PLAYING;
	alGetSourcei(sourceID, AL_SOURCE_STATE, &state);
	if(state == AL_STOPPED) alSourcePlay(sourceID);
}

void StreamedSound::stream(uint bufferID)
{
	// read
	uint numSlices = bufferSize / p_stream->getSliceSize();
	SDL_mutexP(p_streamLock);
	uint numSlicesRead = p_stream->read(p_buffer, numSlices);
	if(numSlicesRead != numSlices)
	{
		if(loop)
		{
			// start again from the beginning
			p_stream->seek(loopBeginInSlices);
		}
		else finish = true;
	}
	SDL_mutexV(p_streamLock);

	// fill with data
	alBufferData(bufferID, p_stream->getOpenALBufferFormat(), p_buffer, numSlicesRead * p_stream->getSliceSize(), p_stream->getSampleRate());

	// queue it
	alSourceQueueBuffers(sourceID, 1, &bufferID);
}

// The decoder thread exists only under Windows and Linux: Emscripten's SDL
// aborts in SDL_CreateThread and SDL_WaitThread and has no semaphores.
#ifdef __EMSCRIPTEN__

void StreamedSound::startDecoderThread()
{
	// No thread: fill the remaining buffers right here, and topping up then
	// happens from update(), once per logic tick.
	for(int i = 1; i < 4; i++) stream(buffers[i]);
}

void StreamedSound::joinDecoderThread()
{
}

#else

// Milliseconds the decoder thread sleeps between two passes, and the floor
// the pitch below may shorten that to.
static const uint PUMP_INTERVAL = 100;
static const uint PUMP_INTERVAL_MIN = 10;

void StreamedSound::startDecoderThread()
{
	// A semaphore per run, made and destroyed with the thread: one kept across
	// runs could carry a post over and end the next thread at once.
	p_stopSignal = SDL_CreateSemaphore(0);
	p_thread = SDL_CreateThread(streamedSoundThreadProc, this);
}

void StreamedSound::joinDecoderThread()
{
	if(!p_thread) return;

	SDL_SemPost(p_stopSignal);
	SDL_WaitThread(p_thread, 0);
	p_thread = 0;

	SDL_DestroySemaphore(p_stopSignal);
	p_stopSignal = 0;
}

int StreamedSound::threadProc()
{
	// fill the remaining buffers
	for(int i = 1; i < 4; i++) stream(buffers[i]);

	// The wait doubles as the stop signal: SDL_SemWaitTimeout returns
	// SDL_MUTEX_TIMEDOUT after the interval and 0 as soon as
	// joinDecoderThread() posts, so a stop is prompt whatever the interval.
	// An error (-1) ends the thread as well.
	while(!finish)
	{
		pumpBuffers();

		// Four quarter-second buffers: one falls free every 250 ms, and a
		// pass leaves the other 750 ms queued ahead. A source at 2x pitch eats
		// the queue twice as fast, so dividing keeps that margin the same
		// fraction of it. Only upward: below 1 a longer wait buys nothing and
		// delays the restart of a dry queue. Asked of OpenAL, since the
		// member belongs to the main thread.
		float sourcePitch = 1.0f;
		alGetSourcef(sourceID, AL_PITCH, &sourcePitch);
		uint interval = PUMP_INTERVAL;
		if(sourcePitch > 1.0f)
			interval = max(PUMP_INTERVAL_MIN, static_cast<uint>(PUMP_INTERVAL / sourcePitch));

		if(SDL_SemWaitTimeout(p_stopSignal, interval) != SDL_MUTEX_TIMEDOUT) break;
	}

	return 0;
}

int streamedSoundThreadProc(void* p_param)
{
	StreamedSound* p_this = static_cast<StreamedSound*>(p_param);
	return p_this->threadProc();
}

#endif