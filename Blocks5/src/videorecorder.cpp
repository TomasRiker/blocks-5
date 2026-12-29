#include "pch.h"
#include "engine.h"
#include "videorecorder.h"
#include "audiocapture.h"

#include "minih264e.h"
#include "minimp4.h"
extern "C"
{
#include "layer3.h"
}

namespace
{
	// The time scale of the video track, as mp4_h26x_write_init creates it.
	const uint k_videoTimeScale = 90000;

	// Frames that may wait for the encoder, about a quarter of a second and
	// 10 MB. The main loop takes a frame when a pass gets to it, so two can
	// come much less than a thirtieth of a second apart, and now and then one
	// takes long to encode. With nowhere to wait, frames would be left out
	// although the encoder is fast enough on average.
	const uint k_numInputBuffers = 8;

	// minih264 needs width and height in whole 16x16 macroblocks. 640x480
	// fits; any other size is rounded down.
	inline int roundDownTo16(int value)
	{
		return value & ~15;
	}

	int writeCallback(int64_t offset, const void* p_buffer, size_t size, void* p_token)
	{
		FILE* p_file = static_cast<FILE*>(p_token);
		// minimp4 seeks back to patch the header when it closes, and a long is
		// 32 bits on Windows: past 2 GB the cast would go negative.
#ifdef _WIN32
		if(_fseeki64(p_file, offset, SEEK_SET)) return 1;
#else
		if(fseeko(p_file, static_cast<off_t>(offset), SEEK_SET)) return 1;
#endif
		return fwrite(p_buffer, 1, size, p_file) != size;
	}

}

struct VideoRecorderImpl
{
	VideoRecorderImpl()
		: error(false)
		, fps(30)
		, videoBitrate(0)
		, audioBitrate(0)
		, inputWrite(0)
		, inputRead(0)
		, p_yuv(0)
		, p_encoder(0)
		, p_scratch(0)
		, p_file(0)
		, p_mux(0)
		, p_shine(0)
		, p_audioBuffer(0)
		, audioSamplesPerPass(0)
		, audioTrack(-1)
		, p_audioCapture(0)
		, p_heldFrame(0)
		, heldFrameSize(0)
		, heldFrameCapacity(0)
		, heldTimecode(0)
		, haveHeldFrame(false)
		, p_thread(0)
		, p_framesWaiting(0)
		, p_buffersFree(0)
		, finish(false)
		, numFrames(0)
		, encodeUS(0)
		, maxEncodeUS(0)
		, captureUS(0)
		, maxCaptureUS(0)
	{
		memset(&h264Writer, 0, sizeof(h264Writer));
		memset(inputs, 0, sizeof(inputs));
	}

	int threadProc();
	void encodeFrame(const uint8_t* p_rgbx, uint timecode);
	void convertFrame(const uint8_t* p_rgbx);
	void drainAudio();
	void flushHeldFrame(uint durationTicks);

	bool error;
	uint fps;
	uint videoBitrate;
	uint audioBitrate;

	Vec2i inputSize;      // what the caller supplies
	Vec2i encodedSize;    // rounded down to a multiple of 16

	// A ring: the caller fills inputs[inputWrite], the thread encodes
	// inputs[inputRead]. Each index belongs to its one side, and the two
	// semaphores below say what the other side has done.
	struct Input
	{
		uint8_t* p_rgbx;
		uint timecode;
	};
	Input inputs[k_numInputBuffers];
	uint inputWrite;
	uint inputRead;

	uint8_t* p_yuv;              // Y, then U, then V, all in one block
	H264E_persist_t* p_encoder;
	H264E_scratch_t* p_scratch;

	FILE* p_file;
	MP4E_mux_t* p_mux;
	mp4_h26x_writer_t h264Writer;

	shine_t p_shine;
	short* p_audioBuffer;        // interleaved, audioSamplesPerPass stereo samples
	int audioSamplesPerPass;
	int audioTrack;
	AudioCapture* p_audioCapture;

	// minih264 returns a pointer into its own buffer that goes invalid on the
	// next call. A frame is held back all the same, because its duration is
	// only known once the next one arrives - hence the copy.
	uint8_t* p_heldFrame;
	int heldFrameSize;
	int heldFrameCapacity;
	uint heldTimecode;
	bool haveHeldFrame;

