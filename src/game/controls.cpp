// CONTROLS > MODERN CONTROLS: the right stick moves the view and the gun sight like a modern game's camera, from the
// pad the game reads.
//
// On the console the right stick's position is the view's and the sight's (half way up looks half way up, checked in
// the headless harness), and they spring back to the middle when it is let go. With modern controls the right stick
// moves a held position instead, which the game gets as the right stick: the view and sight stay where they were
// left, up and down and to the sides. The left stick strafes (LEFT STICK: STRAFE, below) or is the console's (TURN).
// - The stick is read as one direction and one push, not two axes: a dead zone round the middle (not a cross), and
//   the push's curve on its length alone, so the held position moves in the stick's own direction at any angle. A
//   circle drawn with the stick is a circle on screen, and no axis catches as the other crosses the middle.
// - The held position moves at LOOK SENSITIVITY times kRate full ranges a second at full tilt, in the game's frames
//   (a 60th of a second each), however often the game polls in a frame.
// - The game has its own dead zone on each axis of each stick (kGameDeadZone: measured in the harness, the view
//   still at 0.22 of either axis's travel and moving at 0.234, and a diagonal of 0.2 each still, so per axis). A
//   held position inside it did nothing, so the view stopped and then jumped as the held position crossed the
//   middle of an axis: what the game gets starts at the dead zone's edge (ToGame), so every held position moves it.
// - Held at the left or right edge and pushed on outward, the character turns, as the left stick across turns it
//   (its own push added to the left stick's), easing in over the last kEdge of the travel. Not while the left stick
//   is clicked: the boost moves (a dash, a side or back step) go the way the left stick points, as on the console.
// - INVERT RIGHT STICK Y has turned the stick's up and down over before it gets here.
// - The right stick's click (a quick turn) gives the game the stick as it is while held; the held position is kept.
// LEFT STICK: STRAFE (with modern controls): the left stick moves the character the way it points from the view, any
// way at the same speed, and turning is the right stick's (at the edge, as above). The game has no strafe: its walk
// (state handler 0x5C8A0) sets the velocity along the facing from the stick's push, and its back step (0x5CC60) the
// other way, slower and in hops. So the game gets the push's length on the stick's up and down (down, the back step,
// when the stick points more back than across, with some hysteresis) and the right stick's turn across, and
// StrafeMove (a hook where the player's state handlers return, 0x5849A) puts the velocity the stick's way: at the
// walk's speed as it set it, or for the back step (its animation kept) at the walk's for the stick (WalkSpeed),
// steady. The view's
// way is the camera's forward (kCamera), which is the facing turned by up to 40 degrees with the right stick. The
// velocity follows the stick smoothly (kSmooth, in the view's frame so turning does not drag it): a change of
// direction slows through the middle and speeds up again, and the walk starts from whatever the character was doing
// (a dash carries on into it). StrafeBefore (where the state machine starts, 0x5846E) gives the walk back the speed
// it set the frame before, as it works its speed up from the velocity's. Let go, the stick at rest, the game is kept
// walking (with no stick, at a run, it stops sharply) while the velocity slows to a stop, until it nearly has or for
// kRestFrames: a stick swept or flicked through the middle carries on smoothly. With the left stick clicked (the
// boost moves) the game gets the left stick as it is.
// Clicking the left stick (the boost moves) turns the character to the view at once, with modern controls on: the
// facing is the yaw at the body's +0x44 (an angle in 65536ths of a turn; x its sine, z its cosine; +0x54 is the same
// less the stage's starting yaw), and StrafeBefore sets it, and the facing made from it, to the camera's forward the
// frame the click comes, the held position's across set to the middle so the view stays where it is. A dash, a side
// step or a back step then goes ahead, across or back from where the sight is, as the left stick points.
// The dashes ahead (0x5C0D0) and back (0x5C220) go along the view rather than the facing, with modern controls on:
// StrafeMove turns their velocity, which they set along the facing each frame, by the view's angle off the facing
// (only when it is still along the facing, so it is never turned twice). What follows a dash slows the velocity it
// left, and when that is the walk (it slows along the facing with the stick let go) StrafeMove keeps it going the way
// it went, so the rest of the move goes that way too; so does a strafe's when the stick is let go.
// Only in play (a HUD part drew in the last 3 frames, and the in-game menu did not): menus, cutscenes and the in-game
// menu get the pad as it is, and after a while out of play the held position starts again from the middle.
// Walking ahead with modern controls, the character turns to where the view looks (FaceAhead): the held position
// across comes back to the middle as the facing turns by as much, so the view stays where it is.
//
// The keyboard and mouse (common/pc_controls.h) play with modern controls' ways whatever CONTROLS says, while they
// were used last (g_mouse_aim): the keys moving the left stick strafe, or with A AND D: TURN (g_keys_strafe off) play
// it as the console does, A and D turning. The mouse looks like a PC shooter's:
// - Across it turns the character at once (StrafeBefore turns the yaw and the view's yaw with it, TurnBy), by MOUSE
//   SENSITIVITY times 0.005 degrees a count of its movement.
// - Up and down it moves the held position up and down at once (ModernPad), INVERT MOUSE Y turning it over.
// - The game's chase camera swings round after where the player looks over a third of a second, and its sight moves
//   after the view: while the mouse looks the camera is put there at once (CameraSet) and the sight with it
//   (CameraTurn), so the view follows the mouse without a lag.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "core/input.h"
#include "core/log.h"
#include "xdk/hle.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gv {

