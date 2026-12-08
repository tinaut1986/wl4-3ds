// The in-game FTP server (ftp_server_3ds.h). The protocol code is Minish Cap's
// (zelda-tmc-3ds, platform/3ds/source/ftp_server_3ds.c) as it was on 2026-12-05; its
// install-only mode, watchdog and stage tracking are left out.

#include "ftp_server_3ds.h"

#include "cia_install_3ds.h"
#include "debug_link_3ds.h"
#include "net_3ds.h"
#include "os_3ds.h"

#include <3ds.h>
#include <malloc.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum {
    FTP_PATH_MAX = 512,
    FTP_LINE_MAX = 600,
    FTP_IO_SIZE = 64 * 1024,
    FTP_NAP_MS = 10,
    FTP_SEND_CHUNK = 8 * 1024,
    FTP_DATA_ACCEPT_MS = 15000,
    FTP_IDLE_MS = 10 * 60 * 1000,
    FTP_PASV_FIRST = FTP_SERVER_PORT + 1,
    FTP_PASV_COUNT = 64,
    FTP_RELAUNCH_DELAY_MS = 10000,
};

enum {
    FTP_PHASE_IDLE,
    FTP_PHASE_RECEIVING,  // a .cia arrives: sRecvDone of sRecvTotal (ALLO's size, 0 if none)
    FTP_PHASE_INSTALLING, // CiaInstall_File runs
    FTP_PHASE_RESTARTING, // installed; the game restarts at sRelaunchAt
};

static Thread sThread;
static volatile bool sRun;
static int sListen = -1;
static volatile int sCtrl = -1;
static volatile int sData = -1;
static bool sNetHeld;
static uint32_t sIp;
static volatile unsigned sSent, sReceived;
static volatile bool sConnected;
static char sStatus[48] = "off";
static volatile int sPhase;
static volatile unsigned long long sAllo, sRecvDone, sRecvTotal;
static volatile unsigned long long sRelaunchAt; // osGetTime() the restart is due at
static unsigned sNextPasv;
static char *sIo;

typedef struct Session {
    int ctrl;
    int pasv; /* listening data socket after PASV/EPSV, -1 when none */
    char cwd[FTP_PATH_MAX];
    char rnfr[FTP_PATH_MAX];
    char in[FTP_LINE_MAX * 2];
    unsigned inUsed;
} Session;

/* ---- sockets ---- */

static void CloseSocket(int* fd) {
    if (*fd >= 0) {
        shutdown(*fd, SHUT_RDWR);
        close(*fd);
        *fd = -1;
    }
}

/* Waits until fd is readable (or writable); false on timeout, error or stop.
 * libctru sends every socket call of the process through one session with the
 * SOC service, so a blocking poll() here held up every other thread's network
 * call for its whole timeout (the updater's downloads crawled while the server
 * ran). It asks without waiting and sleeps between the asks instead. */
static bool WaitFd(int fd, short events, int timeoutMs) {
    int waited = 0;
    while (sRun) {
        struct pollfd p = { .fd = fd, .events = events, .revents = 0 };
        int r = poll(&p, 1, 0);
        if (r > 0) return (p.revents & (events | POLLHUP | POLLERR)) != 0;
        if (r < 0) return false;
        svcSleepThread((s64)FTP_NAP_MS * 1000000);
        waited += FTP_NAP_MS;
        if (timeoutMs > 0 && waited >= timeoutMs) return false;
    }
    return false;
}

static bool SendAll(int fd, const char* data, size_t n) {
    while (n > 0) {
        if (!WaitFd(fd, POLLOUT, 30000)) return false;
        /* A blocking send waits inside the SOC session until all of it is queued:
         * small pieces keep that short (see WaitFd). */
        ssize_t w = send(fd, data, n > FTP_SEND_CHUNK ? FTP_SEND_CHUNK : n, 0);
        if (w <= 0) return false;
        data += w;
        n -= (size_t)w;
    }
    return true;
}

