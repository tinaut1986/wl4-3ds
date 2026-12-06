// Sound: the PC port's model of the GBA's sound hardware (port/src/audio.c) produces 65536 Hz
// stereo samples as the frame loop moves the display on; each frame's samples are queued on one
// NDSP channel, which plays them at that rate.
//
// NDSP needs the DSP firmware dumped to sdmc:/3ds/dspfirm.cdc (by DSP1 or Luma's "Dump DSP
// firmware"). Without it the game runs silent and the bottom screen says why.

#include <3ds.h>

#include <string.h>

#include "audio_3ds.h"
#include "os_3ds.h"
#include "port/audio.h"

#define CHANNEL 0
#define BUFFERS 6
#define BUFFER_FRAMES 2048  // a frame of the game is ~1092 sample frames; room for a late one

static ndspWaveBuf sWaveBufs[BUFFERS];
static int16_t *sSamples;  // BUFFERS * BUFFER_FRAMES stereo frames, in linear memory
static bool sReady;
static unsigned long sDropped, sQueued;

bool Audio3dsInit(void)
{
    float mix[12];
    unsigned int i;

    if (R_FAILED(ndspInit())) {
        Os3dsLog("No sound: sdmc:/3ds/dspfirm.cdc is missing (dump it with DSP1)");
        return false;
    }
    sSamples = linearAlloc(BUFFERS * BUFFER_FRAMES * 2 * sizeof(int16_t));
    if (sSamples == NULL) {
        ndspExit();
        return false;
    }
    memset(sSamples, 0, BUFFERS * BUFFER_FRAMES * 2 * sizeof(int16_t));
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(CHANNEL);
    ndspChnSetInterp(CHANNEL, NDSP_INTERP_LINEAR);
    ndspChnSetRate(CHANNEL, (float)PORT_AUDIO_RATE);
    ndspChnSetFormat(CHANNEL, NDSP_FORMAT_STEREO_PCM16);
    memset(mix, 0, sizeof(mix));
    mix[0] = mix[1] = 1.0f;
    ndspChnSetMix(CHANNEL, mix);
    memset(sWaveBufs, 0, sizeof(sWaveBufs));
    for (i = 0; i < BUFFERS; i++) {
        sWaveBufs[i].data_vaddr = sSamples + i * BUFFER_FRAMES * 2;
        sWaveBufs[i].status = NDSP_WBUF_DONE;
    }
    sReady = true;
    return true;
}

void Audio3dsFrame(void)
{
    int16_t discard[1024 * 2];
    unsigned int i;

    if (!sReady) {
        while (PortAudioTake(discard, 1024) != 0)
            ;
        return;
    }
    for (i = 0; i < BUFFERS && sWaveBufs[i].status != NDSP_WBUF_DONE && sWaveBufs[i].status != NDSP_WBUF_FREE; i++)
        ;
    if (i == BUFFERS) {
        // Every buffer is still queued: the DSP is behind. Drop this frame's sound.
        while (PortAudioTake(discard, 1024) != 0)
            ;
        sDropped++;
        return;
    }
    {
        ndspWaveBuf *buf = &sWaveBufs[i];
        int16_t *samples = (int16_t *)buf->data_vaddr;
        size_t frames = PortAudioTake(samples, BUFFER_FRAMES);
        while (PortAudioTake(discard, 1024) != 0)
            ;  // more than fits: the rest is late anyway
        if (frames == 0)
            return;
        buf->nsamples = (u32)frames;
        DSP_FlushDataCache(samples, frames * 2 * sizeof(int16_t));
        ndspChnWaveBufAdd(CHANNEL, buf);
        sQueued++;
    }
}

unsigned long Audio3dsDropped(void)
{
    return sDropped;
}

bool Audio3dsActive(void)
{
    return sReady;
}

void Audio3dsExit(void)
{
    if (!sReady)
        return;
    ndspChnReset(CHANNEL);
    ndspExit();
    linearFree(sSamples);
    sReady = false;
}
