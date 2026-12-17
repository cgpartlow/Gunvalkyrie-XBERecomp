// Hooks for Gunvalkyrie (default.xbe, XDK 4134). A strong definition replaces the recompiled function at that
// address, for example:
//
// #include "xdk/hle.h"
//
// X86_EXTERN_FUNC(__imp__sub_00012345);
// X86_FUNC(sub_00012345) {
//     __imp__sub_00012345(ctx, base);  // the original
// }
//
// Instruction hooks are listed as [[hook]] in config/game.toml and defined here as
//   bool Name(X86Context& ctx, uint8_t* base)   (with on_true / on_false)
//   void Name(X86Context& ctx, uint8_t* base)   (without)
//
// None yet. The game's DirectInput setup (0x16210) failing when a controller is already connected at boot is handled
// in the runtime: controllers show up a second after XInitDevices, as on the console (sdk/runtime/xdk/xapi.cpp).
