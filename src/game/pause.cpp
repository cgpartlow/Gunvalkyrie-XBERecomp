// The game stands still while the quick menu is open.
//
// The main loop's step (0x621B0) runs the game's update (0x12A20: the 2D sprite layer emptied, then every task's
// update, 0x12970, where the game moves and the tasks put their 2D in the layer), then draws the frame (BeginFrame
// 0x63780, the scene 0x620B0, the 2D 0x63840, Present 0x63770), then the text, the input and the sound managers. With
// the menu open the update is left out (0x621BB goes on at 0x621C5, as its result of 1 would): the frame is drawn
// again as it was, 3D and 2D, presents go on, so the menu over it stays live, and nothing in the game moves.
#include <cstdint>

#include "common/quick_menu.h"
#include "xdk/hle.h"

// 0x621BB, the main loop's call of the update: true leaves it out
bool PauseStep(X86Context&, uint8_t*) { return gv::QuickMenuOpen(); }
