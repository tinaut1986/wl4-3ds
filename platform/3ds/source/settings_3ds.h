#ifndef WL4_3DS_SETTINGS_3DS_H
#define WL4_3DS_SETTINGS_3DS_H

#include <stdbool.h>

// The player's options, kept in settings.cfg in the data folder (one "key=value" a line; unknown
// keys are ignored and missing ones keep their defaults, so the file survives new options).

struct Settings3ds {
    bool fullView;      // the levels at 400x240, 1:1 (port/include/port/view.h)
    bool pixelPerfect;  // 240x160 screens at 1:1 instead of 1.5x
};

// Reads settings.cfg (defaults when it is missing or unreadable) and applies it.
void Settings3dsLoad(void);
const struct Settings3ds *Settings3dsGet(void);
// Changes one option, applies it at once and writes the file.
void Settings3dsSetFullView(bool on);
void Settings3dsSetPixelPerfect(bool on);

#endif  // WL4_3DS_SETTINGS_3DS_H
