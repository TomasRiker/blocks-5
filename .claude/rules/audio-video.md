---
paths:
  - "Blocks5/src/{audiocapture,videorecorder,sound,soundinstance,streamedsound,audiostream,as_ogg,as_wav}.{cpp,h}"
  - "Tools/encode_sounds.py"
  - "Blocks5/data/sounds.xml"
  - "WebBuild/web_audio.{cpp,h}"
  - "WebBuild/videorecorder_stub.cpp"
  - "Blocks5/libs/{minih264,minimp4,shine,openal-soft-1.25.2}/**"
---

# Audio and video: OpenAL, the mix, the sound files and recording

**The game runs where there is no sound output**, which on Windows takes no more than a desktop with nothing
plugged in: OpenAL Soft then opens no device. `Engine::openSound` puts the reason in the log and the game goes
on without a context (`Engine::hasSound`), and as nobody may call OpenAL without one, nothing gets that far: a
`Sound` loads no file and gives no instance, and `playMusic` requests no stream. So whoever calls `playSound` or
`createInstance` has to live with a 0. The lockout and an empty source pool give one too, but only now and
then, and here it is every time. `-nosound` (`?nosound=1`) is the same start by choice, and
`LinuxBuild/test/nosound.sh` the check (`testing.md`).

**The output can go away while the game runs, too**: a headset is unplugged, or a screen with the speakers in it
is switched off. OpenAL Soft stops every source then, and a source started again stops at once, until the device
is moved to another output, which `Engine::followOutput` asks for once a second. Nobody is told when there is
one: a looping `SoundInstance` knows what its owner last asked for (`state`) and starts its source again itself,
and `StreamedSound::pumpBuffers` starts any it finds stopped. So **a looping instance is deleted only once its
owner has stopped it**, never because its source has, since the owners keep the pointer in a static.

**The sound also moves where the system's default output becomes another while the old one is still there**, as
when a headset is plugged in. OpenAL Soft tells the game so from 1.24 on, on a thread of its own
(`ALC_SOFT_system_events`), `Engine::followOutput` moves the device, and every source plays on where it was. It
waits for the end of a video that is being made, because WASAPI goes on recording the output the video began
with; on Linux the sound server moves the game's sound and the recording by itself. `LinuxBuild/test/lostsound.sh`
is the check for both.

**Video recording** writes H.264 Baseline video and MP3 audio into an MP4, with no DLL involved:
`libs/minih264` encodes video, `libs/shine` audio, `libs/minimp4` writes the container, all vendored source.
Windows has decoded that combination natively since Windows 7 — container and H.264 since 7, the MP3 decoder
since Vista, and the MPEG-4 File Source documents its `'mp4a'` sample entry as meaning "AAC or MP3" — so a
recording plays on a clean install, which the old ffmpeg AVI did not. All three are plain C and were chosen
so an eventual Linux build can use the same ones. `videorecorder.cpp` does its own RGBX→YUV420 conversion
(the frame arrives from `glReadPixels` upside down) and holds each encoded frame back by one, because a
frame's duration is only known when the next arrives. minih264 needs the frame size to be a multiple of 16;
640x480 is.

**What a slow computer leaves out of a video is decided in two places.** The recorder keeps a few frames waiting
for its encoder, which runs at a speed setting that halves its time for next to no loss (`encodeFrame`), and
`Engine::recordFramesBefore` takes one frame a pass at most, so that drawing for the video cannot stretch the
passes until the game crawls. The log says after each recording how many frames of how many are in it and what
encoding, and drawing and reading one took.

**Recorded audio is a loopback capture of what the machine is playing**, not OpenAL — `audiocapture.cpp`
says why and how the two platforms differ. One thing about it is a build fact rather than an audio one:
libpulse is `dlopen`'d with its declarations written out by hand, so the build needs no libpulse-dev and the
game still starts where PulseAudio is absent.

**The capture is open only while a video is being made.** `Engine::init` asks `AudioCapture::prepare()`
whether one can be made at all and opens nothing; the recorder's thread calls `start()`, which opens the
device on a thread of its own and returns at once, and `stop()`, which closes it and logs what became of
it - from that thread, which is safe because the main thread is waiting for it in the recorder's
destructor. What the device takes to open is silence in front of its first samples, by the clock, so the
sound stays with the picture; a device that will not open leaves a silent track as long as the picture.
ROADMAP 46 has the measurements, and `LinuxBuild/test/record.sh` the check (`testing.md`).

**The mix is turned down, and that is not a taste setting.** A dozen effects and the music at full volume
sum past full scale, and wherever the mix becomes integers — on its way to the speakers or into a recorded
video — what lies beyond is clipped, audible as distortion. `MASTER_HEADROOM` at the top of `engine.cpp`
scales the finished mix before that, and the comment there carries the measurement and why the true-peak
ceiling picks the number. **OpenAL Soft hands its float output on unclamped**, its limiter off, so the peak
is read off a float32 null sink, where nothing stands between the mix and the meter; ROADMAP 64 has the
method. It belongs in the source rather than the options because it is a property of the mixture, not a
preference — the player's own sliders are untouched and still read 100%.

**The music has two volumes, and which one a track follows is the stream's to know.** The menu's music —
which the level selection and both editors play as well — follows `<MenuMusicVolume>`, a level's and the
ending's `<MusicVolume>`. `Engine::playMusic` is told which by its caller and tells the stream
(`StreamedSound::setMenuMusic`), which applies it in its one `AL_GAIN` call. Not the engine, because two
tracks overlap at every switch, the old one fading out while the new one fades in, and each fades at its
own volume. A `config.xml` from before the menu had a slider hands its one music volume to the menu too;
with no `config.xml` at all, both start at the same default.

**The sound files are repaired sources, and the mix decisions are not in them.** `Blocks5/data` holds a WAV
beside every shipped OGG, and `Tools/encode_sounds.py` produces one from the other **one to one** — 96 kbit/s
where libvorbis accepts it, stepping down where it does not (11025 Hz mono tops out at 48). Where a sound
should play quieter than its file, that factor lives in `data/sounds.xml` and is applied at playback: `Sound`
looks itself up once at construction and `SoundInstance` multiplies it into the single `alSourcef(…,
AL_GAIN, …)` call, so it covers `slideVolume` and every caller that sets a volume itself.

That split exists because the alternative had already failed silently. Eight OGGs had been exported at a
reduced level while the WAV beside them kept the loud original, so the intent lived only in the compressed
file: re-encoding from the source would have made `ricochet` 6.8 dB louder, `push` 5.1, `thunder` 4.6.
Measuring it back out needs the right comparison — the shipped OGG against a *freshly encoded* one from the
same WAV, since WAV-against-OGG folds in the encoder's own frequency-dependent loss, the same order as the
smallest of these factors (`syringe` at 0.914).

Three things belong in the WAV instead: no DC offset, endpoints on zero, nothing clipped. A 20 Hz high-pass
takes the first — measured, it costs at most 0.8 dB of BS.1770 loudness while removing up to 6.6 dB of RMS,
because what it removes is inaudible. Half-cosine fades of 5 ms take the second, **except on the eight looping
sounds** (`conveyorbelt`, `elevator`, `gas`, `laser`, `mask`, `rain`, `thunderstorm`, `toxic`), where the end
*is* the beginning. Those also need the high-pass convolved **circularly** rather than linearly: a looping
sound is periodic, and the filter's transient otherwise droops both ends and made the seam 10–12 dB worse. The
third cannot be repaired — clipped peaks are gone, and getting back under full scale means lowering the level.
