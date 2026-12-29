#ifndef _VIDEORECORDER_H
#define _VIDEORECORDER_H

/*** Class for recording videos ***/

// Writes H.264 (Baseline) and MP3 into an MP4 file: minih264 encodes the
// video, shine the audio and minimp4 writes the container, all three as
// source in libs/. Windows plays that combination without an extra codec
// since Windows 7, and the Linux build uses the same three libraries.
//
// The caller writes each frame as 32-bit RGBX into the buffer from
// getInputFrameBuffer() and announces it with encodeNextFrame(); encoding runs
// in a thread of its own.

struct VideoRecorderImpl;

class VideoRecorder
{
public:
	VideoRecorder(const std::string& videoFilename, const Vec2i& inputFrameSize, const Vec2i& outputFrameSize, uint videoBitrate, uint audioBitrate, uint fps);
	~VideoRecorder();

	// asks whether a buffer is free for the next frame; a few frames may wait
	// for the encoder
	bool isReadyForNextFrame() const;

	// returns the buffer the next frame to be recorded must be copied into (32-bit RGBX, row by row with no pitch)
	void* getInputFrameBuffer();

	// hands the frame in the buffer over to the encoder; timecode counts frame
	// periods since the recording began, captureUS is what drawing and reading
	// the frame took, for the log
	void encodeNextFrame(uint timecode, uint64 captureUS);

	uint getFPS() const;

	bool getError() const;

private:
	// not copyable - thread and file belong to exactly one object
	VideoRecorder(const VideoRecorder&);
	VideoRecorder& operator=(const VideoRecorder&);

	VideoRecorderImpl* p_impl;
};

#endif
