#pragma once
/* What the GPU renderer imported from zelda-tmc-3ds (port_ppu_gpu_3ds*.c) needs from its platform
 * layer, provided by gpu_compat_3ds.c. Only the parts this port has. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Minish Cap's watchdog stages; no watchdog here. */
void Platform3DS_SetStage(uint32_t stage);
/* Writes the CPU cache back for memory the GPU reads (textures, geometry). */
bool Platform3DS_CleanDataCache(const void* addr, size_t size);
/* A line for the log (Os3dsLog). */
void Platform3DS_Debug(const char* message);

/* The runtime settings Minish Cap reads from tmc3ds.ini, at their defaults. */
bool Port_Config_GpuViewportOffset(void);
int Port_Config_GpuScissorMode(void);
bool Port_Config_GpuStencil(void);
bool Port_Config_GetColorCorrection(void);
