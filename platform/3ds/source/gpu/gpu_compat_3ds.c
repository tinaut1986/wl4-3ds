/* The platform services the GPU renderer imported from zelda-tmc-3ds expects (platform_3ds.h,
 * stereo_3ds.h, zone_depth_3ds.h, debug_log_3ds.h), for this port: no stereo 3D yet, no zone
 * depth fixes (those are Minish Cap's per-room tables), the default renderer settings. */
#include <3ds.h>

#include <stdarg.h>
#include <stdio.h>

#include "../os_3ds.h"
#include "debug_log_3ds.h"
#include "platform_3ds.h"
#include "port_ppu_gpu_3ds.h"
#include "stereo_3ds.h"
#include "zone_depth_3ds.h"

void Platform3DS_SetStage(uint32_t stage)
{
    (void)stage;
}

bool Platform3DS_CleanDataCache(const void* addr, size_t size)
{
    return R_SUCCEEDED(GSPGPU_FlushDataCache(addr, size));
}

void Platform3DS_Debug(const char* message)
{
    Os3dsLog("%s", message);
}

void DebugLog_Printf(const char* fmt, ...)
{
    char line[256];
    va_list args;

    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    Os3dsLog("%s", line);
}

bool Port_Config_GpuViewportOffset(void) { return true; }
int Port_Config_GpuScissorMode(void) { return 1; }
bool Port_Config_GpuStencil(void) { return true; }
bool Port_Config_GetColorCorrection(void) { return false; }

const char* Port_PPU_3DS_LastDumpPrefix(void) { return WL4_3DS_DATA_DIR "dump"; }

/* Stereo 3D: off for now (P6). */
void Stereo3DS_BeginFrame(void) {}
bool Stereo3DS_Active(void) { return false; }
bool Stereo3DS_HasDepth(void) { return false; }
bool Stereo3DS_WorldScene(void) { return false; }
float Stereo3DS_LayerShift(unsigned layer, unsigned priority, Stereo3DSEye eye)
{
    (void)layer; (void)priority; (void)eye;
    return 0.0f;
}
float Stereo3DS_SpriteShift(unsigned depthQuarters, Stereo3DSEye eye)
{
    (void)depthQuarters; (void)eye;
    return 0.0f;
}
bool Stereo3DS_ObjWindowFollows(unsigned* layer, unsigned* priority)
{
    (void)layer; (void)priority;
    return false;
}
int Stereo3DS_LayerDepth(unsigned layer, unsigned priority)
{
    (void)layer; (void)priority;
    return 0;
}
bool Stereo3DS_LayerSeeThrough(unsigned layer, unsigned priority)
{
    (void)layer; (void)priority;
    return false;
}
void Stereo3DS_SetForce(bool on) { (void)on; }
bool Stereo3DS_Forced(void) { return false; }

/* Zone depth fixes: Minish Cap's per-room tables; none here. */
void ZoneDepth3DS_BeginFrame(bool world) { (void)world; }
unsigned ZoneDepth3DS_Zones(const ZoneDepth3DSZone** zones)
{
    *zones = NULL;
    return 0;
}
