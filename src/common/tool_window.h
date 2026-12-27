#pragma once
// The windows the port shows outside the game, in the quick menu's look (ui_skin.h): the one that prepares the game's code
// on the first start (sdk/runtime/app/game_code.cpp, through GameInfo::windows), the UI upscaler's (ui_upscale.cpp), the
// updater's (update.cpp), and the questions and messages they ask. Each is a machine standing free on the desktop, with
// a pressure gauge on a pipe at its left, its needle at the share done, or at YES or NO.
#include <functional>
#include <string>
#include <vector>

#include "app/game_info.h"
#include "common/ui_skin.h"

struct ImDrawList;

namespace gv {

extern const app::WindowStyle kToolWindows;  // GameInfo::windows

std::wstring TimeLeftText(int64_t seconds);  // About 3 minutes left
// as MessageBoxW, for MB_OK and MB_YESNO; from any thread
int ToolMessage(void* owner, const wchar_t* text, uint32_t flags);
// with the flags: answered YES, the question stays on screen until the next of these windows stands in its place, for
// one that follows at once
constexpr uint32_t kToolStay = 0x80000000u;
// work on a thread of its own behind a progress window that shows view(), until it is done; close is the window's close
// button, for a question
void RunToolJob(const std::function<app::ProgressView()>& view, const std::function<void()>& work,
                const std::function<void(void* window)>& close);

// ---- the drawing (tool_panel.cpp), the quick menu's questions too ----

// what a panel holds, in the panel's own words; UTF-8
struct ToolPanel {
    std::string heading;             // over the step
    std::string status, left, right;  // the step over the bar, the share and the time left under it
    float fraction = 0;              // the bar and the needle
    bool bar = true;                 // false for a question: `text` and the buttons alone
    std::string text;                // its first sentence larger, as a heading
    float letters = 1;               // the text's size, 1 as the windows have it
    std::vector<std::string> buttons;  // at the right under the pipe
    int lit = 0;                       // the button lit
    std::string tick_text;             // a box to tick at the left of the buttons, none when empty
    bool ticked = false;
    int stage = 0;  // the current in the bar jumps when it changes
};
// where things are on a plate, u the size everything is drawn by (the quick menu's hundredth)
struct ToolPlaces {
    skin::Box bar, tick, close, minimise;
    std::vector<skin::Box> buttons;
};
ToolPlaces ToolLayout(const ToolPanel& p, const skin::Box& plate, float u);
// every window's size, in u: the plate, and room for what stands out of it and its shadow. They follow one another, and a
// box that changed size at each button would be a distraction
constexpr float kToolMargin = 4.0f;
constexpr float kToolWidth = skin::kPanelWide + kToolMargin * 2, kToolHeight = skin::kPanelHigh + kToolMargin * 2;
// the quick menu's questions are the same, at this share of its u
constexpr float kQuestionSize = 0.84f;
// `still` gets what stays the same from frame to frame (the plate, the pipe, the gauge, the text), `live` the rest
void DrawToolStill(ImDrawList* still, const ToolPanel& p, const skin::Box& plate, float u);
void DrawToolLive(ImDrawList* live, const ToolPanel& p, const skin::Box& plate, float u);

}  // namespace gv
