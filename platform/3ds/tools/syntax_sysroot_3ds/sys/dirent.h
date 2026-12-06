/* Stand-in for devkitARM's sys/dirent.h (libsysbase), for check_3ds_syntax.sh only. */
#pragma once
#include <sys/types.h>
typedef struct { long position; void *dirData; } DIR;
struct dirent { ino_t d_ino; unsigned char d_type; char d_name[768]; };
