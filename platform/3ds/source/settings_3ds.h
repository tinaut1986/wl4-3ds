#ifndef WL4_3DS_SETTINGS_3DS_H
#define WL4_3DS_SETTINGS_3DS_H

#include <stdbool.h>

// The player's options, kept in settings.cfg in the data folder (one "key=value" a line; unknown
// keys are ignored and missing ones keep their defaults, so the file survives new options).

// What the top screen does when the console cannot draw every frame (main_3ds.c's FrameSkip):
// the game itself always runs 60 steps a second.
enum Settings3dsFrameSkip {
    SETTINGS3DS_SKIP_OFF,   // every frame is drawn; a slow scene slows the game down
    SETTINGS3DS_SKIP_AUTO,  // a frame that would make the game late is not drawn
    SETTINGS3DS_SKIP_30,    // every other frame is drawn: a steady 30 fps
    SETTINGS3DS_SKIP_MODES
};

struct Settings3ds {
    bool fullView;      // the levels at 400x240, 1:1 (port/include/port/view.h)
    // With Full View, the parts of scenes that the game never drew, made with a generative AI (the
    // door opening's Wario, PLAN D20). Off: those scenes are widened with the game's own data only.
    bool aiArt;
    bool pixelPerfect;  // 240x160 screens at 1:1 instead of 1.5x
    unsigned char frameSkip;  // enum Settings3dsFrameSkip
};

// Reads settings.cfg (defaults when it is missing or unreadable) and applies it.
void Settings3dsLoad(void);
const struct Settings3ds *Settings3dsGet(void);
// Changes one option, applies it at once and writes the file.
void Settings3dsSetFullView(bool on);
void Settings3dsSetAiArt(bool on);
void Settings3dsSetPixelPerfect(bool on);
void Settings3dsSetFrameSkip(unsigned mode);

#endif  // WL4_3DS_SETTINGS_3DS_H
