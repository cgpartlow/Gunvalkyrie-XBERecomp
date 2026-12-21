#pragma once
// Recording what the mixer plays, to set the port's sound beside a recording of the console's (or an emulator's) and
// measure the difference. While it is on, three 48 kHz 32 bit float WAV files are written in capture\ beside the exe,
// named by the time it started (HHMMSS):
// - HHMMSS_speakers.wav: the six speaker bins as the output gets them (front left, front right, centre, sub, back
//   left, back right), before the device folds them;
// - HHMMSS_stereo.wav: those folded to two channels as a stereo device hears them (the centre and each back speaker
//   at 0.707 into their side);
// - HHMMSS_bins.wav: what the voices put in the 3D bins (front left, front right, back left, back right) and the I3DL2
//   reverb send, before the effects image runs: what the 3D placement and the distance did, apart from the effects.
// Started by --capture-audio on the command line (from the first sound to the end) or Toggle (the quick menu's
// DEBUG > AUDIO CAPTURE). The files are opened and written on the audio thread alone.
#include <cstdint>

namespace audio::capture {

// on, or off and the files finished; any thread, applied at the next block
void Toggle();
void Set(bool on);
bool On();

// the audio thread, once a block: the bins before the effects image (count bins from first, stride floats a frame),
// then the six speaker bins after it
void Bins(const float* bins, uint32_t stride, uint32_t first, uint32_t count, uint32_t frames);
void Speakers(const float* six, uint32_t frames);

}  // namespace audio::capture
