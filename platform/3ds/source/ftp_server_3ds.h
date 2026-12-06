#pragma once
/* A small FTP server inside the game, as in Minish Cap and MZM (adapted from Minish Cap's
 * ftp_server_3ds.c): fetch the log and screenshots, drop files on the SD card and install a new
 * build while the game keeps running. No NSA, FBI or ftpd round trip.
 *
 * Anonymous (any user and password), one client at a time, passive mode only, the whole SD card
 * as "/". Commands: USER PASS SYST FEAT TYPE MODE STRU PWD CWD CDUP PASV EPSV LIST NLST MLSD RETR
 * STOR APPE DELE MKD RMD RNFR RNTO SIZE MDTM NOOP QUIT OPTS ALLO. Enough for FileZilla, WinSCP,
 * curl and lftp.
 *
 * SITE INSTALL <path>: installs that CIA (it must be this game's title ID) over the running game
 * and restarts into the new build after 10 s. With curl:
 *   curl -T wl4-3ds.cia -Q "+ALLO <size>" -Q "-SITE INSTALL /3ds/Wario Land 4 3DS/update.cia" \
 *        "ftp://IP:5000/3ds/Wario%20Land%204%203DS/update.cia"
 * The other SITE commands are the remote control in debug_link_3ds.h.
 *
 * Its thread runs at a lower priority than the game and naps while it waits on the network, so
 * it costs nothing while idle. Built when the Makefile's FTP is 1 (the default while the port is
 * in development; see docs/PLAN.md P6.2). */
#include <stdbool.h>
#include <stdint.h>

enum { FTP_SERVER_PORT = 5000 };

bool FtpServer_Start(void);
void FtpServer_Stop(void);
bool FtpServer_Running(void);
/* "192.168.1.50:5000", or a short reason when it is not serving. */
void FtpServer_Address(char *out, unsigned cap);
/* Files sent and received since start, and whether a client is connected. */
void FtpServer_Stats(unsigned *sent, unsigned *received, bool *connected);
/* While a .cia is being received or installed, or the restart is near, the line to show on the
 * bottom screen (with its percentage); NULL otherwise. */
const char *FtpServer_Notice(char *out, unsigned cap);
/* Main thread, once a frame: true when an installed build is due to start (the 10 s are over);
 * main then leaves its loop and exits through aptSetChainloaderToSelf. */
bool FtpServer_RelaunchDue(void);
