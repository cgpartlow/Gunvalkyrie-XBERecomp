// Native Linux build: dialogs_linux.h
#include "platform/linux/dialogs_linux.h"

#include <windows.h>

#include <atomic>

#include "app/app.h"
#include "app/game_info.h"
#include "core/log.h"
#include "platform/linux/linux_host.h"

namespace linuxhost {

int AskForGame(const std::string& text) {
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDCANCEL, "Exit"},
        {0, IDNO, "Try Again"},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Browse..."},
    };
    std::string title = win32compat::Utf8(app::kGame.short_title);
    SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING | SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT, nullptr, title.c_str(), text.c_str(),
                           3, buttons, nullptr};
    int answer = IDCANCEL;
    if (SDL_ShowMessageBox(&box, &answer)) return answer < 0 ? IDCANCEL : answer;
    // Wayland's needs zenity or X11: the port's own box, which has two buttons
    LOGE("the question for the game's files can't be shown: %s", SDL_GetError());
    const app::WindowStyle* style = app::kGame.windows;
    if (!style || !style->message) return IDCANCEL;
    std::wstring own = std::filesystem::path(text + "\n\nChoose your game files now?").wstring();
    return style->message(nullptr, own.c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES ? IDYES : IDCANCEL;
}

std::filesystem::path BrowseForGame(const std::string& xbe) {
    struct Chosen {
        std::string path;
        std::atomic<bool> done{false};
    } chosen;
    // the xbe may be written either way on a file system that tells them apart
    const SDL_DialogFileFilter filters[] = {{"Disc image or default.xbe", "iso;xbe;ISO;XBE"}, {"All files", "*"}};
    (void)xbe;
    SDL_ShowOpenFileDialog(
        [](void* p, const char* const* files, int) {
            Chosen& c = *static_cast<Chosen*>(p);
            if (!files) LOGW("game: no file dialog: %s", SDL_GetError());
            else if (*files) c.path = *files;
            c.done = true;
        },
        &chosen, nullptr, filters, 2, nullptr, false);
    while (!chosen.done) {
        SDL_Event e;
        SDL_WaitEventTimeout(&e, 50);
    }
    return chosen.path;
}

}  // namespace linuxhost