	SDL_Thread* p_thread;
	SDL_sem* p_framesWaiting;
	SDL_sem* p_buffersFree;
	volatile bool finish;

	// For the line in the log that says where a slow recording loses its time.
	uint numFrames;
	uint64 encodeUS, maxEncodeUS;     // the thread's
	uint64 captureUS, maxCaptureUS;   // the caller's
};

int videoRecorderThreadProc(void* p_param)
{
	return static_cast<VideoRecorderImpl*>(p_param)->threadProc();
}

void VideoRecorderImpl::convertFrame(const uint8_t* p_rgbx)
{
	// RGBX to planar YUV420. The frame arrives from glReadPixels upside down,
	// and the source row is therefore counted from the bottom. Where the frame
	// is wider or taller than the multiple of 16, it is cropped centred.
	const int w = encodedSize.x;
	const int h = encodedSize.y;
	const int offsetX = (inputSize.x - w) / 2;
	const int offsetY = (inputSize.y - h) / 2;
	const int srcPitch = inputSize.x * 4;

	uint8_t* p_y = p_yuv;
	uint8_t* p_u = p_y + w * h;
	uint8_t* p_v = p_u + (w * h) / 4;

	for(int j = 0; j < h; j++)
	{
		const uint8_t* p_row = p_rgbx + (size_t)(inputSize.y - 1 - (j + offsetY)) * srcPitch + offsetX * 4;
		uint8_t* p_dst = p_y + (size_t)j * w;
		for(int i = 0; i < w; i++)
		{
			const int r = p_row[i * 4 + 0], g = p_row[i * 4 + 1], b = p_row[i * 4 + 2];
			p_dst[i] = static_cast<uint8_t>(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
		}
	}

	// Chroma as a 2x2 average
	for(int j = 0; j < h / 2; j++)
	{
		for(int i = 0; i < w / 2; i++)
		{
			int r = 0, g = 0, b = 0;
			for(int dy = 0; dy < 2; dy++)
			{
				const uint8_t* p_row = p_rgbx + (size_t)(inputSize.y - 1 - (2 * j + dy + offsetY)) * srcPitch + offsetX * 4;
				for(int dx = 0; dx < 2; dx++)
				{
					r += p_row[(2 * i + dx) * 4 + 0];
					g += p_row[(2 * i + dx) * 4 + 1];
					b += p_row[(2 * i + dx) * 4 + 2];
				}
			}
			r >>= 2; g >>= 2; b >>= 2;
			p_u[j * (w / 2) + i] = static_cast<uint8_t>(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
			p_v[j * (w / 2) + i] = static_cast<uint8_t>((( 112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
		}
	}
}

void VideoRecorderImpl::drainAudio()
{
	if(!p_shine || !p_audioCapture) return;

	while(p_audioCapture->getNumSamplesReady() >= audioSamplesPerPass)
	{
		p_audioCapture->getSamples(p_audioBuffer, audioSamplesPerPass);

		int numBytes = 0;
		unsigned char* p_mp3 = shine_encode_buffer_interleaved(p_shine, p_audioBuffer, &numBytes);
		if(numBytes > 0)
		{
			MP4E_put_sample(p_mux, audioTrack, p_mp3, numBytes, audioSamplesPerPass, MP4E_SAMPLE_RANDOM_ACCESS);
		}
	}
}


void VideoRecorderImpl::flushHeldFrame(uint durationTicks)
{
	if(!haveHeldFrame) return;
	mp4_h26x_write_nal(&h264Writer, p_heldFrame, heldFrameSize, durationTicks);
	haveHeldFrame = false;
}

void VideoRecorderImpl::encodeFrame(const uint8_t* p_rgbx, uint timecode)
{
	convertFrame(p_rgbx);

	H264E_io_yuv_t yuv;
	yuv.yuv[0] = p_yuv;
	yuv.yuv[1] = p_yuv + encodedSize.x * encodedSize.y;
	yuv.yuv[2] = yuv.yuv[1] + (encodedSize.x * encodedSize.y) / 4;
	yuv.stride[0] = encodedSize.x;
	yuv.stride[1] = encodedSize.x / 2;
	yuv.stride[2] = encodedSize.x / 2;

	H264E_run_param_t runParam;
	memset(&runParam, 0, sizeof(runParam));
	// 2 leaves out splitting a macroblock's motion and the 4x4 intra modes in
	// the frames between key frames. Measured on five seconds of six levels:
	// half the time or less (6.2 to 2.8 ms a frame in level 1), for at most
	// 0.2 dB at the same bitrate. An old laptop needs several times as long,
	// and has 33 ms for a frame beside the running game.
	runParam.encode_speed = 2;
	// On a still picture the rate control never reaches its limit and the
	// encoder sits at qp_min: measured on the menu, 16 costs 1976 kbit/s
	// for 46.7 dB and 22 costs 866 for 41.7 dB, with no visible
	// difference. A moving picture gets about 25 from the rate control
	// either way.
	runParam.qp_min = 22;
	runParam.qp_max = 42;
	runParam.desired_frame_bytes = videoBitrate / 8 / (fps ? fps : 30);

	uint8_t* p_nal = 0;
	int nalSize = 0;
	if(H264E_encode(p_encoder, p_scratch, &runParam, &yuv, &p_nal, &nalSize) || nalSize <= 0) return;

	// The previous frame ran until now - that is what fixes its duration.
	if(haveHeldFrame)
	{
		uint elapsed = timecode - heldTimecode;
		if(elapsed < 1) elapsed = 1;
		flushHeldFrame(elapsed * k_videoTimeScale / (fps ? fps : 30));
	}

	if(nalSize > heldFrameCapacity)
	{
		delete[] p_heldFrame;
		heldFrameCapacity = nalSize * 2;
		p_heldFrame = new uint8_t[heldFrameCapacity];
	}
	memcpy(p_heldFrame, p_nal, nalSize);
	heldFrameSize = nalSize;
	heldTimecode = timecode;
	haveHeldFrame = true;
}

int VideoRecorderImpl::threadProc()
{
	if(audioBitrate && p_audioCapture) p_audioCapture->start();

	while(true)
	{
		if(SDL_SemWaitTimeout(p_framesWaiting, 10))
		{
			// Only once nothing waits any more, so that the video runs up to
			// the moment it was stopped. finish is set after the last frame
			// was handed over, hence the second look.
			if(finish && !SDL_SemValue(p_framesWaiting)) break;
			continue;
		}

		// Audio first: the capture's ring buffer must not overflow.
		drainAudio();

		const uint64 begin = getExactTimeUS();
		encodeFrame(inputs[inputRead].p_rgbx, inputs[inputRead].timecode);
		const uint64 elapsed = getExactTimeUS() - begin;
		numFrames++;
		encodeUS += elapsed;
		maxEncodeUS = max(maxEncodeUS, elapsed);

		inputRead = (inputRead + 1) % k_numInputBuffers;
		SDL_SemPost(p_buffersFree);
	}

	// The last frame gets an ordinary frame duration.
	flushHeldFrame(k_videoTimeScale / (fps ? fps : 30));

	if(audioBitrate && p_audioCapture)
	{
		drainAudio();
		p_audioCapture->stop();
	}

	if(numFrames)
	{
		printfLog("  Recorded %u of %u video frames. Encoding took %.1f ms a frame (at most %.1f), drawing and reading %.1f ms (at most %.1f).\n",
				  numFrames, heldTimecode + 1,
				  0.001 * static_cast<double>(encodeUS) / numFrames, 0.001 * static_cast<double>(maxEncodeUS),
				  0.001 * static_cast<double>(captureUS) / numFrames, 0.001 * static_cast<double>(maxCaptureUS));
	}

	if(p_shine)
	{
		int numBytes = 0;
		unsigned char* p_mp3 = shine_flush(p_shine, &numBytes);
		if(numBytes > 0) MP4E_put_sample(p_mux, audioTrack, p_mp3, numBytes, audioSamplesPerPass, MP4E_SAMPLE_RANDOM_ACCESS);
	}

	// Only here are the file's index tables built - and with them the esds.
	mp4_h26x_write_close(&h264Writer);
	if(p_mux) MP4E_close(p_mux);

	if(p_file) fclose(p_file);
	p_mux = 0;
	p_file = 0;

	return 0;
}

VideoRecorder::VideoRecorder(const std::string& videoFilename,
							 const Vec2i& inputFrameSize,
							 const Vec2i& outputFrameSize,
							 uint videoBitrate,
							 uint audioBitrate,
							 uint fps)
{
	p_impl = new VideoRecorderImpl;
	p_impl->fps = fps ? fps : 30;
	p_impl->videoBitrate = videoBitrate;
	p_impl->audioBitrate = audioBitrate;
	p_impl->inputSize = inputFrameSize;
	p_impl->encodedSize = Vec2i(roundDownTo16(outputFrameSize.x), roundDownTo16(outputFrameSize.y));

	if(p_impl->encodedSize.x < 16 || p_impl->encodedSize.y < 16)
	{
		printfLog("+ ERROR: Frame size %dx%d is too small to encode.\n", outputFrameSize.x, outputFrameSize.y);
		p_impl->error = true;
		return;
	}
	if(p_impl->encodedSize != outputFrameSize)
	{
		printfLog("- WARNING: Recording %dx%d instead of %dx%d; H.264 needs a multiple of 16.\n",
				  p_impl->encodedSize.x, p_impl->encodedSize.y, outputFrameSize.x, outputFrameSize.y);
	}

	// Video encoder
	H264E_create_param_t createParam;
	memset(&createParam, 0, sizeof(createParam));
	createParam.width = p_impl->encodedSize.x;
	createParam.height = p_impl->encodedSize.y;
	// A key frame every four seconds. The interval hardly touches quality
	// (measured 40.86 to 40.97 dB from one second to eight); what a longer one
	// costs is seeking, since a player can only jump to a key frame.
	createParam.gop = p_impl->fps * 4;
	// A one-second buffer for the rate control. At vbv_size_bytes == 0
	// minih264 never pulls an outlier back, and one frame may exceed
	// desired_frame_bytes sixteenfold: measured over twenty seconds of a busy
	// level, 3073 kbit/s against the 2840 asked for without it, 2849 with it.
	createParam.num_layers = 1;
	createParam.vbv_size_bytes = videoBitrate / 8;
	createParam.max_threads = 0;

	int persistSize = 0, scratchSize = 0;
	if(H264E_sizeof(&createParam, &persistSize, &scratchSize))
	{
		printfLog("+ ERROR: Could not size the H.264 encoder.\n");
		p_impl->error = true;
		return;
	}
	p_impl->p_encoder = static_cast<H264E_persist_t*>(::operator new(persistSize));
	p_impl->p_scratch = static_cast<H264E_scratch_t*>(::operator new(scratchSize));
	if(H264E_init(p_impl->p_encoder, &createParam))
	{
		printfLog("+ ERROR: Could not initialize the H.264 encoder.\n");
		p_impl->error = true;
		return;
	}

	for(uint i = 0; i < k_numInputBuffers; i++) p_impl->inputs[i].p_rgbx = new uint8_t[inputFrameSize.x * inputFrameSize.y * 4];
	p_impl->p_yuv = new uint8_t[(p_impl->encodedSize.x * p_impl->encodedSize.y * 3) / 2];

	// File and container
	p_impl->p_file = fopen(videoFilename.c_str(), "wb");
	if(!p_impl->p_file)
	{
		printfLog("+ ERROR: Could not create video file: \"%s\"!\n", videoFilename.c_str());
		p_impl->error = true;
		return;
	}

	// Not fragmented: Windows' MP4 reader only knows 'moof' from Windows 8 on.
	p_impl->p_mux = MP4E_open(0, 0, p_impl->p_file, writeCallback);
	if(!p_impl->p_mux ||
	   MP4E_STATUS_OK != mp4_h26x_write_init(&p_impl->h264Writer, p_impl->p_mux,
											 p_impl->encodedSize.x, p_impl->encodedSize.y, 0))
	{
		printfLog("+ ERROR: Could not start the MP4 writer.\n");
		p_impl->error = true;
		return;
	}

	// Audio track
	if(audioBitrate)
	{
		p_impl->p_audioCapture = Engine::inst().getAudioCapture();
		if(p_impl->p_audioCapture)
		{
			const int sampleRate = 48000;
			const int kbps = audioBitrate / 1000;
			if(shine_check_config(sampleRate, kbps) < 0)
			{
				printfLog("- WARNING: %d kbit/s at %d Hz is not an MP3 bitrate; recording without sound.\n", kbps, sampleRate);
				p_impl->p_audioCapture = 0;
				p_impl->audioBitrate = 0;
			}
			else
			{
				shine_config_t shineConfig;
				shine_set_config_mpeg_defaults(&shineConfig.mpeg);
				shineConfig.wave.channels = PCM_STEREO;
				shineConfig.wave.samplerate = sampleRate;
				shineConfig.mpeg.mode = STEREO;
				shineConfig.mpeg.bitr = kbps;
				p_impl->p_shine = shine_initialise(&shineConfig);
			}
		}

		if(p_impl->p_shine)
		{
			p_impl->audioSamplesPerPass = shine_samples_per_pass(p_impl->p_shine);
			p_impl->p_audioBuffer = new short[p_impl->audioSamplesPerPass * 2];

			MP4E_track_t audioTrackInfo;
			memset(&audioTrackInfo, 0, sizeof(audioTrackInfo));
			audioTrackInfo.object_type_indication = 0x6B;   // MPEG-1 Layer III
			memcpy(audioTrackInfo.language, "und", 4);
			audioTrackInfo.track_media_kind = e_audio;
			audioTrackInfo.time_scale = 48000;
			audioTrackInfo.u.a.channelcount = 2;
			p_impl->audioTrack = MP4E_add_track(p_impl->p_mux, &audioTrackInfo);

			if(p_impl->audioTrack < 0)
			{
				printfLog("- WARNING: Could not add the audio track; recording without sound.\n");
				shine_close(p_impl->p_shine);
				p_impl->p_shine = 0;
				p_impl->p_audioCapture = 0;
				p_impl->audioBitrate = 0;
			}
		}
	}

	p_impl->p_framesWaiting = SDL_CreateSemaphore(0);
	p_impl->p_buffersFree = SDL_CreateSemaphore(k_numInputBuffers);
	p_impl->p_thread = SDL_CreateThread(videoRecorderThreadProc, p_impl);
	if(!p_impl->p_thread)
	{
		printfLog("+ ERROR: Could not start the video encoding thread.\n");
		p_impl->error = true;
	}
}

VideoRecorder::~VideoRecorder()
{
	if(p_impl->p_thread)
	{
		p_impl->finish = true;
		SDL_WaitThread(p_impl->p_thread, 0);
		p_impl->p_thread = 0;
	}
	else if(p_impl->p_mux)
	{
		// The thread never ran; the file has to be closed all the same.
		mp4_h26x_write_close(&p_impl->h264Writer);
		MP4E_close(p_impl->p_mux);
		p_impl->p_mux = 0;
	}
	if(p_impl->p_file) { fclose(p_impl->p_file); p_impl->p_file = 0; }

	if(p_impl->p_framesWaiting) SDL_DestroySemaphore(p_impl->p_framesWaiting);
	if(p_impl->p_buffersFree) SDL_DestroySemaphore(p_impl->p_buffersFree);
	if(p_impl->p_shine) shine_close(p_impl->p_shine);

	::operator delete(p_impl->p_encoder);
	::operator delete(p_impl->p_scratch);
	for(uint i = 0; i < k_numInputBuffers; i++) delete[] p_impl->inputs[i].p_rgbx;
	delete[] p_impl->p_yuv;
	delete[] p_impl->p_audioBuffer;
	delete[] p_impl->p_heldFrame;
	delete p_impl;
}

bool VideoRecorder::isReadyForNextFrame() const
{
	return !p_impl->error && SDL_SemValue(p_impl->p_buffersFree) > 0;
}

void* VideoRecorder::getInputFrameBuffer()
{
	return p_impl->inputs[p_impl->inputWrite].p_rgbx;
}

void VideoRecorder::encodeNextFrame(uint timecode, uint64 captureUS)
{
	// Only this side takes buffers away, so one that was free still is.
	if(p_impl->error || SDL_SemTryWait(p_impl->p_buffersFree)) return;

	p_impl->captureUS += captureUS;
	p_impl->maxCaptureUS = max(p_impl->maxCaptureUS, captureUS);

	p_impl->inputs[p_impl->inputWrite].timecode = timecode;
	p_impl->inputWrite = (p_impl->inputWrite + 1) % k_numInputBuffers;

	// tell the thread that a new frame is there
	SDL_SemPost(p_impl->p_framesWaiting);
}

uint VideoRecorder::getFPS() const
{
	return p_impl->fps;
}

bool VideoRecorder::getError() const
{
	return p_impl->error;
}
