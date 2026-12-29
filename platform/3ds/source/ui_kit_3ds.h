#ifndef WL4_3DS_UI_KIT_3DS_H
#define WL4_3DS_UI_KIT_3DS_H

#include <citro2d.h>
#include <stdbool.h>
#include <stdint.h>

// The bottom screen's drawing kit, shared in look with the Metroid: Zero Mission and Minish Cap
// ports: a 5x7 pixel font drawn as rectangles (6 px a character at scale 1, 7 px high), the
// tappable button chrome with its press flash, the tab icons and the clock/Wi-Fi/battery widget.
// Everything draws into the current citro2d scene.

// Once a frame (the press flash and the battery poll count frames).
void UiFrameTick(void);
uint32_t UiFrame(void);

// Before drawing a screen with the kit, after C2D_Prepare (the font texture's binding).
void UiKitBeginDraw(void);
void UiText(float x, float y, float scale, const char *text, uint32_t color);
void UiTextCentered(float cx, float y, float scale, const char *text, uint32_t color);
void UiTextClipped(float x, float y, float scale, const char *text, uint32_t color, float clipY0, float clipY1);
void UiTextMaxWClipped(float x, float y, float scale, const char *text, uint32_t color, float clipY0, float clipY1,
                       float maxW);
void UiTextWrapped(float x, float y, float scale, const char *text, float maxWidth, float lineHeight, uint32_t color,
                   float clipY0, float clipY1);
void UiTextCenteredClipped(float cx, float y, float scale, const char *text, uint32_t color, float clipY0,
                           float clipY1);
// Characters, as the font draws them (UTF-8 counted once).
int UiTextLength(const char *text);

// Where the last stylus tap landed, for the press flash.
void UiNoteTap(int x, int y);
bool UiTapFlash(float x, float y, float w, float h);
// A button's frame; true while it flashes from a tap.
bool UiButtonBox(float x, float y, float w, float h, uint32_t bodyCol, uint32_t borderCol);
// A button with one centred label, shrunk to fit.
void UiButton(float x, float y, float w, float h, const char *label, uint32_t textCol, uint32_t bodyCol,
              uint32_t borderCol);

// The tab icons: 0 map, 1 status, 2 debug, 3 options, 4 save states, 5 achievements.
void UiTabIcon(int icon, float cx, float cy, uint32_t col, uint32_t bg);
// Clock, Wi-Fi and battery, right-aligned in the tab bar.
void UiSystemStatus(void);
// The battery alone, over what is drawn; UiBatteryMoves tells when its charging animation has a new
// picture (once per picture).
void UiBattery(void);
bool UiBatteryMoves(void);

#define UI_BLUE_BODY C2D_Color32(20, 70, 130, 255)
#define UI_BLUE_BORDER C2D_Color32(70, 130, 210, 255)

#endif  // WL4_3DS_UI_KIT_3DS_H
