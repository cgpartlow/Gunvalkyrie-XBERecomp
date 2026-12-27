// A real lock for the game's sound and file middleware (CRI ADX), whose own holds only on a machine with one processor.
//
// Its lock (0x140120, 0x140160) raises the calling thread to the highest priority, and nothing else: on the console,
// with one processor, no other of its threads runs until the priority goes back. Here every thread has a processor of
// its own, so all of them ran at once inside it. The layers above count instead of locking for the same reason
// (0x141920 and 0x141940: the lower lock only when the count was 0; 0x148760 and 0x148780: a count alone).
//
// What that broke: a loader thread (0x10BEB0) starts a read of a sound bank (0x13F420), which marks the file as being
// read (its +1 is 2) and then starts the stream. The library's server, on a thread of its own (0x13F740), copies the
// stream's state over the file's; between those two steps it finds the stream not started (1) and writes that. The
// loader waits only while the file's state is 2, so it goes on at once, without an error, and walks a table the
// disc has not filled yet: a crash at 0x10BF7B as a stage loads.
//
// Here the same places take one lock, which a thread may take again while it holds it. Where the library lets go of
// its priority to wait (0x1487C0, before it opens or closes a file) the lock is given up whole, and taken back to the
// same depth after (0x1487E0). The original code still runs.
//
// The library's server (0x140A80, a thread at 0x140240) holds it for a whole pass. On the console it has a priority
// above the game's own threads, so they never ran in the middle of one: a stream the game closes meanwhile is
// cleared under the server's hands otherwise (a divide by its size, 0, at 0x141AAD). For the same reason the game's
// own calls into the library (0x10BEB0, 0x10CDE0, 0x10D560 to 0x10D793: files, players, volume) hold it too: most of
// what they do is not under the library's locks, and a player closed in the middle of a pass left the server in the
// library's trap for a bad argument, which loops for ever (0x141950). None of those calls waits for the server.
//
// And a bank's read that ends in any state but finished (3) is read again, 5 times, and then taken as an empty bank:
// some sounds missing, not a crash.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gv {
bool g_adx_lock = true;  // settings.toml adx_lock: false, as before
}  // namespace gv

namespace {
std::timed_mutex g_lock;
std::atomic<bool> g_told{false};

struct Held {
    int depth = 0;      // times taken by this thread
    int let_go = 0;     // the depth given up at 0x1487C0, until 0x1487E0
    bool owned = false;  // false when the lock was not free in time
};
thread_local Held t_held;

void Take(int times) {
    if (times <= 0) return;
    if (!t_held.depth) {
        // the library's own code holds it for microseconds. Never wait for ever: a thread that ended inside it
        // would stop the game
        t_held.owned = g_lock.try_lock_for(std::chrono::seconds(2));
        if (!t_held.owned && !g_told.exchange(true)) LOGE("adx: the lock was not free after 2 s, going on without it");
    }
    t_held.depth += times;
}

void Release() {
    if (t_held.depth) {
        if (--t_held.depth == 0 && t_held.owned) {
            t_held.owned = false;
            g_lock.unlock();
        }
    } else if (t_held.let_go) {
        t_held.let_go--;  // a failed open leaves without 0x1487E0
    }
}
}  // namespace

// 0x140120, 0x141920, 0x148760: the library's three locks, at their entries; 0x140260: its server, before a pass;
// and the game's calls into it
void AdxLock(X86Context&, uint8_t*) {
    if (gv::g_adx_lock || t_held.depth) Take(1);
}

// 0x140181, 0x141948 and 0x14194D, 0x148791: their unlocks, where they leave; 0x140265: after the server's pass;
// and after the game's calls
void AdxUnlock(X86Context&, uint8_t*) { Release(); }

// 0x1487DA, the return of the library's "let go of the priority": whatever is still held
void AdxLetGo(X86Context&, uint8_t*) {
    int depth = t_held.depth;
    for (int i = 0; i < depth; i++) Release();
    t_held.let_go += depth;
}

// 0x1487E0, the priority taken back
void AdxTakeBack(X86Context&, uint8_t*) {
    int depth = t_held.let_go;
    t_held.let_go = 0;
    Take(depth);
}

// 0x10BF45, a sound bank's read has ended: eax the file's state, esi the file, [edi+0x764] the buffer. True goes back
// to the read (0x10BF16, which takes the buffer in eax)
bool AdxBankRead(X86Context& ctx, uint8_t*) {
    static thread_local int tries = 0;
    constexpr int kTries = 5;
    if (ctx.eax == 3) {
        tries = 0;
        return false;
    }
    uint32_t buffer = ::kernel::R32(ctx.edi + 0x764);
    if (!gv::g_adx_lock) {  // as before: on into whatever the buffer holds
        LOGR("adx: a sound bank's read ended in state %d, not 3 (finished), its table starts %08X", int32_t(ctx.eax),
             ::kernel::R32(buffer));
        return false;
    }
    if (tries < kTries) {
        tries++;
        LOGR("adx: a sound bank's read ended in state %d, not 3 (finished): try %d of %d", int32_t(ctx.eax), tries, kTries);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        ctx.eax = buffer;
        return true;
    }
    tries = 0;
    LOGE("adx: a sound bank could not be read, its sounds are left out");
    ::kernel::W32(buffer, 0);  // no entries
    return false;
}
