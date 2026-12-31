#pragma once
// The port's updater: asks GitHub for the newest full release (a pre-release or a draft is never offered), asks the
// player, then downloads its zip, checks it against the SHA-256 GitHub gives for it, and puts its files in place of
// this version's. Nothing is contacted before the player says yes to checking, on the first start or in the quick
// menu's UPDATES page.
//
// The version is version.txt beside the exe, which release.bat writes into the zip. A build of the repository has none,
// so it neither asks nor offers: a release would overwrite what was just built.
#include <cstdint>
#include <string>

namespace gv {

extern uint32_t g_check_updates;  // settings file check_updates: 0 not asked yet, 1 at each start, 2 never

// GameInfo::init, before the game's files are looked for. Finishes or takes back an update that was cut short, then on
// a plain start of a release asks the first start's question, or checks and offers what it finds. Installing one
// starts the new version and does not return; --update on the command line goes straight to that
void UpdateAtStart();

// ---- the quick menu's UPDATES page; from any thread ----
std::string ThisVersion();
std::string UpdateState();   // of a check: START, CHECKING, UP TO DATE ...
void CheckForUpdate();       // on a thread of its own
bool UpdateAvailable();      // a check found a newer version, and this copy can be updated
std::string NewVersion();
void InstallUpdate();        // closes the game and starts it again with --update

// ---- parts, here for tests ----
int CompareVersions(const std::string& a, const std::string& b);  // v1.0.1 > 1.0.0 > 1.0.0-beta2 > 1.0.0-beta
struct Release {
    std::string version;  // the tag without its v
    std::string url, sha256;
    uint32_t bytes = 0;
};
bool ReadRelease(const std::string& json, Release& out);  // GitHub's answer; false when it has no download this can use

}  // namespace gv