extern bool g_modern_controls;        // quick_settings.cpp: CONTROLS > MODERN CONTROLS
extern uint32_t g_look_sensitivity;  // quick_settings.cpp: CONTROLS > LOOK SENSITIVITY, percent
extern bool g_left_strafe;            // quick_settings.cpp: CONTROLS > LEFT STICK, STRAFE or TURN
extern bool g_keys_strafe;            // quick_settings.cpp: CONTROLS > A AND D, STRAFE or TURN
long GameFrame();                     // hud.cpp
long FramesSinceHud();
long FramesSinceMenu();

uint32_t g_mouse_sensitivity = 10;  // settings file: mouse_sensitivity, 1 to 40, 0.005 degrees a count each
bool g_invert_mouse_y = false;      // settings file: invert_mouse_y
std::atomic<bool> g_mouse_aim{false};  // pc_controls.cpp: the keyboard and mouse are being played with

namespace {
std::mutex g_mouse_lock;
float g_mouse_dx = 0, g_mouse_dy = 0;  // counts not yet taken, right and down
}  // namespace

// pc_controls.cpp, from the window's raw mouse input
void AddMouseLook(float dx, float dy) {
    std::lock_guard<std::mutex> l(g_mouse_lock);
    g_mouse_dx += dx;
    g_mouse_dy += dy;
}
// the degrees the mouse turned the view across (right positive) or up and down (down positive) since last taken
float TakeMouse(bool across) {
    std::lock_guard<std::mutex> l(g_mouse_lock);
    float& d = across ? g_mouse_dx : g_mouse_dy;
    float deg = d * 0.005f * float(std::clamp<uint32_t>(g_mouse_sensitivity, 1, 40));
    d = 0;
    return deg;
}
bool Attract();  // logos.cpp: the attract mode, whose demos play recorded keys
// modern controls' ways, which the keyboard and mouse always play with; never in the attract mode's demos, which
// play the console's controls from their recorded keys (with modern controls they went off their paths)
bool Modern() { return (g_modern_controls || g_mouse_aim) && !Attract(); }
bool LeftStrafe() { return g_mouse_aim ? g_keys_strafe : g_left_strafe; }
// in play: a HUD part drew in the last 3 frames, and the in-game menu did not; not the attract mode's demos (the
// mouse is not taken for them)
bool InPlay() { return FramesSinceHud() <= 3 && FramesSinceMenu() > 3 && !Attract(); }

