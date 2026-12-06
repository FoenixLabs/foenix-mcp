/**
 * @file version.h
 *
 * The MCP's version, shown on the boot screen and by SYSINFO, and given to programs by
 * sys_get_info. The Makefile reads it too, to name the flash block ("MCP 2.2.0").
 */

#ifndef __VERSION_H
#define __VERSION_H

#define VER_MAJOR 2
#define VER_MINOR 2
#define VER_BUILD 0

/* 2.2.0: no "-cache" suffix any more (2.0.30 - 2.1.x: an image built with CACHE=1). One image now
   runs with the caches on or off, as the boot option or SET CACHE says; SYSINFO and GET CACHE show
   which. */

#endif