static bool Reply(Session* s, const char* fmt, ...) {
    char line[FTP_LINE_MAX];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof(line) - 2, fmt, args);
    va_end(args);
    if (n < 0) return false;
    if (n > (int)sizeof(line) - 3) n = (int)sizeof(line) - 3;
    line[n++] = '\r';
    line[n++] = '\n';
    return SendAll(s->ctrl, line, (size_t)n);
}

/* One command line, CR/LF stripped. False when the client left or we stop. */
static bool ReadLine(Session* s, char* out, unsigned cap) {
    for (;;) {
        for (unsigned i = 0; i < s->inUsed; i++) {
            if (s->in[i] == '\n') {
                unsigned n = i;
                if (n > 0 && s->in[n - 1] == '\r') n--;
                if (n >= cap) n = cap - 1;
                memcpy(out, s->in, n);
                out[n] = 0;
                memmove(s->in, s->in + i + 1, s->inUsed - i - 1);
                s->inUsed -= i + 1;
                return true;
            }
        }
        if (s->inUsed >= sizeof(s->in) - 1) s->inUsed = 0; /* overlong line: drop it */
        if (!WaitFd(s->ctrl, POLLIN, FTP_IDLE_MS)) return false;
        ssize_t r = recv(s->ctrl, s->in + s->inUsed, sizeof(s->in) - 1 - s->inUsed, 0);
        if (r <= 0) return false;
        s->inUsed += (unsigned)r;
    }
}

/* ---- paths: "/" is the root of the SD card ---- */

static void ResolvePath(const Session* s, const char* arg, char* out, unsigned cap) {
    char joined[FTP_PATH_MAX * 2];
    if (!arg || !arg[0]) snprintf(joined, sizeof(joined), "%s", s->cwd);
    else if (arg[0] == '/') snprintf(joined, sizeof(joined), "%s", arg);
    else snprintf(joined, sizeof(joined), "%s/%s", s->cwd, arg);
    /* Normalise: drop empty and "." parts, resolve "..". */
    char parts[64][128];
    int count = 0;
    char* save = NULL;
    for (char* p = strtok_r(joined, "/", &save); p; p = strtok_r(NULL, "/", &save)) {
        if (!strcmp(p, ".")) continue;
        if (!strcmp(p, "..")) {
            if (count > 0) count--;
            continue;
        }
        if (count < 64) snprintf(parts[count++], sizeof(parts[0]), "%s", p);
    }
    unsigned n = 0;
    out[0] = 0;
    for (int i = 0; i < count && n + 1 < cap; i++) n += (unsigned)snprintf(out + n, cap - n, "/%s", parts[i]);
    if (n == 0) snprintf(out, cap, "/");
}

static void RealPath(const char* virtualPath, char* out, unsigned cap) {
    snprintf(out, cap, "sdmc:%s", virtualPath);
}

/* ---- data connection ---- */

static void ClosePasv(Session* s) {
    CloseSocket(&s->pasv);
}

static int OpenPasv(Session* s) {
    ClosePasv(s);
    for (unsigned attempt = 0; attempt < FTP_PASV_COUNT; attempt++) {
        const unsigned port = FTP_PASV_FIRST + (sNextPasv++ % FTP_PASV_COUNT);
        int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (fd < 0) return -1;
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        struct sockaddr_in addr = { 0 };
        addr.sin_family = AF_INET;
        addr.sin_port = htons((uint16_t)port);
        addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) == 0 && listen(fd, 1) == 0) {
            s->pasv = fd;
            return (int)port;
        }
        close(fd);
    }
    return -1;
}

/* Accepts the client's data connection; -1 when none came. */
static int AcceptData(Session* s) {
    if (s->pasv < 0) return -1;
    int fd = -1;
    if (WaitFd(s->pasv, POLLIN, FTP_DATA_ACCEPT_MS)) {
        struct sockaddr_in peer;
        socklen_t len = sizeof(peer);
        fd = accept(s->pasv, (struct sockaddr*)&peer, &len);
    }
    ClosePasv(s);
    sData = fd;
    return fd;
}

static void CloseData(int* fd) {
    CloseSocket(fd);
    sData = -1;
}

/* ---- commands ---- */