namespace {

constexpr uint16_t kLeftThumb = 0x40, kRightThumb = 0x80;  // input::Pad::buttons
constexpr float kDeadZone = 0.2f;       // of the stick's travel, round the middle
constexpr float kCurve = 1.5f;          // the push past the dead zone, to this power: fine aim near the middle
constexpr float kRate = 1.5f;           // full ranges a second at full tilt, sensitivity 100%
constexpr float kGameDeadZone = 0.23f;  // the game's own, per axis, of the stick's travel
constexpr float kEdge = 0.2f;           // of the held position's travel to either side, where turning eases in
constexpr float kTurn = 1.0f;           // the turn at the edge at full outward tilt, as the left stick across
constexpr float kMouseUp = 1.0f;        // the held position up and down for the mouse moved down

constexpr float kMoveDeadZone = 0.2f;  // the left stick's, round the middle, when it strafes

// The game's view off the facing for the right stick across, in 65536ths of a turn (the body's +0x94, measured in the
// harness): 0.31806 a step of the stick past 7676 (its dead zone), at most 7281 (40 degrees). Through ToGame that is
// 8024.8 a unit of the held position less 44.5, so the held position for a turn is its inverse
constexpr float kViewPerHeld = 8024.8f, kViewDeadZone = 44.5f, kViewMost = 7281.0f;
// and up and down (+0x90, from -500 at rest): 16368 a unit of the held position, at most 14563 (80 degrees) either way
constexpr float kPitchDegrees = 16368.0f * 360.0f / 65536.0f;  // degrees a unit of the held position

// the left stick's direction for StrafeMove, in the view's frame: x to its right, y ahead
struct Strafe {
    float x = 0, y = 1;
    float push = 0;    // how far the stick is pushed, 0 to 1 past the dead zone
    int port = -1;     // the pad it came from, -1 none
    long frame = -1;   // the game frame it was read in
};
Strafe g_strafe;
// the strafe's speed as StrafeMove last set it, and per pad when its left stick came to rest and its last push
float g_strafe_speed = 0;
struct Rest {
    long since = -1;  // the game frame the stick came into the dead zone, -1 pushed
    float push = 0;   // the push before, as the game got it (less than 0 the back step)
};
bool g_back[4];  // each pad's left stick is on the back step (hysteresis)
Rest g_rest[4];
bool g_click[4];     // each pad's left stick was clicked when last read
long g_centred[4] = {-1, -1, -1, -1};  // the game frame each pad's left stick, let go, was first given centred, -1 not
constexpr long kSettleFrames = 2;       // the left stick given to the game centred, let go, before the edge turns
long g_snap = -1;    // the game frame the left stick was clicked in play, for StrafeBefore to turn the character
constexpr long kRestFrames = 30;      // the most frames the walk is kept going with the stick at rest
constexpr float kRestSpeed = 0.15f;   // and the speed down to which it is

struct Held {
    float x = 0, y = 0;  // -1 to 1 each, the right stick as the game gets it
    long frame = -1;     // the game frame it was last moved in
};
Held g_held[4];
}  // namespace
// FaceAhead's turns of the facing not yet taken off a pad's held position across, in held units: the game's thread
// adds them, ModernPad takes them off at its next read, so the stick's own pushes in between are kept (set outright,
// the held position lost every push the right stick made while walking ahead, and the view hardly turned)
std::atomic<float> g_shift[4];
// FaceAhead (below): the view turned back toward the facing by `units` (65536ths of a turn), as the facing turned
void ShiftHeldX(int port, float units) {
    if (port < 0 || port >= 4) return;
    float d = units / kViewPerHeld;
    float was = g_shift[port].load();
    while (!g_shift[port].compare_exchange_weak(was, was + d)) {}
}
// the view's yaw off the facing (65536ths of a turn) the pad's held position across is about to give the game: the
// held position as ModernPad last made it, less the turns it has not taken yet
float HeldView(int port) {
    if (port < 0 || port >= 4) return 0;
    float h = g_held[port].x, d = g_shift[port].load();
    if (h * (h - d) <= 0) return 0;  // the shift reaches the middle
    h -= d;
    return std::copysign(std::clamp(std::fabs(h) * kViewPerHeld - kViewDeadZone, 0.0f, kViewMost), h);
}
namespace {

float Axis(int16_t v) { return std::clamp(float(v) / 32767.0f, -1.0f, 1.0f); }
int16_t Raw(float v) { return int16_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)); }

// a position for the game, -1 to 1, past its dead zone: anything but the middle moves it, in proportion
float ToGame(float v) {
    if (std::fabs(v) < 1e-4f) return 0;
    return std::copysign(kGameDeadZone + std::min(std::fabs(v), 1.0f) * (1.0f - kGameDeadZone), v);
}
// and back: what the game makes of a stick, -1 to 1
float FromGame(float v) {
    float a = std::fabs(v);
    return a <= kGameDeadZone ? 0.0f : std::copysign((a - kGameDeadZone) / (1.0f - kGameDeadZone), v);
}

}  // namespace

// the left stick as the game gets it when it strafes: its push ahead or back, and the turn across
void StrafePad(int port, input::Pad& pad, float turn) {
    float sx = Axis(pad.lx), sy = Axis(pad.ly);
    float length = std::sqrt(sx * sx + sy * sy);
    pad.lx = turn != 0 ? Raw(ToGame(std::clamp(turn, -1.0f, 1.0f))) : 0;
    Rest& rest = g_rest[port];
    long frame = GameFrame();
    if (length <= kMoveDeadZone) {
        // at rest, after strafing: the game kept walking (it would go into its skid, a second sliding on whichever
        // way the stick went next) and StrafeMove slowing it to a stop, for a stick swept or flicked through the
        // middle, until it is nearly stopped or kRestFrames have gone
        if (rest.since < 0) rest.since = frame;
        // not while the right stick turns at the edge: the walk would curve round with the view (Settle)
        if (turn == 0 && g_strafe.port == port && frame - rest.since <= kRestFrames && g_strafe_speed > kRestSpeed) {
            pad.ly = Raw(ToGame(rest.push));
            g_strafe = {0, 0, 0, port, frame};
            return;
        }
        pad.ly = 0;
        if (g_strafe.port == port) g_strafe.port = -1;
        return;
    }
    rest.since = -1;
    float push = std::min((length - kMoveDeadZone) / (1.0f - kMoveDeadZone), 1.0f);
    float ux = sx / length, uy = sy / length;
    // the walk ahead, and the back step (its animation) when the stick points more back than across (on at 50
    // degrees from straight back, off at 60); StrafeMove turns the velocity the stick's way, at the walk's speed
    bool& back = g_back[port];
    back = uy < 0 && -uy > std::fabs(ux) * (back ? 0.58f : 0.84f);
    pad.ly = Raw(ToGame(back ? -push : push));
    rest.push = back ? -push : push;
    g_strafe = {ux, uy, push, port, frame};
}

