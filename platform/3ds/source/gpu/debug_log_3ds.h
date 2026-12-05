#pragma once
/* Minish Cap's debug log, routed to this port's log (gpu_compat_3ds.c). */
void DebugLog_Printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