static void FormatListLine(char* out, unsigned cap, const char* name, const struct stat* st, bool mlsd) {
    const bool dir = S_ISDIR(st->st_mode);
    if (mlsd) {
        snprintf(out, cap, "type=%s;size=%llu; %s\r\n", dir ? "dir" : "file", (unsigned long long)st->st_size, name);
        return;
    }
    /* libctru leaves st_mtime at 0: a fixed date reads better than 1970. */
    snprintf(out, cap, "%s 1 3ds 3ds %12llu Jan  1 00:00 %s\r\n", dir ? "drwxrwxrwx" : "-rw-rw-rw-",
             (unsigned long long)st->st_size, name);
}

static void CmdList(Session* s, const char* arg, int kind /* 0 LIST, 1 NLST, 2 MLSD */) {
    /* Clients send options such as "-a" or "-la": not a path. */
    if (arg && arg[0] == '-') {
        const char* space = strchr(arg, ' ');
        arg = space ? space + 1 : "";
    }
    char vpath[FTP_PATH_MAX], rpath[FTP_PATH_MAX + 8];
    ResolvePath(s, arg, vpath, sizeof(vpath));
    RealPath(vpath, rpath, sizeof(rpath));
    DIR* dir = opendir(rpath);
    if (!dir) {
        ClosePasv(s);
        Reply(s, "550 No such directory.");
        return;
    }
    Reply(s, "150 Listing.");
    int data = AcceptData(s);
    if (data < 0) {
        closedir(dir);
        Reply(s, "425 No data connection.");
        return;
    }
    bool ok = true;
    struct dirent* e;
    while (ok && (e = readdir(dir)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char line[FTP_PATH_MAX + 96];
        if (kind == 1) {
            snprintf(line, sizeof(line), "%s\r\n", e->d_name);
        } else {
            char full[FTP_PATH_MAX * 2];
            struct stat st;
            snprintf(full, sizeof(full), "%s/%s", rpath, e->d_name);
            if (stat(full, &st) != 0) memset(&st, 0, sizeof(st));
            if (e->d_type == DT_DIR) st.st_mode = S_IFDIR;
            FormatListLine(line, sizeof(line), e->d_name, &st, kind == 2);
        }
        ok = SendAll(data, line, strlen(line));
    }
    closedir(dir);
    CloseData(&data);
    Reply(s, ok ? "226 Done." : "426 Transfer aborted.");
}

static void CmdRetr(Session* s, const char* arg) {
    char vpath[FTP_PATH_MAX], rpath[FTP_PATH_MAX + 8];
    ResolvePath(s, arg, vpath, sizeof(vpath));
    RealPath(vpath, rpath, sizeof(rpath));
    FILE* f = fopen(rpath, "rb");
    if (!f) {
        ClosePasv(s);
        Reply(s, "550 Cannot open the file.");
        return;
    }
    Reply(s, "150 Sending.");
    int data = AcceptData(s);
    if (data < 0) {
        fclose(f);
        Reply(s, "425 No data connection.");
        return;
    }
    bool ok = true;
    size_t n;
    while (ok && (n = fread(sIo, 1, FTP_IO_SIZE, f)) > 0) ok = SendAll(data, sIo, n);
    fclose(f);
    CloseData(&data);
    if (ok) sSent++;
    Reply(s, ok ? "226 Done." : "426 Transfer aborted.");
}

static void CmdStor(Session* s, const char* arg, bool append) {
    char vpath[FTP_PATH_MAX], rpath[FTP_PATH_MAX + 8];
    ResolvePath(s, arg, vpath, sizeof(vpath));
    RealPath(vpath, rpath, sizeof(rpath));
    FILE* f = fopen(rpath, append ? "ab" : "wb");
    if (!f) {
        ClosePasv(s);
        Reply(s, "553 Cannot create the file.");
        return;
    }
    const size_t len = strlen(vpath);
    const bool cia = len > 4 && strcasecmp(vpath + len - 4, ".cia") == 0;
    if (cia) {
        sRecvDone = 0, sRecvTotal = sAllo;
        sPhase = FTP_PHASE_RECEIVING;
    }
    sAllo = 0;
    Reply(s, "150 Receiving.");
    int data = AcceptData(s);
    if (data < 0) {
        fclose(f);
        if (cia) sPhase = FTP_PHASE_IDLE;
        Reply(s, "425 No data connection.");
        return;
    }
    bool ok = true;
    for (;;) {
        if (!WaitFd(data, POLLIN, 30000)) {
            ok = false;
            break;
        }
        ssize_t r = recv(data, sIo, FTP_IO_SIZE, 0);
        if (r == 0) break;
        if (r < 0 || fwrite(sIo, 1, (size_t)r, f) != (size_t)r) {
            ok = false;
            break;
        }
        sRecvDone += (unsigned long long)r;
    }
    if (fclose(f) != 0) ok = false;
    CloseData(&data);
    if (ok) sReceived++;
    if (cia) sPhase = FTP_PHASE_IDLE;
    Os3dsLogQuiet("ftp: received %s%s", vpath, ok ? "" : " (failed)");
    Reply(s, ok ? "226 Done." : "451 Transfer failed.");
}


static void CmdSite(Session *s, char *arg)
{
    char *sub = arg;
    char *path = strchr(sub, ' ');
    char vpath[FTP_PATH_MAX];

    if (path)
        *path++ = 0;
    for (char *c = sub; *c; c++)
        if (*c >= 'a' && *c <= 'z')
            *c = (char)(*c - 32);
    if (!strcmp(sub, "RESTART")) {
        // Start the game again (also from its crash screen: os_3ds.c's Fatal watches for it).
        sRelaunchAt = osGetTime() + 1000;
        sPhase = FTP_PHASE_RESTARTING;
        Reply(s, "200 The game restarts 1 s after this client disconnects (QUIT).");
        return;
    }
    if (!strcmp(sub, "INSTALL")) {
        char error[96];

        if (!path || !*path) {
            Reply(s, "501 SITE INSTALL <path to a .cia of this game>");
            return;
        }
        if (sPhase == FTP_PHASE_RESTARTING) {
            Reply(s, "450 A new build is already installed; the game restarts shortly.");
            return;
        }
        ResolvePath(s, path, vpath, sizeof(vpath));
        sPhase = FTP_PHASE_INSTALLING;
        if (CiaInstall_File(vpath, error, sizeof(error))) {
            sRelaunchAt = osGetTime() + FTP_RELAUNCH_DELAY_MS;
            sPhase = FTP_PHASE_RESTARTING;
            Reply(s, "200 Installed %s; the game restarts in %d s, once this client disconnects.", vpath,
                  FTP_RELAUNCH_DELAY_MS / 1000);
        } else {
            sPhase = FTP_PHASE_IDLE;
            Reply(s, "550 Install failed: %s", error);
        }
        return;
    }
    {
        char reply[FTP_LINE_MAX - 8];
        if (DebugLink_Command(sub, path, reply, sizeof(reply)))
            Reply(s, "%s", reply);
        else
            Reply(s, "504 Unknown SITE command.");
    }
}

static void HandleSession(int ctrl)
{
    Session *s = calloc(1, sizeof(Session));
    char line[FTP_LINE_MAX];

    if (!s)
        return;
    s->ctrl = ctrl;
    s->pasv = -1;
    /* Log in at the SD card's root, like any FTP server: clients take URL paths relative to it. */
    snprintf(s->cwd, sizeof(s->cwd), "/");
    Reply(s, "220 Wario Land 4 3DS FTP. SD card root; the game's files are in /3ds/Wario Land 4 3DS.");
    for (;;) {
        char vpath[FTP_PATH_MAX], rpath[FTP_PATH_MAX + 8];
        struct stat st;
        char *arg;

        if (!sRun || !ReadLine(s, line, sizeof(line)))
            break;
        arg = strchr(line, ' ');
        if (arg)
            *arg++ = 0;
        else
            arg = line + strlen(line);
        for (char *c = line; *c; c++)
            if (*c >= 'a' && *c <= 'z')
                *c = (char)(*c - 32);
        if (!strcmp(line, "USER"))
            Reply(s, "331 Any password.");
        else if (!strcmp(line, "PASS"))
            Reply(s, "230 Logged in.");
        else if (!strcmp(line, "SYST"))
            Reply(s, "215 UNIX Type: L8");
        else if (!strcmp(line, "FEAT"))
            Reply(s, "211-Features:\r\n SIZE\r\n MDTM\r\n MLSD\r\n EPSV\r\n PASV\r\n UTF8\r\n211 End");
        else if (!strcmp(line, "OPTS") || !strcmp(line, "TYPE") || !strcmp(line, "MODE") || !strcmp(line, "STRU")
                 || !strcmp(line, "NOOP"))
            Reply(s, "200 OK.");
        else if (!strcmp(line, "ALLO")) {
            /* The size of the next STOR: the bottom screen's percentage while a build arrives. */
            sAllo = strtoull(arg, NULL, 10);
            Reply(s, "200 OK.");
        } else if (!strcmp(line, "PWD") || !strcmp(line, "XPWD"))
            Reply(s, "257 \"%s\"", s->cwd);
        else if (!strcmp(line, "CWD") || !strcmp(line, "CDUP")) {
            DIR *d;
            ResolvePath(s, !strcmp(line, "CDUP") ? ".." : arg, vpath, sizeof(vpath));
            RealPath(vpath, rpath, sizeof(rpath));
            d = opendir(rpath);
            if (d) {
                closedir(d);
                snprintf(s->cwd, sizeof(s->cwd), "%s", vpath);
                Reply(s, "250 OK.");
            } else {
                Reply(s, "550 No such directory.");
            }
        } else if (!strcmp(line, "PASV")) {
            int port = OpenPasv(s);
            if (port < 0)
                Reply(s, "425 Cannot open a data port.");
            else
                Reply(s, "227 Entering Passive Mode (%lu,%lu,%lu,%lu,%d,%d).", (unsigned long)(sIp & 0xFF),
                      (unsigned long)((sIp >> 8) & 0xFF), (unsigned long)((sIp >> 16) & 0xFF),
                      (unsigned long)((sIp >> 24) & 0xFF), port >> 8, port & 0xFF);
        } else if (!strcmp(line, "EPSV")) {
            int port = OpenPasv(s);
            if (port < 0)
                Reply(s, "425 Cannot open a data port.");
            else
                Reply(s, "229 Entering Extended Passive Mode (|||%d|).", port);
        } else if (!strcmp(line, "LIST"))
            CmdList(s, arg, 0);
        else if (!strcmp(line, "NLST"))
            CmdList(s, arg, 1);
        else if (!strcmp(line, "MLSD"))
            CmdList(s, arg, 2);
        else if (!strcmp(line, "RETR"))
            CmdRetr(s, arg);
        else if (!strcmp(line, "STOR"))
            CmdStor(s, arg, false);
        else if (!strcmp(line, "APPE"))
            CmdStor(s, arg, true);
        else if (!strcmp(line, "SIZE") || !strcmp(line, "MDTM")) {
            ResolvePath(s, arg, vpath, sizeof(vpath));
            RealPath(vpath, rpath, sizeof(rpath));
            if (stat(rpath, &st) != 0 || S_ISDIR(st.st_mode))
                Reply(s, "550 No such file.");
            else if (line[0] == 'S')
                Reply(s, "213 %llu", (unsigned long long)st.st_size);
            else
                Reply(s, "213 20260101000000");
        } else if (!strcmp(line, "DELE") || !strcmp(line, "RMD") || !strcmp(line, "XRMD") || !strcmp(line, "MKD")
                   || !strcmp(line, "XMKD")) {
            int r;
            ResolvePath(s, arg, vpath, sizeof(vpath));
            RealPath(vpath, rpath, sizeof(rpath));
            r = line[0] == 'D' ? remove(rpath) : strstr(line, "RMD") ? rmdir(rpath) : mkdir(rpath, 0777);
            if (r != 0)
                Reply(s, "550 Failed.");
            else if (strstr(line, "MKD"))
                Reply(s, "257 \"%s\" created.", vpath);
            else
                Reply(s, "250 OK.");
        } else if (!strcmp(line, "RNFR")) {
            ResolvePath(s, arg, s->rnfr, sizeof(s->rnfr));
            Reply(s, "350 Ready for RNTO.");
        } else if (!strcmp(line, "RNTO")) {
            char from[FTP_PATH_MAX + 8];
            RealPath(s->rnfr, from, sizeof(from));
            ResolvePath(s, arg, vpath, sizeof(vpath));
            RealPath(vpath, rpath, sizeof(rpath));
            Reply(s, s->rnfr[0] && rename(from, rpath) == 0 ? "250 Renamed." : "550 Rename failed.");
            s->rnfr[0] = 0;
        } else if (!strcmp(line, "SITE")) {
            CmdSite(s, arg);
        } else if (!strcmp(line, "QUIT")) {
            Reply(s, "221 Bye.");
            break;
        } else {
            Reply(s, "502 Not implemented.");
        }
    }
    ClosePasv(s);
    free(s);
}

static void FtpMain(void *argument)
{
    (void)argument;
    while (sRun) {
        struct sockaddr_in peer;
        socklen_t len = sizeof(peer);
        int fd, ctrl;

        if (!WaitFd(sListen, POLLIN, 0))
            continue;
        fd = accept(sListen, (struct sockaddr *)&peer, &len);
        if (fd < 0)
            continue;
        sCtrl = fd;
        sConnected = true;
        Os3dsLogQuiet("ftp: client %s connected", inet_ntoa(peer.sin_addr));
        HandleSession(fd);
        sConnected = false;
        ctrl = fd;
        CloseSocket(&ctrl);
        sCtrl = -1;
        Os3dsLogQuiet("ftp: client left");
    }
}

bool FtpServer_Start(void)
{
    struct sockaddr_in addr = { 0 };
    s32 priority = 0x30;
    int yes = 1;

    if (sRun)
        return true;
    if (!Net3DS_Acquire()) {
        snprintf(sStatus, sizeof(sStatus), "no network service");
        return false;
    }
    sNetHeld = true;
    if (!Net3DS_WifiConnected()) {
        snprintf(sStatus, sizeof(sStatus), "no Wi-Fi");
        Net3DS_Release();
        sNetHeld = false;
        return false;
    }
    sIo = malloc(FTP_IO_SIZE);
    sListen = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (sListen >= 0) {
        /* Restarting the server right after stopping it must not find the port still held. */
        setsockopt(sListen, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    }
    addr.sin_family = AF_INET;
    addr.sin_port = htons(FTP_SERVER_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (!sIo || sListen < 0 || bind(sListen, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(sListen, 1) != 0) {
        snprintf(sStatus, sizeof(sStatus), "port %d busy", FTP_SERVER_PORT);
        CloseSocket(&sListen);
        free(sIo);
        sIo = NULL;
        Net3DS_Release();
        sNetHeld = false;
        return false;
    }
    sIp = (uint32_t)gethostid();
    sSent = sReceived = 0;
    sRun = true;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    priority = priority + 4 <= 0x3F ? priority + 4 : 0x3F;
    /* Core 1 when the app has a share of it (the New 3DS's or a time limit), else core 0 behind
     * the game: the thread naps while it waits, so either costs nothing while idle. */
    sThread = threadCreate(FtpMain, NULL, 64 * 1024, priority, 1, false);
    if (!sThread)
        sThread = threadCreate(FtpMain, NULL, 64 * 1024, priority, 0, false);
    if (!sThread) {
        /* threadCreate takes its stack from the newlib heap: say how much was left (in the
         * arena and still to grow into) and how many threads the process has running. */
        extern char *fake_heap_end;
        struct mallinfo heap = mallinfo();
        char *top = (char *)sbrk(0);
        Handle limit = 0;
        ResourceLimitType type = RESLIMIT_THREAD;
        s64 threadsMax = -1, threadsUsed = -1;
        if (R_SUCCEEDED(svcGetResourceLimit(&limit, CUR_PROCESS_HANDLE))) {
            svcGetResourceLimitLimitValues(&threadsMax, limit, &type, 1);
            svcGetResourceLimitCurrentValues(&threadsUsed, limit, &type, 1);
            svcCloseHandle(limit);
        }
        Os3dsLogQuiet("ftp: no thread: heap free %u + %u to grow, threads %lld of %lld", (unsigned)heap.fordblks,
                      (unsigned)(fake_heap_end - top), (long long)threadsUsed, (long long)threadsMax);
        FtpServer_Stop();
        snprintf(sStatus, sizeof(sStatus), "no thread");
        return false;
    }
    Os3dsLogQuiet("ftp: serving on %s:%d", inet_ntoa((struct in_addr){ .s_addr = sIp }), FTP_SERVER_PORT);
    return true;
}

void FtpServer_Stop(void)
{
    int fd;

    sRun = false;
    /* Wake anything blocked: the thread polls with a short nap anyway. */
    fd = sData;
    if (fd >= 0)
        shutdown(fd, SHUT_RDWR);
    fd = sCtrl;
    if (fd >= 0)
        shutdown(fd, SHUT_RDWR);
    if (sThread) {
        /* A thread that does not end is left running (in Minish Cap, freeing it or the network
         * service under it froze the game); the process exit ends it. */
        if (threadJoin(sThread, 3000000000ULL) != 0) {
            Os3dsLogQuiet("ftp: the server thread did not end in 3 s; left running");
            sThread = NULL;
            return;
        }
        threadFree(sThread);
        sThread = NULL;
    }
    CloseSocket(&sListen);
    free(sIo);
    sIo = NULL;
    sConnected = false;
    if (sNetHeld)
        Net3DS_Release();
    sNetHeld = false;
    snprintf(sStatus, sizeof(sStatus), "off");
}

bool FtpServer_Running(void)
{
    return sRun;
}

void FtpServer_Address(char *out, unsigned cap)
{
    if (!sRun)
        snprintf(out, cap, "%s", sStatus);
    else
        snprintf(out, cap, "%s:%d", inet_ntoa((struct in_addr){ .s_addr = sIp }), FTP_SERVER_PORT);
}

void FtpServer_Stats(unsigned *sent, unsigned *received, bool *connected)
{
    if (sent)
        *sent = sSent;
    if (received)
        *received = sReceived;
    if (connected)
        *connected = sConnected;
}

const char *FtpServer_Notice(char *out, unsigned cap)
{
    unsigned long long done = 0, total = 0;

    switch (sPhase) {
    case FTP_PHASE_RECEIVING:
        done = sRecvDone, total = sRecvTotal;
        if (total)
            snprintf(out, cap, "RECEIVING NEW BUILD %3u%%", (unsigned)(done * 100 / total));
        else
            snprintf(out, cap, "RECEIVING NEW BUILD %llu KB", done / 1024);
        return out;
    case FTP_PHASE_INSTALLING:
        CiaInstall_Progress(&done, &total);
        snprintf(out, cap, "INSTALLING NEW BUILD %3u%%", total ? (unsigned)(done * 100 / total) : 0);
        return out;
    case FTP_PHASE_RESTARTING: {
        unsigned long long now = osGetTime(), at = sRelaunchAt;
        if (now >= at && sCtrl >= 0)
            snprintf(out, cap, "RESTART: WAITING FOR FTP CLIENT");
        else
            snprintf(out, cap, "RESTARTING IN %u S", now >= at ? 0 : (unsigned)((at - now + 999) / 1000));
        return out;
    }
    default:
        return NULL;
    }
}

// How long a restart waits for the client to leave before it gives up.
#define FTP_RELAUNCH_WAIT_MS 10000

bool FtpServer_RelaunchDue(void)
{
    unsigned long long now;

    if (sPhase != FTP_PHASE_RESTARTING)
        return false;
    now = osGetTime();
    if (now < sRelaunchAt)
        return false;
    // The game leaves only once no client is connected: ending the process with a client's
    // connection open hung the system's start of the next one every time (both screens black,
    // the new process never reached main). A client that does not leave cancels the restart.
    if (sCtrl >= 0) {
        if (now >= sRelaunchAt + FTP_RELAUNCH_WAIT_MS) {
            sPhase = FTP_PHASE_IDLE;
            Os3dsLogQuiet("Restart cancelled: an FTP client is still connected; disconnect it and ask again");
        }
        return false;
    }
    return true;
}
