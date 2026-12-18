#include "display.h"


#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <unistd.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <stdbool.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define GRAPHICS_CARD_PATH "/dev/dri/card0"


/// @brief
typedef struct FrameBuffer {
    uint32_t handle; // GEM handle of the dumb buffer
    uint32_t id;     // KMS frame buffer ID
    uint32_t pitch;  // bytes per row
    uint64_t size;   // buffer size in bytes
    uint8_t *map;    // mapped buffer
} FrameBuffer;

typedef struct DisplayDRMContext {
    int             fd;
    drmModeModeInfo mode;
    uint32_t        crtc, conn;
    drmModeCrtc    *saved_crtc;
    drmEventContext event_ctx;
} DisplayDRMContext;

/// @brief
typedef struct DisplayImpl {
    Display public;
    bool    init;

    /// @brief DRM context handles
    DisplayDRMContext drm_ctx;

    FrameBuffer fbufs[2];
    uint8_t     front;
    bool        flip_pending;
    uint64_t    flip_ts;

    /// @brief Signalling handles
    struct {
        bool                  running;
        volatile sig_atomic_t stop_requested;
        volatile sig_atomic_t interrupt_intercepted;
        struct sigaction      old_sigint, old_sigterm;
    } sig;
} DisplayImpl;

static DisplayImpl display = {.init = false};


/* =============================================================================
 */


static int  FrameBuffer_create(FrameBuffer *fb, int drm, Display_Resolution r);
static void FrameBuffer_destroy(FrameBuffer *fb, int drm);


/* =============================================================================
 */

static int openDRM(void) {
    int drm;
    if ((drm = open(GRAPHICS_CARD_PATH, O_RDWR | O_CLOEXEC)) < 0) {
        int err = errno;
        perror(GRAPHICS_CARD_PATH);
        return -err;
    }
    drmDropMaster(drm);
    return drm;
}
static drmModeConnector *getConnector(int drm, const drmModeRes *res) {
    for (int i = 0; i < res->count_connectors; i++) {
        drmModeConnector *c = drmModeGetConnector(drm, res->connectors[i]);
        if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes > 0)
            return c;
        drmModeFreeConnector(c);
    }
    fprintf(stderr, "No display found\n");
    return NULL;
}
static drmModeModeInfo getMode(const drmModeConnector *c,
                               Display_Resolution      want) {
    const drmModeModeInfo *fallback = &c->modes[0];

    for (int i = 0; i < c->count_modes; i++) {
        const drmModeModeInfo *m = &c->modes[i];

        if (m->hdisplay == want.w && m->vdisplay == want.h) {
            return *m;
        } else if (m->type & DRM_MODE_TYPE_PREFERRED) {
            fallback = m;
        }
    }
    // If 0x0 given, user wants auto select, so dont send message.
    if (want.w || want.h) {
        fprintf(stderr, "%ux%u not available, using %ux%u\n", want.w, want.h,
                fallback->hdisplay, fallback->vdisplay);
    }
    return *fallback;
}

static void flipHandler(int fd, unsigned seq, unsigned s, unsigned us,
                        void *public) {
    DisplayImpl *d = (DisplayImpl *) public;

    if (d && d->init) {
        d->front        = !d->front;
        d->public.px    = (Pixel *) d->fbufs[!d->front].map;
        d->flip_pending = false;
        d->flip_ts      = 1000000u * (uint64_t) s + us;
    }
}

static void signalHandler(int sig) {
    display.sig.stop_requested        = true;
    display.sig.interrupt_intercepted = true;
}

static void resetSwapchain(DisplayImpl *d) {
    memset(d->fbufs[0].map, 0, d->fbufs[0].size);
    memset(d->fbufs[1].map, 0, d->fbufs[1].size);

    d->front        = 0;
    d->public.px    = (Pixel *) d->fbufs[1].map;
    d->flip_pending = false;
    d->flip_ts      = 0;
}


