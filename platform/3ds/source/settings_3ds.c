// The player's options (settings_3ds.h).

#include "settings_3ds.h"

#include <stdio.h>
#include <string.h>

#include "os_3ds.h"
#include "port/view.h"
#include "video_3ds.h"

#define SETTINGS_PATH WL4_3DS_DATA_DIR "settings.cfg"

static struct Settings3ds sSettings = {
    .fullView = false,
    .aiArt = false,
    .pixelPerfect = false,
    .frameSkip = SETTINGS3DS_SKIP_AUTO,
};

static void Apply(void)
{
    PortViewSetFullView(sSettings.fullView);
    PortViewSetAiArt(sSettings.aiArt);
    Video3dsSetStyle(sSettings.pixelPerfect ? VIDEO3DS_PIXEL_PERFECT : VIDEO3DS_SCALED);
}

static void Save(void)
{
    // A temporary sibling, then a rename: a power cut while writing leaves the old file.
    FILE *f = fopen(SETTINGS_PATH ".tmp", "w");

    if (f == NULL) {
        Os3dsLogQuiet("settings: cannot write %s", SETTINGS_PATH ".tmp");
        return;
    }
    fprintf(f, "full_view=%d\n", sSettings.fullView ? 1 : 0);
    fprintf(f, "ai_art=%d\n", sSettings.aiArt ? 1 : 0);
    fprintf(f, "pixel_perfect=%d\n", sSettings.pixelPerfect ? 1 : 0);
    fprintf(f, "frame_skip=%d\n", sSettings.frameSkip);
    if (fclose(f) != 0) {
        Os3dsLogQuiet("settings: the write failed");
        return;
    }
    remove(SETTINGS_PATH);
    if (rename(SETTINGS_PATH ".tmp", SETTINGS_PATH) != 0)
        Os3dsLogQuiet("settings: cannot replace %s", SETTINGS_PATH);
}

void Settings3dsLoad(void)
{
    FILE *f = fopen(SETTINGS_PATH, "r");
    char line[64];

    if (f != NULL) {
        while (fgets(line, sizeof(line), f) != NULL) {
            int value;
            if (sscanf(line, "full_view=%d", &value) == 1)
                sSettings.fullView = value != 0;
            else if (sscanf(line, "ai_art=%d", &value) == 1)
                sSettings.aiArt = value != 0;
            else if (sscanf(line, "pixel_perfect=%d", &value) == 1)
                sSettings.pixelPerfect = value != 0;
            else if (sscanf(line, "frame_skip=%d", &value) == 1 && value >= 0 && value < SETTINGS3DS_SKIP_MODES)
                sSettings.frameSkip = (unsigned char)value;
        }
        fclose(f);
    }
    Apply();
}

const struct Settings3ds *Settings3dsGet(void)
{
    return &sSettings;
}

void Settings3dsSetFullView(bool on)
{
    sSettings.fullView = on;
    Apply();
    Save();
}

void Settings3dsSetAiArt(bool on)
{
    sSettings.aiArt = on;
    Apply();
    Save();
}

void Settings3dsSetPixelPerfect(bool on)
{
    sSettings.pixelPerfect = on;
    Apply();
    Save();
}

void Settings3dsSetFrameSkip(unsigned mode)
{
    if (mode >= SETTINGS3DS_SKIP_MODES)
        return;
    sSettings.frameSkip = (unsigned char)mode;
    Save();
}
