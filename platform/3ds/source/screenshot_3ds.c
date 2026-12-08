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
                                       int width, int height, bool rightEye) {
    const void* source = capture ? (rightEye ? capture->framebuf1_vaddr : capture->framebuf0_vaddr) : NULL;
    if (!path || !source) return false;
    const GSPGPU_FramebufferFormat format = (GSPGPU_FramebufferFormat)(capture->format & 7u);
    const unsigned bytesPerPixel = gspGetBytesPerPixel(format);
    if (bytesPerPixel < 2 || bytesPerPixel > 4 || capture->framebuf_widthbytesize == 0) return false;

    const uint8_t* framebuffer = (const uint8_t*)source;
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
    topOk = SaveCapturedFramebufferBmp(topPath, &capture.screencapture[GSP_SCREEN_TOP], 400, 240, false);
    bottomOk = SaveCapturedFramebufferBmp(bottomPath, &capture.screencapture[GSP_SCREEN_BOTTOM], 320, 240, false);
    // In 3D the right eye too, beside the top one as <top>-right.bmp (stereo_3ds.c).
    if (topOk && gfxIs3D()) {
        char rightPath[256];
        const size_t length = strlen(topPath);
        if (length > 4 && length + 7 < sizeof(rightPath)) {
            memcpy(rightPath, topPath, length - 4);
            strcpy(rightPath + length - 4, "-right.bmp");
            SaveCapturedFramebufferBmp(rightPath, &capture.screencapture[GSP_SCREEN_TOP], 400, 240, true);
        }
    }
    return topOk && bottomOk;
}

bool Screenshot3dsTopThumb(uint16_t *out, int width, int height)
{
    GSPGPU_CaptureInfo capture;
    const GSPGPU_CaptureInfoEntry *top;
    GSPGPU_FramebufferFormat format;
    const uint8_t *framebuffer;
    unsigned bytesPerPixel;
    int stepX = 400 / width, stepY = 240 / height;

    memset(&capture, 0, sizeof(capture));
    if (R_FAILED(GSPGPU_ImportDisplayCaptureInfo(&capture)))
        return false;
    top = &capture.screencapture[GSP_SCREEN_TOP];
    format = (GSPGPU_FramebufferFormat)(top->format & 7u);
    bytesPerPixel = gspGetBytesPerPixel(format);
    if (!top->framebuf0_vaddr || bytesPerPixel < 2 || bytesPerPixel > 4 || top->framebuf_widthbytesize == 0
        || stepX < 1 || stepY < 1)
        return false;
    framebuffer = (const uint8_t *)top->framebuf0_vaddr;
    GSPGPU_InvalidateDataCache(framebuffer, top->framebuf_widthbytesize * 400u);
    // The framebuffer is the screen turned sideways: a column of the screen per line, its
    // bottom pixel first. Each picture pixel averages the block of screen pixels it covers.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned r = 0, g = 0, b = 0;
            for (int dy = 0; dy < stepY; ++dy) {
                for (int dx = 0; dx < stepX; ++dx) {
                    int sx = x * stepX + dx, sy = y * stepY + dy;
                    uint8_t red, green, blue;
                    ReadFramebufferPixel(framebuffer + (size_t)sx * top->framebuf_widthbytesize +
                                             (size_t)(239 - sy) * bytesPerPixel,
                                         format, &red, &green, &blue);
                    r += red;
                    g += green;
                    b += blue;
                }
            }
            r /= (unsigned)(stepX * stepY);
            g /= (unsigned)(stepX * stepY);
            b /= (unsigned)(stepX * stepY);
            out[y * width + x] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
        }
    }
    return true;
}
