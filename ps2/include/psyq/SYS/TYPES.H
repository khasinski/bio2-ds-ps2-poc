/* PSY-Q <SYS/TYPES.H> compatibility: BSD short type names on top of newlib's sys/types.h.
 * The bind mount is case-insensitive, so newlib's own "#include <sys/types.h>" may land here;
 * include_next forwards to the real header in either case. */
#include_next <sys/types.h>

#ifndef PSYQ_SYS_TYPES_H
#define PSYQ_SYS_TYPES_H
#ifndef _BSDTYPES_DEFINED
typedef unsigned char  u_char;
typedef unsigned short u_short;
typedef unsigned int   u_int;
typedef unsigned long  u_long;
#define _BSDTYPES_DEFINED
#endif
#endif
