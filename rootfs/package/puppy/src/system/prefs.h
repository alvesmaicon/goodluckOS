#pragma once
// The launcher options in ~/.config/puppy/settings, with puppy.conf's view and tabs as the defaults.
// Outside Puppy, appctl reads loading= from the same file for its loading screen, gl-tr language= and
// sdl_controller.sh confirm=.
#include <string>
#include <vector>

struct Prefs {
    bool listView = false;
    bool showTabs = true;
    std::vector<std::string> hiddenTabs;    // left out of the tab strip; their games stay in All Games
    std::string language;                   // a code of /usr/share/goodluck/lang ("" : not chosen)
    std::string font;                       // a fonts.h key ("": not chosen)
    std::string accent;                     // an accents.h key ("": not chosen)
    std::string style;                      // a styles.h key ("": not chosen)
    bool loadingText = false;               // "Loading..." instead of the ASCII-art dog while an app starts
    bool trailerSound = false;              // the Showcase style's trailers play with their sound
    bool confirmBottom = false;             // B (bottom) confirms and A (right) goes back
    bool gpuMali = false;                   // games that can run on ARM's Mali driver do (system/gpu.h)
    std::vector<std::string> gpuMesa;       // "category\tid" of the games the player keeps on Mesa (L2 + R2)

    static Prefs load();
    void save() const;                      // keeps the lines it doesn't know
};