// The left stick let go (rest) while the right stick turns at the edge, either way of the left stick: the turn waits
// until the game has had the stick centred for kSettleFrames. The walk (0x5C8A0) ends only when the stick comes back to
// the middle, and the turn on the stick across kept it from ever doing so: the walk carried on round in a circle (off
// ledges) instead of the turn on the spot the console gives the stick across from rest (state 8 or 9). A strafe's walk
// kept going (pad.ly set) is not let go yet
void Settle(int port, input::Pad& pad, bool rest, long frame) {
    long& centred = g_centred[port];
    if (!rest || pad.ly != 0) {
        centred = -1;
        return;
    }
    if (centred < 0) centred = frame;
    if (frame - centred < kSettleFrames) pad.lx = 0;
}

void ModernPad(int port, input::Pad& pad) {
    if (port < 0 || port >= 4) return;
    Held& h = g_held[port];
    long frame = GameFrame();
    float dt = h.frame >= 0 ? float(std::clamp(frame - h.frame, 0L, 6L)) / 60.0f : 0.0f;
    h.frame = frame;
    long since = FramesSinceHud();
    // FaceAhead's turns since the last read: the held position across back toward the middle by as much, never past it
    float shift = g_shift[port].exchange(0.0f);
    if (shift != 0) h.x = h.x * (h.x - shift) <= 0 ? 0.0f : h.x - shift;
    if (since > 300) h.x = h.y = 0;  // out of play for a while (a stage ended): from the middle again
    bool click = pad.connected && (pad.buttons & kLeftThumb);
    bool clicked = click && !g_click[port];
    g_click[port] = click;
    if (!Modern() || !pad.connected || since > 3 || FramesSinceMenu() <= 3) {
        if (g_strafe.port == port) g_strafe.port = -1;
        if (port == 0) {  // out of play: the mouse's moves are not kept for later
            TakeMouse(false);
            TakeMouse(true);
        }
        return;
    }
    // the left stick clicked (a boost move to come): the character turns to the view (StrafeBefore), so the held
    // position across goes to the middle, where the view then is
    if (clicked) {
        g_snap = frame;
        h.x = 0;
    }
    bool strafe = LeftStrafe() && !(pad.buttons & kLeftThumb);
    if (!strafe && g_strafe.port == port) g_strafe.port = -1;
    // the right stick's click: a quick turn, the stick's direction as the console reads it
    if (pad.buttons & kRightThumb) {
        if (strafe) StrafePad(port, pad, 0);
        return;
    }

    // the left stick let go, before anything changes it: inside the strafe's dead zone, or the game's on both axes
    float lx = Axis(pad.lx), ly = Axis(pad.ly);
    bool rest = strafe ? std::sqrt(lx * lx + ly * ly) <= kMoveDeadZone : FromGame(lx) == 0 && FromGame(ly) == 0;
    float sx = Axis(pad.rx), sy = Axis(pad.ry);
    float length = std::sqrt(sx * sx + sy * sy);
    float turn = 0;
    if (length > kDeadZone) {
        float push = std::pow(std::min((length - kDeadZone) / (1.0f - kDeadZone), 1.0f), kCurve);
        float sensitivity = float(std::max<uint32_t>(g_look_sensitivity, 1)) / 100.0f;
        float px = sx / length * push, py = sy / length * push;  // the push, in the stick's own direction
        float speed = kRate * sensitivity * dt;
        h.x = std::clamp(h.x + px * speed, -1.0f, 1.0f);
        h.y = std::clamp(h.y + py * speed, -1.0f, 1.0f);
        // at the left or right edge, pushed on outward: turning, eased in over the last kEdge
        if (px * h.x > 0 && !(pad.buttons & kLeftThumb)) {
            float edge = std::clamp((std::fabs(h.x) - (1.0f - kEdge)) / kEdge, 0.0f, 1.0f);
            turn = px * edge * edge * (3 - 2 * edge) * kTurn;
        }
    }
    // the mouse up and down (controller 1, the keyboard and mouse's): the held position up and down, at once
    if (port == 0) {
        float deg = TakeMouse(false);
        if (deg != 0) {
            if (g_invert_mouse_y) deg = -deg;
            h.y = std::clamp(h.y + deg / kPitchDegrees * kMouseUp, -1.0f, 1.0f);
        }
    }
    pad.rx = Raw(ToGame(h.x));
    pad.ry = Raw(ToGame(h.y));
    if (strafe) StrafePad(port, pad, turn);
    else if (turn != 0) pad.lx = Raw(ToGame(std::clamp(FromGame(Axis(pad.lx)) + turn, -1.0f, 1.0f)));
    Settle(port, pad, rest, frame);
}

}  // namespace gv

