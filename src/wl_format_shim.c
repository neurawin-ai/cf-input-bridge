// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Zero-copy LD_PRELOAD shim fixing Red/Blue channel swap when routing Cuttlefish's
// crosvm directly to a standards-compliant Wayland compositor (e.g. labwc/wlroots).
//
// Root cause: crosvm gpu_display/src/gpu_display_wl/display_wl.c hardcodes
// WL_SHM_FORMAT_XRGB8888 / WL_SHM_FORMAT_ARGB8888 when calling wl_shm_pool_create_buffer,
// whereas Android SurfaceFlinger / gfxstream writes RGBA8888 bytes (XBGR8888 / ABGR8888
// in Wayland/DRM little-endian fourcc). Cuttlefish's internal webRTC Wayland server
// ignores the XRGB8888 tag and treats pixels as RGBA8888; standard compositors obey it,
// causing R<->B swap. Rewriting the buffer format tag once at buffer creation fixes
// colors in GPU hardware with zero pixel copies and zero runtime CPU overhead.

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wayland-client.h>

typedef struct wl_proxy *(*marshal_array_flags_fn)(struct wl_proxy *,
                                                   uint32_t,
                                                   const struct wl_interface *,
                                                   uint32_t,
                                                   uint32_t,
                                                   union wl_argument *);

struct wl_proxy *wl_proxy_marshal_array_flags(struct wl_proxy *proxy,
                                              uint32_t opcode,
                                              const struct wl_interface *interface,
                                              uint32_t version,
                                              uint32_t flags,
                                              union wl_argument *args) {
    static marshal_array_flags_fn real_fn = NULL;
    if (!real_fn) {
        void *sym = dlsym(RTLD_NEXT, "wl_proxy_marshal_array_flags");
        memcpy(&real_fn, &sym, sizeof(real_fn));
    }

    if (proxy && args) {
        const char *cls = wl_proxy_get_class(proxy);
        // wl_shm_pool::create_buffer (opcode 0, signature "niiiiu"): args[5].u is format.
        if (cls && strcmp(cls, "wl_shm_pool") == 0 && opcode == WL_SHM_POOL_CREATE_BUFFER) {
            if (args[5].u == WL_SHM_FORMAT_XRGB8888) {
                args[5].u = WL_SHM_FORMAT_XBGR8888;
            } else if (args[5].u == WL_SHM_FORMAT_ARGB8888) {
                args[5].u = WL_SHM_FORMAT_ABGR8888;
            }
        }
    }

    return real_fn(proxy, opcode, interface, version, flags, args);
}
