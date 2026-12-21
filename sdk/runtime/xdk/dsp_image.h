#pragma once
#include <cstdint>
#include <vector>

// The title's DSP effects image (XAudioDownloadEffectsImage) run on the host: the effects the image chains after the
// voice processor, recognised by their code. Called under DirectSound's lock.
namespace dsp {

constexpr uint32_t kBins = 32;  // mix bins, DSMIXBIN 0..31

// table: offset of the image's effect descriptor table; states: each effect's state segment in guest memory, the
// image's state copied in; reverb: the I3DL2 reverb's effect index from DSEFFECTIMAGELOC, -1 for none
void Load(const std::vector<uint8_t>& img, size_t table, const std::vector<uint32_t>& states, int32_t reverb);
bool Loaded();
// DSI3DL2LISTENER as 12 floats: the reverb's parameters worked out on the host (Reverb::Set)
void SetListener(const float* p);
// the I3DL2 reverb's state segment in guest memory (its words 0 to 69 the layout, 70 to 135 the parameters the title's
// library writes), 0 for none
uint32_t ReverbState();
// the title's library wrote the reverb's parameter words (70 to 135) for a new listener: the reverb takes them
void ListenerWritten();
// frames of kBins interleaved: the voice processor's mix in, the speaker bins 0..5 out
void Run(float* bins, uint32_t frames);

}  // namespace dsp