// The hooks on the player state machine (0x58460: esi the character's controller, edi its body), for the player's
// body only (the one at kPlayer; the enemies walk through the same code).
namespace {
constexpr uint32_t kPlayer = 0x263358;      // the player's body
constexpr uint32_t kCamera = 0x2AC2B8;      // the camera's forward, x y z (its matrix's third row)
constexpr uint32_t kWalk = 0x5C8A0;         // state handlers that set a velocity along the facing each frame
constexpr uint32_t kBackStep = 0x5CC60;
constexpr uint32_t kDash = 0x5C0D0;         // the boost dashes, ahead and back
constexpr uint32_t kBackDash = 0x5C220;
constexpr float kBackStepAir = -4.999f;     // the back step leaves the ground below -5 of +0x120 (0x1C2E94), the walk -15
constexpr float kWalkAir = -15.0f;          // (0x1CA04C)
constexpr float kSmooth = 0.15f;            // seconds for the strafe's velocity to go most (63%) of the way round

float F32(uint32_t va) {
    uint32_t v = kernel::R32(va);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
void W32F(uint32_t va, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    kernel::W32(va, v);
}

// the player's velocity across the ground, in the view's frame, as StrafeMove left it
struct Move {
    float x = 0, y = 0;      // to the view's right, ahead
    float speed = 0;         // what the walk or back step set, before it was smoothed
    long frame = -1;         // the game frame StrafeMove last moved it in
    float bx = 0, by = 0;    // the velocity StrafeBefore found, in the view's frame
    long last = -1000;       // the game frame of the last strafe
    bool held = false;       // +0x120 held at kBackStepAir for the back step, the body's own in air
    float air = 0;
};
Move g_move;

// the walk's speed for the controller's stick (0x5C8F7): its length L, to 1; above 0.7 (0x1CA0B8) from 0.8333 to
// 1.3333 (0x24C26C, 0x24C268) at 1, at or below it 0.8333; times the controller's +0x18
float WalkSpeed(uint32_t ctrl) {
    float x = F32(ctrl + 0x64), y = F32(ctrl + 0x68);
    float l = std::min(std::sqrt(x * x + y * y), 1.0f);
    float speed = l > 0.7f ? 0.8333333f + 0.5f * (l - 0.7f) / 0.3f : 0.8333333f;
    float times = F32(ctrl + 0x18);
    return speed * (times > 0.01f && times < 10.0f ? times : 1.0f);
}

// the player's body if edi is it, and the handler of its state (0 if none can be read)
uint32_t PlayerHandler(X86Context& ctx) {
    uint32_t body = ctx.edi;
    if (!body || body != kernel::R32(kPlayer) || !mem::IsCommitted(body + 0x230) || !mem::IsCommitted(ctx.esi + 0x80))
        return 0;
    // the body's state (+0x228) picks a 32 byte entry of the controller's handler table (+0x7C), the handler first
    uint32_t table = kernel::R32(ctx.esi + 0x7C);
    uint32_t state = kernel::R32(body + 0x228);
    if (!table || state > 255 || !mem::IsCommitted(table + state * 32)) return 0;
    return kernel::R32(table + state * 32);
}

// the facing and the view's forward across the ground, unit length; the view's is the facing's when it cannot be read
// or is far off it (not the play camera)
bool Frames(uint32_t body, float& hx, float& hz, float& cx, float& cz) {
    hx = F32(body + 0x20);
    hz = F32(body + 0x28);
    float n = std::sqrt(hx * hx + hz * hz);
    if (!(n > 1e-4f)) return false;
    hx /= n;
    hz /= n;
    cx = F32(kCamera);
    cz = F32(kCamera + 8);
    float c = std::sqrt(cx * cx + cz * cz);
    if (!(c > 0.5f) || (cx * hx + cz * hz) / c < 0.3f) {
        cx = hx;
        cz = hz;
    } else {
        cx /= c;
        cz /= c;
    }
    return true;
}
// the facing turned to the view's forward (cx, cz): the yaw (+0x44, 65536ths of a turn, x its sine and z its cosine),
// +0x54 (the yaw less the stage's starting one) by as much, and the facing made from it (+0x20, +0x28)
void TurnToView(uint32_t body, float cx, float cz) {
    constexpr double kUnits = 32768.0 / 3.14159265358979323846;
    int32_t yaw = int32_t(kernel::R32(body + 0x44));
    int32_t want = int32_t(std::lround(std::atan2(double(cx), double(cz)) * kUnits));
    int32_t turn = int16_t(uint16_t(uint32_t(want - yaw)));  // the short way round
    if (turn == 0) return;
    yaw += turn;
    kernel::W32(body + 0x44, uint32_t(yaw));
    kernel::W32(body + 0x54, kernel::R32(body + 0x54) + uint32_t(turn));
    double a = double(yaw) / kUnits;
    W32F(body + 0x20, float(std::sin(a)));
    W32F(body + 0x28, float(std::cos(a)));
}

// the facing turned by `turn` (65536ths of a turn, right positive): the yaw (+0x44), +0x54 (the yaw less the stage's
// starting one) and the facing made from it; with `view`, the view's yaw (+0x84) and +0x94 (it less the starting yaw)
// too, so the view turns with it
void TurnBy(uint32_t body, int32_t turn, bool view) {
    if (turn == 0) return;
    constexpr double kUnits = 32768.0 / 3.14159265358979323846;
    int32_t yaw = int32_t(kernel::R32(body + 0x44)) + turn;
    kernel::W32(body + 0x44, uint32_t(yaw));
    kernel::W32(body + 0x54, kernel::R32(body + 0x54) + uint32_t(turn));
    if (view) {
        kernel::W32(body + 0x84, kernel::R32(body + 0x84) + uint32_t(turn));
        kernel::W32(body + 0x94, kernel::R32(body + 0x94) + uint32_t(turn));
    }
    double a = double(yaw) / kUnits;
    W32F(body + 0x20, float(std::sin(a)));
    W32F(body + 0x28, float(std::cos(a)));
}

constexpr float kUnitsPerDegree = 65536.0f / 360.0f;

// the player's camera (the object at 0x269E4's edi, its body at +8), CameraTurn keeps it: its +0x4FC is the right
// stick across as the game has read it, -1 to 1, which turns the view's yaw (+0x84) off the facing by 7281 (40
// degrees) at 1 each frame (0x1E4D0)
uint32_t g_camera = 0;
constexpr float kViewMostUnits = 7281.0f;  // kViewMost

// Walking ahead, the character turns to where the view looks (with modern controls): the view's yaw is the facing's
// turned by the right stick's held position across, and the facing turns toward it while the held position comes
// back by as much (ShiftHeldX), so the view stays where it is; the right stick's own pushes go on turning the view
// meanwhile. A little each frame, more the further off it is and the harder the left stick is pushed: 40 degrees in
// about half a second. The game has the stick a frame or two late, so until it has caught up, the stick as it has it
// (the controller's +0x6C, and the camera's +0x4FC from it) is put where the held position now is each frame (its
// pushes included, HeldView), with the view's yaw from it (HoldStick)
struct Face {
    int port = -1;    // the pad walking ahead
    long until = -1;  // the last game frame the stick is put there
};
Face g_face;

void HoldStick(uint32_t body, uint32_t ctrl) {
    uint32_t cam = g_camera;
    if (gv::GameFrame() > g_face.until || !cam || !mem::IsCommitted(cam + 0x504) || kernel::R32(cam + 8) != body)
        return;
    float view = gv::HeldView(g_face.port);
    W32F(cam + 0x4FC, view / kViewMostUnits);
    if (mem::IsCommitted(ctrl + 0x70)) W32F(ctrl + 0x6C, view / kViewMostUnits);
    int32_t units = int32_t(std::lround(view));
    kernel::W32(body + 0x84, kernel::R32(body + 0x44) + uint32_t(units));
    kernel::W32(body + 0x94, kernel::R32(body + 0x54) + uint32_t(units));
}

void FaceAhead(uint32_t body, uint32_t ctrl, uint32_t handler) {
    const gv::Strafe& s = gv::g_strafe;
    if (handler != kWalk || s.port < 0 || gv::GameFrame() - s.frame > 2) return;
    if (s.y < 0.866f || s.push < 0.25f) return;  // ahead, within 30 degrees, and pushed a quarter of the way
    uint32_t cam = g_camera;
    if (!cam || !mem::IsCommitted(cam + 0x504) || kernel::R32(cam + 8) != body || kernel::R32(cam + 0x570)) return;
    // the view off the facing as the held position now has it, the right stick's latest pushes in it
    float off = gv::HeldView(s.port), a = std::fabs(off);
    if (!(a >= 1.0f && a <= kViewMostUnits + 1.0f)) return;
    float step = std::min(a, s.push * (90.0f + 0.06f * a));
    int32_t turn = int32_t(std::lround(std::copysign(step, off)));
    TurnBy(body, turn, false);
    gv::ShiftHeldX(s.port, float(turn));
    g_face = {s.port, gv::GameFrame() + 4};
}
}  // namespace

// at 0xC3090, the renderer's camera set from an eye and a point just ahead of it (the first two arguments), by the
// chase camera, which swings round after where the player looks (the body's +0x60, at once) over a third of a second.
// While the mouse looks, the camera is swung there at once: round the point on its line of sight nearest the player's
// head (the body's +0xE0), at the same distance, so the player stays where it was on screen. Only for the chase
// camera: its eye near the head
void CameraSet(X86Context& ctx, uint8_t*) {
    if (!gv::g_mouse_aim || gv::FramesSinceHud() > 3 || gv::Attract()) return;
    uint32_t body = kernel::R32(kPlayer);
    if (!body || !mem::IsCommitted(body + 0xEC)) return;
    uint32_t eye = kernel::R32(ctx.esp + 4), at = kernel::R32(ctx.esp + 8);
    if (!eye || !at || !mem::IsCommitted(eye + 12) || !mem::IsCommitted(at + 12)) return;
    float e[3], f[3], g[3], h[3];
    float fl = 0, gl = 0;
    for (uint32_t i = 0; i < 3; i++) {
        e[i] = F32(eye + i * 4);
        f[i] = F32(at + i * 4) - e[i];
        g[i] = F32(body + 0x60 + i * 4);
        h[i] = F32(body + 0xE0 + i * 4) - e[i];
        fl += f[i] * f[i];
        gl += g[i] * g[i];
    }
    fl = std::sqrt(fl);
    gl = std::sqrt(gl);
    if (!(fl > 1e-3f && fl < 1e4f) || !(gl > 0.5f && gl < 2.0f)) return;
    float along = (h[0] * f[0] + h[1] * f[1] + h[2] * f[2]) / fl;  // to the pivot, along the line of sight
    if (!(along > 1.0f && along < 200.0f) || !(h[0] * h[0] + h[1] * h[1] + h[2] * h[2] < 200.0f * 200.0f)) return;
    for (uint32_t i = 0; i < 3; i++) {
        float pivot = e[i] + f[i] / fl * along, dir = g[i] / gl;
        float ne = pivot - dir * along;
        W32F(eye + i * 4, ne);
        W32F(at + i * 4, ne + dir * fl);
    }
}

namespace {
// the camera's step toward where it is to look, its own (+0x6DC, a share of the way each frame), kept while it is 1
float g_camera_step = -1;
bool PlayerCamera(uint32_t cam) {
    if (!cam || !mem::IsCommitted(cam + 0x6E0)) return false;
    uint32_t body = kernel::R32(cam + 8);
    return body && body == kernel::R32(kPlayer);
}
}  // namespace

// at 0x269E4, before the camera (edi, the player's body at +8) turns part of the way toward where it is to look and
// moves the sight (0x26340: the share of the way is its +0x6DC): while the mouse looks, all the way, so the view and
// the sight follow the mouse at once. CameraFollow puts the share back after
void CameraTurn(X86Context& ctx, uint8_t*) {
    if (!PlayerCamera(ctx.edi)) return;
    g_camera = ctx.edi;
    if (!gv::g_mouse_aim || gv::Attract()) return;
    g_camera_step = F32(ctx.edi + 0x6DC);
    W32F(ctx.edi + 0x6DC, 1.0f);
}
void CameraFollow(X86Context& ctx, uint8_t*) {
    if (g_camera_step < 0) return;
    if (PlayerCamera(ctx.edi)) W32F(ctx.edi + 0x6DC, g_camera_step);
    g_camera_step = -1;
}

// at 0x5846E, before the state's handlers: the player's velocity noted (in the view's frame), and for the walk and the
// back step, after a frame StrafeMove smoothed, the speed they set that frame given back
void StrafeBefore(X86Context& ctx, uint8_t*) {
    uint32_t handler = PlayerHandler(ctx);
    if (!handler) return;
    uint32_t body = ctx.edi;
    float hx, hz, cx, cz;
    if (!Frames(body, hx, hz, cx, cz)) return;
    // the left stick clicked this frame (ModernPad): turned to the view before the boost move starts
    if (gv::g_snap >= 0) {
        if (gv::Modern() && gv::GameFrame() - gv::g_snap <= 2) {
            static const bool log = std::getenv("STRAFELOG") != nullptr;
            if (log)
                LOGI("strafe: frame %ld turned to the view, facing %.3f %.3f view %.3f %.3f", gv::GameFrame(), hx, hz,
                     cx, cz);
            TurnToView(body, cx, cz);
            hx = cx;
            hz = cz;
        }
        gv::g_snap = -1;
    }
    if (gv::Modern()) {
        // the mouse across turns the character, and the view with it at once (CameraSet)
        float deg = gv::TakeMouse(true);
        if (deg != 0 && gv::g_mouse_aim) {
            TurnBy(body, int32_t(std::lround(deg * kUnitsPerDegree)), true);
            Frames(body, hx, hz, cx, cz);
        }
        FaceAhead(body, ctx.esi, handler);
        HoldStick(body, ctx.esi);
        Frames(body, hx, hz, cx, cz);
    }
    float vx = F32(body + 0x10), vz = F32(body + 0x18);
    // the view's right is (z, -x) of its forward
    g_move.bx = vx * cz - vz * cx;
    g_move.by = vx * cx + vz * cz;
    const gv::Strafe& s = gv::g_strafe;
    // the back step at the walk's speed comes off a slope sooner than the walk would, and it takes the ground to be
    // gone at -5 of +0x120 (the walk at -15; then it is in the air, 0x5A9A0, and stops still on landing, 0x5AA40):
    // between the two it is shown -5 for its test (it only reads it), and StrafeMove puts the body's own back
    if (handler == kBackStep && s.port >= 0 && gv::GameFrame() - s.frame <= 2) {
        float air = F32(body + 0x120);
        if (air < kBackStepAir && air >= kWalkAir) {
            g_move.air = air;
            g_move.held = true;
            W32F(body + 0x120, kBackStepAir);
        }
    }
    if (handler == kWalk && gv::GameFrame() - g_move.frame <= 2 && s.port >= 0 &&
        gv::GameFrame() - s.frame <= 2) {
        float v = std::sqrt(vx * vx + vz * vz);
        if (v > 1e-4f) {
            W32F(body + 0x10, vx * g_move.speed / v);
            W32F(body + 0x18, vz * g_move.speed / v);
        }
    }
}

// at 0x5849A, after the state's handlers
void StrafeMove(X86Context& ctx, uint8_t*) {
    if (g_move.held) {  // StrafeBefore's -5 for the back step, if nothing has changed it since: the body's own back
        g_move.held = false;
        if (ctx.edi == kernel::R32(kPlayer) && F32(ctx.edi + 0x120) == kBackStepAir) W32F(ctx.edi + 0x120, g_move.air);
    }
    uint32_t handler = PlayerHandler(ctx);
    static const bool log = std::getenv("STRAFELOG") != nullptr;
    static uint32_t last = 0;
    if (log && handler != last) {
        last = handler;
        LOGI("strafe: frame %ld handler %08X", gv::GameFrame(), handler);
    }
    if (log && handler)
        LOGI("strafe: frame %ld stick %.3f %.3f v %.3f %.3f before %.3f %.3f pad %d %ld %.2f %.2f", gv::GameFrame(),
             F32(ctx.esi + 0x64), F32(ctx.esi + 0x68), F32(ctx.edi + 0x10), F32(ctx.edi + 0x18), g_move.bx, g_move.by,
             gv::g_strafe.port, gv::g_strafe.frame, gv::g_strafe.x, gv::g_strafe.y);
    if (log && handler) LOGI("strafe: push %.3f move %.3f %.3f walk %.3f times %.3f", gv::g_strafe.push, g_move.x, g_move.y, WalkSpeed(ctx.esi), F32(ctx.esi + 0x18));
    if (!handler || !gv::Modern()) return;
    uint32_t body = ctx.edi;
    float hx, hz, cx, cz;
    if (!Frames(body, hx, hz, cx, cz)) return;
    float vx = F32(body + 0x10), vz = F32(body + 0x18);
    long frame = gv::GameFrame();

    // a dash ahead or back: from along the facing to along the view
    if (handler == kDash || handler == kBackDash) {
        float ahead = vx * hx + vz * hz, across = vx * hz - vz * hx;  // the facing's right is (z, -x)
        float turned = cx * hx + cz * hz;
        if (std::fabs(across) <= 0.02f * std::fabs(ahead) && turned < 0.99985f) {  // along the facing, and the view a degree off it
            W32F(body + 0x10, ahead * cx + across * cz);
            W32F(body + 0x18, ahead * cz - across * cx);
        }
        g_move.frame = -1;
        return;
    }

    float speed = std::sqrt(vx * vx + vz * vz);
    if (!std::isfinite(speed)) return;
    const gv::Strafe& s = gv::g_strafe;
    bool strafing = s.port >= 0 && frame - s.frame <= 2;
    if (!strafing || (handler != kWalk && handler != kBackStep)) {
        g_move.frame = -1;
        gv::g_strafe_speed = 0;
        // the walk slowing down, with the stick let go (the controller's stick, +0x64 and +0x68, at rest) or just after
        // a strafe (the game has the last push a frame longer), sets its velocity along the facing, from the speed it
        // keeps (+0x248), which a strafe slowed to a stop or a dash has left behind. It keeps going the way it went,
        // and no faster: after a strafe slowing on as the strafe did, after a dash as the walk slows
        bool after = frame - g_move.last <= gv::kRestFrames + 10;
        bool rest = std::fabs(F32(ctx.esi + 0x64)) < 1e-3f && std::fabs(F32(ctx.esi + 0x68)) < 1e-3f;
        if ((handler == kWalk || handler == kBackStep) && speed > 1e-4f && (rest || frame - g_move.last <= 3)) {
            float b = std::sqrt(g_move.bx * g_move.bx + g_move.by * g_move.by);
            if (b > 1e-3f) {
                float v = std::min(speed, after ? b * std::exp(-1.0f / 60.0f / kSmooth) : b);
                float x = g_move.bx / b * v, y = g_move.by / b * v;
                W32F(body + 0x10, x * cz + y * cx);
                W32F(body + 0x18, -x * cx + y * cz);
            }
        }
        return;
    }
    // where the stick says, at the speed the game set, and the velocity there smoothly from where it was
    // the back step goes in hops (0.83 for some 20 frames, then still for 20): its animation, at the walk's speed for
    // the push, steady
    float target = handler == kBackStep ? WalkSpeed(ctx.esi) : speed;
    float tx = s.x * target, ty = s.y * target;
    if (frame - g_move.frame > 2) {  // starting: from the velocity before the handlers
        g_move.x = g_move.bx;
        g_move.y = g_move.by;
    }
    if (frame != g_move.frame) {
        float a = 1.0f - std::exp(-float(std::clamp(frame - g_move.frame, 1L, 6L)) / 60.0f / kSmooth);
        g_move.x += (tx - g_move.x) * a;
        g_move.y += (ty - g_move.y) * a;
    }
    g_move.speed = speed;
    g_move.frame = frame;
    g_move.last = frame;
    gv::g_strafe_speed = std::sqrt(g_move.x * g_move.x + g_move.y * g_move.y);
    W32F(body + 0x10, g_move.x * cz + g_move.y * cx);
    W32F(body + 0x18, -g_move.x * cx + g_move.y * cz);
}