const Display *Display_open(Display_Resolution r) {
    if (display.init) return &display.public;

    DisplayImpl d = {0};

    // Open DRM as non-master
    int drm;
    if ((drm = openDRM()) < 0) {
        return NULL;
    }

    drmModeRes       *res  = NULL;
    drmModeConnector *conn = NULL;
    if (!(res = drmModeGetResources(drm))) {
        perror("getresources");
        goto fail;
    }
    if (!(conn = getConnector(drm, res))) goto fail;
    drmModeEncoder *enc = drmModeGetEncoder(drm, conn->encoder_id);

    d.drm_ctx = (DisplayDRMContext){
        .fd         = drm,
        .mode       = getMode(conn, r),
        .crtc       = (enc && enc->crtc_id) ? enc->crtc_id : res->crtcs[0],
        .conn       = conn->connector_id,
        .saved_crtc = NULL,
        .event_ctx =
            (drmEventContext){.version = 2, .page_flip_handler = flipHandler},
    };


    drmModeFreeEncoder(enc);
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    conn = NULL;
    res  = NULL;

    // Create frame buffers
    r = (Display_Resolution){.w = d.drm_ctx.mode.hdisplay,
                             .h = d.drm_ctx.mode.vdisplay};
    if (FrameBuffer_create(&d.fbufs[0], drm, r) < 0
        || FrameBuffer_create(&d.fbufs[1], drm, r) < 0) {
        goto fail;
    }

    d.public = (Display){
        .px          = NULL, // resetSwapchain sets it
        .stride      = d.fbufs[1].pitch / sizeof(Pixel),
        .res         = r,
        .has_control = false,
    };
    resetSwapchain(&d);

    // Signaling handlers
    struct sigaction sa = {.sa_handler = signalHandler};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, &d.sig.old_sigint);
    sigaction(SIGTERM, &sa, &d.sig.old_sigterm);

    d.init = true;

    display = d;
    return &display.public;

fail:
    FrameBuffer_destroy(&d.fbufs[1], drm);
    FrameBuffer_destroy(&d.fbufs[0], drm);
    drmModeFreeCrtc(d.drm_ctx.saved_crtc);
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    close(drm);
    return NULL;
}
void Display_close(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init) return;

    Display_yieldControl(public);

    // Destroy frame buffers
    FrameBuffer_destroy(&d->fbufs[0], d->drm_ctx.fd);
    FrameBuffer_destroy(&d->fbufs[1], d->drm_ctx.fd);

    // Close drm, reset singleton
    close(d->drm_ctx.fd);
    sigaction(SIGINT, &d->sig.old_sigint, NULL);
    sigaction(SIGTERM, &d->sig.old_sigterm, NULL);
    *d = (DisplayImpl){0};
}

int Display_takeControl(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init) return -EINVAL;

    if (d->public.has_control) return 0;

    // Get master access to drm
    if (drmSetMaster(d->drm_ctx.fd)) {
        int err = errno;
        perror("drmSetMaster");
        return -err;
    }
    resetSwapchain(d);

    drmModeCrtc *old_saved_crtc = d->drm_ctx.saved_crtc;
    d->drm_ctx.saved_crtc = drmModeGetCrtc(d->drm_ctx.fd, d->drm_ctx.crtc);

    // Setup pipeline
    if (drmModeSetCrtc(d->drm_ctx.fd, d->drm_ctx.crtc, d->fbufs[0].id, 0, 0,
                       &d->drm_ctx.conn, 1, &d->drm_ctx.mode)) {
        int err = errno;

        drmModeFreeCrtc(d->drm_ctx.saved_crtc);
        d->drm_ctx.saved_crtc = NULL;

        drmDropMaster(d->drm_ctx.fd);
        perror("setcrtc");
        return -err;
    }
    drmModeFreeCrtc(old_saved_crtc);
    d->public.has_control = true;
    return 0;
}

int Display_yieldControl(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init) return -EINVAL;
    if (d->sig.running) return -EBUSY; // exit run first
    if (!d->public.has_control) return 0;

    Display_acquireBuffer(public);

    // Restore old ctrc
    int          err = 0;
    drmModeCrtc *s   = d->drm_ctx.saved_crtc;
    if (s && s->mode_valid) {
        if (drmModeSetCrtc(d->drm_ctx.fd, s->crtc_id, s->buffer_id, s->x, s->y,
                           &d->drm_ctx.conn, 1, &s->mode)) {
            err = errno;
        }
    } else {
        // Error -> turn off
        if (drmModeSetCrtc(d->drm_ctx.fd, d->drm_ctx.crtc, 0, 0, 0, NULL, 0,
                           NULL)) {
            err = errno;
            fprintf(stderr, "Error while restoring old CTRC state.\n");
        }
    }
    if (err) {
        perror("restore ctrc");
    }

    drmModeFreeCrtc(s);
    d->drm_ctx.saved_crtc = NULL;
    drmDropMaster(d->drm_ctx.fd);
    d->public.has_control = false;
    return -err;
}

