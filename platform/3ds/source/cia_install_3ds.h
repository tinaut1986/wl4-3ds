#pragma once
/* Installs a CIA of this game from the SD card over the installed one, for the FTP server's
 * SITE INSTALL (ftp_server_3ds.c). From Minish Cap (cia_install_3ds.c there). */
#include <stdbool.h>

/* The CIA's title ID: cia/wl43ds.rsf's UniqueId (0x0A774) in the application range. */
#define WL4_3DS_TITLE_ID 0x0004000000A77400ull

/* `sdPath` is an SD path without "sdmc:" ("/3ds/..."). Refuses any CIA whose title ID is not
 * WL4_3DS_TITLE_ID. On failure `error` says why. */
bool CiaInstall_File(const char *sdPath, char *error, unsigned errorCap);

/* How much of the running CiaInstall_File is written, in bytes (any thread). */
void CiaInstall_Progress(unsigned long long *done, unsigned long long *total);
