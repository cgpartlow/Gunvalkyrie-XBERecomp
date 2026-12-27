// The game's sound and file middleware (CRI ADX: ADXF, ADXT) reports a failure as a message, such as
// "E9040817:'nsct' is negative.(ADXF_ReadNw32)", which nothing on the console shows. Its two error sinks
// (0x141000, one string; 0x141040, two strings joined) copy the message to 0x288DE0, call the error callback the
// game may set (0x27082C) and pass it on to 0x1457C0, which formats it into 0x27F400 and goes no further. The hook
// at 0x1457C0 writes the message to the log, so a crash after a failed read (the ADXF read loops wait only while a
// read is busy, and walk whatever the buffer holds when it ends in an error) says what failed.

#include <cstdint>
#include <string>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace {
std::string g_last;     // the last message logged
uint32_t g_repeats = 0;  // times it came again since
}  // namespace

// 0x1457C0, the ADX library's error print: [esp+4] the message (a format string for the arguments after it)
void AdxError(X86Context& ctx, uint8_t*) {
    uint32_t at = ::kernel::R32(ctx.esp + 4);
    std::string msg;
    for (uint32_t i = 0; at && i < 256 && mem::IsCommitted(at + i); i++) {
        char c = *static_cast<const char*>(::kernel::HostPtr(at + i));
        if (!c) break;
        msg += (c >= 0x20 && c < 0x7F) ? c : '?';
    }
    // a failure retried each frame would fill the log: a repeat is counted, logged at 10, 100, 1000 ...
    if (msg == g_last) {
        uint32_t n = ++g_repeats;
        while (n % 10 == 0) n /= 10;
        if (n == 1) LOGR("adx: (the same again, %u times)", g_repeats);
        return;
    }
    g_last = msg;
    g_repeats = 0;
    LOGR("adx: %s", msg.c_str());
}