int Display_acquireBuffer(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init) return -EINVAL;

    int r;
    while (d->flip_pending) {
        struct pollfd p = {.fd = d->drm_ctx.fd, .events = POLLIN};

        if ((r = poll(&p, 1, 1000)) == 0) {
            return -ETIMEDOUT;
        } else if (r < 0) {
            if (errno != EINTR) return -errno;
        } else {
            if (drmHandleEvent(d->drm_ctx.fd, &d->drm_ctx.event_ctx) < 0)
                return -EIO;
        }
    }
    return 0;
}
int Display_flipBuffer(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init) return -EINVAL;

    int err =
        drmModePageFlip(d->drm_ctx.fd, d->drm_ctx.crtc, d->fbufs[!d->front].id,
                        DRM_MODE_PAGE_FLIP_EVENT, d);
    if (!err) {
        d->flip_pending = true;
    }
    return err;
}

int Display_run(const Display *public, Display_UpdateFn update,
                Display_DrawFn draw, void *data) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (!d || !d->init || d->sig.running) return -EINVAL;
    if (!d->public.has_control) return -EPERM;

    d->sig.running = true;

    uint64_t dt, now, last = 0;
    int      err = 0;

    // Draw loop
    while (!d->sig.stop_requested) {
        if (update && !update(data)) break;
        if ((err = Display_acquireBuffer(public))) break;

        now  = d->flip_ts;
        dt   = (last && now) ? now - last : 0;
        last = now;

        if (!draw(public, dt, data)) break;
        if ((err = Display_flipBuffer(public))) break;
    }
    d->sig.running        = false;
    d->sig.stop_requested = false;

    return err;
}
void Display_stop(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;
    if (d && d->init && d->sig.running) {
        d->sig.stop_requested = true;
    }
}

int Display_blit(const Display *d, const Pixel *shadow, uint16_t x, uint16_t y,
                 uint16_t dx, uint16_t dy) {
    if (!shadow || !d || !((DisplayImpl *) d)->init) return -EINVAL;

    // Clipping
    if (x >= d->res.w || y >= d->res.h) return -EINVAL;
    if (dx + x > d->res.w) dx = d->res.w - x;
    if (dy + y > d->res.h) dy = d->res.h - y;

    Pixel       *dest = d->px + (size_t) y * d->stride + x;
    const Pixel *src  = shadow + (size_t) y * d->res.w + x;

    for (uint16_t i = 0; i < dy; i++) {
        memcpy(dest, src, dx * sizeof(Pixel));
        dest += d->stride;
        src  += d->res.w;
    }

    return 0;
}

bool Display_wasInterruptIntercepted(const Display *public) {
    DisplayImpl *d = (DisplayImpl *) public;

    return (!d || !d->init) ? false : d->sig.interrupt_intercepted;
}

const Display *Display_getHandle(void) {
    return display.init ? &display.public : NULL;
}

static int FrameBuffer_create(FrameBuffer *fb, int drm, Display_Resolution r) {
    *fb = (FrameBuffer){0};
    int err;

    struct drm_mode_create_dumb create = {.width  = r.w,
                                          .height = r.h,
                                          .bpp    = 8 * sizeof(Pixel)};
    if (drmIoctl(drm, DRM_IOCTL_MODE_CREATE_DUMB, &create)) {
        err = errno;
        perror("create_dumb");
        return -err; // noch nichts angelegt, nichts aufzuräumen
    }
    fb->pitch  = create.pitch;
    fb->handle = create.handle;
    fb->size   = create.size;

    // depth 24 = XRGB8888, das X-Byte wird ignoriert
    if (drmModeAddFB(drm, r.w, r.h, 24, 8 * sizeof(Pixel), fb->pitch,
                     fb->handle, &fb->id)) {
        err = errno;
        perror("addfb");
        goto fail;
    }

    struct drm_mode_map_dumb map = {.handle = fb->handle};
    if (drmIoctl(drm, DRM_IOCTL_MODE_MAP_DUMB, &map)) {
        err = errno;
        perror("map_dumb");
        goto fail;
    }

    void *mapped = mmap(NULL, fb->size, PROT_READ | PROT_WRITE, MAP_SHARED, drm,
                        map.offset);
    if (mapped == MAP_FAILED) {
        err = errno;
        perror("mmap");
        goto fail;
    }
    fb->map = mapped;

    memset(fb->map, 0, fb->size);
    return 0;

fail:
    FrameBuffer_destroy(fb, drm);
    return -err;
}

static void FrameBuffer_destroy(FrameBuffer *fb, int drm) {
    if (fb->map) munmap(fb->map, fb->size);
    if (fb->id) drmModeRmFB(drm, fb->id);
    if (fb->handle) {
        struct drm_mode_destroy_dumb destroy = {.handle = fb->handle};
        drmIoctl(drm, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
    }
    *fb = (FrameBuffer){0};
}
