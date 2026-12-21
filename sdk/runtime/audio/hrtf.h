#pragma once
// The console's HRTF for mono 3D voices, from the title's own DirectSound library (xdk/dsound.cpp mixes with it).
//
// What the XDK 4134 library does, as read in GunValkyrie's XBE (addresses there; PORTING.md has the walk through):
// - DirectSoundUseFullHRTF (0x1901F6) puts the full 3D pass in the library's table of 3D steps (0x190127), the
//   filter pick (0x192399) among them. It is given the azimuth alone: the angle step (0x1920F6) leaves the elevation
//   at 0.
// - The pick rounds the azimuth's size to a step of 3 degrees (int(|az| + 1.5) / 3 * 3); on surround speakers a sound
//   behind is folded to the front (180 - a past 90); past 180 it is 0. The pair for a is entry (180 - a) / 3 of a table
//   of 61 pairs of 32 byte entries, 180 degrees first: the first entry is the far ear's, the second the near ear's.
//   On the right (az not below 0) the left ear takes the first, the right ear the second; on the left the other way.
// - The upload (0x193DFD) writes both entries' first 31 bytes to the voice processor's filter registers unchanged,
//   two taps an ear a register, and the far entry's byte 31 as the interaural delay in samples, plus for a sound on
//   the right (the left ear later), minus on the left. The near entry's byte 31 is always 0.
// - A tap is the voice processor's 8 bit float: a sign, 3 exponent bits and 4 mantissa bits, (e ? 16 + m : m) << (e ? e
//   - 1 : 0) in 2048ths (the largest code just under 1). The decode is checked on load: at 0 and 180 degrees both ears
//   alike, the near ear louder than the far in every band at the sides, the far delays the length of a head.
// The table is the title's (config [data] DSound_HrtfFilters), read from guest memory when the title asks for the full
// HRTF; nothing of it is kept in the runtime.
#include <cstdint>

namespace audio::hrtf {

constexpr int kTaps = 31;
constexpr int kPairs = 61;    // 0 to 180 degrees in steps of 3
constexpr int kGlide = 32;    // samples a change of filter is faded over, a voice processor frame
constexpr int kMaxDelay = 40;  // samples, past a head's; a table with longer is not taken

// one ear pair for a side: the taps each ear is filtered by, and the interaural delay in samples (plus: the left ear
// later, the sound on the right)
struct Filter {
    float left[kTaps];
    float right[kTaps];
    int delay;
};

// the title's table: kPairs pairs of 32 byte entries from guest memory; false, logged, when it fails the checks (the
// mixer then plays 3D voices by delay alone)
bool Load(const uint8_t* table);
bool Loaded();

// the library's pick for an azimuth (degrees, plus to the right; a NaN gives 0): an id for Get
int Pick(float azimuth, bool surround);
const Filter& Get(int id);

}  // namespace audio::hrtf
