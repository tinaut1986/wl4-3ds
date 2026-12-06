// Screenshots of the two screens as shown (screenshot_3ds.h). Minish Cap's code
// (platform_3ds.c: ReadFramebufferPixel, SaveCapturedFramebufferBmp).

#include "screenshot_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ReadFramebufferPixel(const uint8_t* pixel, GSPGPU_FramebufferFormat format,
                                 uint8_t* red, uint8_t* green, uint8_t* blue) {
    switch (format) {
        case GSP_RGB565_OES: {
            uint16_t color;
            memcpy(&color, pixel, sizeof(color));
            *red = (uint8_t)(((color >> 11) & 31u) * 255u / 31u);
            *green = (uint8_t)(((color >> 5) & 63u) * 255u / 63u);
            *blue = (uint8_t)((color & 31u) * 255u / 31u);
            break;
        }
        case GSP_BGR8_OES:
            *blue = pixel[0];
            *green = pixel[1];
            *red = pixel[2];
            break;
        case GSP_RGBA8_OES:
            *red = pixel[0];
            *green = pixel[1];
            *blue = pixel[2];
            break;
        case GSP_RGB5_A1_OES: {
            uint16_t color;
            memcpy(&color, pixel, sizeof(color));
            *red = (uint8_t)(((color >> 11) & 31u) * 255u / 31u);
            *green = (uint8_t)(((color >> 6) & 31u) * 255u / 31u);
            *blue = (uint8_t)(((color >> 1) & 31u) * 255u / 31u);
            break;
        }
        case GSP_RGBA4_OES: {
            uint16_t color;
            memcpy(&color, pixel, sizeof(color));
            *red = (uint8_t)(((color >> 12) & 15u) * 17u);
            *green = (uint8_t)(((color >> 8) & 15u) * 17u);
            *blue = (uint8_t)(((color >> 4) & 15u) * 17u);
            break;
        }
        default:
            *red = *green = *blue = 0;
            break;
    }
}

static bool SaveCapturedFramebufferBmp(const char* path, const GSPGPU_CaptureInfoEntry* capture,
                                       int width, int height) {
    if (!path || !capture || !capture->framebuf0_vaddr) return false;
    const GSPGPU_FramebufferFormat format = (GSPGPU_FramebufferFormat)(capture->format & 7u);
    const unsigned bytesPerPixel = gspGetBytesPerPixel(format);
    if (bytesPerPixel < 2 || bytesPerPixel > 4 || capture->framebuf_widthbytesize == 0) return false;

    const uint8_t* framebuffer = (const uint8_t*)capture->framebuf0_vaddr;
    GSPGPU_InvalidateDataCache(framebuffer, capture->framebuf_widthbytesize * (u32)width);

    const int rowSize = (width * 3 + 3) & ~3;
    const uint32_t fileSize = 54u + (uint32_t)rowSize * (uint32_t)height;
    /* Built in RAM and written with one fwrite: row by row, the SD card took
     * about 5 s for the two screens, with the game frozen meanwhile. */
    uint8_t* image = calloc(1, fileSize);
    if (!image) return false;
    const uint8_t header[54] = {
        'B', 'M',
        (uint8_t)fileSize, (uint8_t)(fileSize >> 8), (uint8_t)(fileSize >> 16), (uint8_t)(fileSize >> 24),
        0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0,
        (uint8_t)width, (uint8_t)(width >> 8), (uint8_t)(width >> 16), (uint8_t)(width >> 24),
        (uint8_t)height, (uint8_t)(height >> 8), (uint8_t)(height >> 16), (uint8_t)(height >> 24),
        1, 0, 24, 0,
    };
    memcpy(image, header, sizeof(header));
    for (int y = height - 1; y >= 0; --y) {
        uint8_t* row = image + 54 + (size_t)(height - 1 - y) * (size_t)rowSize;
        for (int x = 0; x < width; ++x) {
            const uint8_t* pixel = framebuffer + (size_t)x * capture->framebuf_widthbytesize +
                                   (size_t)(height - 1 - y) * bytesPerPixel;
            uint8_t red, green, blue;
            ReadFramebufferPixel(pixel, format, &red, &green, &blue);
            row[x * 3 + 0] = blue;
            row[x * 3 + 1] = green;
            row[x * 3 + 2] = red;
        }
    }
    FILE* file = fopen(path, "wb");
    bool ok = file && fwrite(image, 1, fileSize, file) == fileSize;
    if (file && fclose(file) != 0) ok = false;
    free(image);
    return ok;
}

bool Screenshot3dsSave(const char *topPath, const char *bottomPath)
{
    GSPGPU_CaptureInfo capture;
    bool topOk, bottomOk;

    memset(&capture, 0, sizeof(capture));
    if (R_FAILED(GSPGPU_ImportDisplayCaptureInfo(&capture)))
        return false;
    topOk = SaveCapturedFramebufferBmp(topPath, &capture.screencapture[GSP_SCREEN_TOP], 400, 240);
    bottomOk = SaveCapturedFramebufferBmp(bottomPath, &capture.screencapture[GSP_SCREEN_BOTTOM], 320, 240);
    return topOk && bottomOk;
}
