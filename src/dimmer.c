/* dimmer - artificial brightness overlay for the Pi4 "ltm tv" HDMI panel.
 *
 * The panel has no DDC/CI and the vc4 driver exposes no gamma LUT, so no
 * hardware/software brightness path exists. This client instead puts a
 * black, alpha-blended fullscreen layer surface on the OVERLAY layer:
 * everything beneath is dimmed by (100 - pct)%, while clicks pass through
 * because the surface has an empty input region. The cursor (compositor
 * drawn) stays full-bright.
 *
 * Usage: dimmer <brightness-percent 5..99> [top|overlay]
 *        (100 = exit, no overlay; default layer is overlay)
 * Control it with ~/bin/bright (source: Pi4/bright in the xdgg-private repo).
 * Build: see the 2026-12-25 session log, "Artificial brightness" addendum.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct wl_output *output;
static struct wl_output *first_output;
static struct wl_surface *surface;
static struct wl_buffer *buffer;
static void *buffer_data;
static size_t buffer_size;
static int buffer_fd = -1;
static int width, height;
static unsigned char alpha;

struct dead_buffer {
    struct wl_buffer *buf;
    void *data;
    size_t size;
    int fd;
    struct dead_buffer *next;
};
static struct dead_buffer *dead_list;

static void buffer_release(void *data, struct wl_buffer *buf)
{
    struct dead_buffer *d = data;
    struct dead_buffer **pp = &dead_list;
    while (*pp && *pp != d)
        pp = &(*pp)->next;
    if (*pp)
        *pp = d->next;
    wl_buffer_destroy(d->buf);
    munmap(d->data, d->size);
    close(d->fd);
    free(d);
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

static int create_buffer(int w, int h)
{
    size_t size = (size_t)w * (size_t)h * 4;
    int fd = -1;
#ifdef __linux__
    fd = memfd_create("dimmer", MFD_CLOEXEC);
#endif
    if (fd < 0) {
        char tmpl[] = "/tmp/dimmer-XXXXXX";
        fd = mkstemp(tmpl);
        if (fd >= 0)
            unlink(tmpl);
    }
    if (fd < 0)
        return -1;
    if (ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        return -1;
    }
    void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return -1;
    }
    uint32_t *px = data;
    uint32_t v = (uint32_t)alpha << 24; /* ARGB8888, RGB = 0 */
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        px[i] = v;

    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4,
                                                      WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!buf) {
        munmap(data, size);
        close(fd);
        return -1;
    }
    if (buffer) {
        struct dead_buffer *d = calloc(1, sizeof(*d));
        if (d) {
            d->buf = buffer;
            d->data = buffer_data;
            d->size = buffer_size;
            d->fd = buffer_fd;
            d->next = dead_list;
            dead_list = d;
            wl_buffer_add_listener(buffer, &buffer_listener, d);
        }
    }
    buffer = buf;
    buffer_data = data;
    buffer_size = size;
    buffer_fd = fd;
    return 0;
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *ls,
                            uint32_t serial, uint32_t w, uint32_t h)
{
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (w == 0 || h == 0)
        return;
    if ((int)w != width || (int)h != height) {
        width = (int)w;
        height = (int)h;
        if (create_buffer(width, height) < 0) {
            fprintf(stderr, "dimmer: failed to allocate %dx%d buffer\n", width, height);
            return;
        }
    }
    if (buffer) {
        wl_surface_attach(surface, buffer, 0, 0);
        wl_surface_damage(surface, 0, 0, width, height);
        wl_surface_commit(surface);
    }
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *ls)
{
    fprintf(stderr, "dimmer: layer surface closed by compositor\n");
    exit(1);
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static void output_geometry(void *d, struct wl_output *o, int32_t x, int32_t y,
                            int32_t pw, int32_t ph, int32_t sub, const char *mk,
                            const char *md, int32_t tr) {}
static void output_mode(void *d, struct wl_output *o, uint32_t f, int32_t w,
                        int32_t h, int32_t r) {}
static void output_done(void *d, struct wl_output *o) {}
static void output_scale(void *d, struct wl_output *o, int32_t s) {}
static void output_name(void *d, struct wl_output *o, const char *name)
{
    if (!first_output)
        first_output = o;
    if (!output && strcmp(name, "HDMI-A-2") == 0)
        output = o;
}
static void output_description(void *d, struct wl_output *o, const char *desc) {}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static void registry_global(void *data, struct wl_registry *reg, uint32_t name,
                            const char *iface, uint32_t version)
{
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        uint32_t v = version < 4 ? version : 4;
        compositor = wl_registry_bind(reg, name, &wl_compositor_interface, v);
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        uint32_t v = version < 5 ? version : 5;
        layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, v);
    } else if (strcmp(iface, wl_output_interface.name) == 0) {
        uint32_t v = version < 4 ? version : 4;
        struct wl_output *o = wl_registry_bind(reg, name, &wl_output_interface, v);
        wl_output_add_listener(o, &output_listener, NULL);
    }
}

static void registry_remove(void *data, struct wl_registry *r, uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove,
};

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: dimmer <brightness-percent> [top|overlay]\n");
        return 2;
    }
    enum zwlr_layer_shell_v1_layer layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    if (argc == 3 && strcmp(argv[2], "top") == 0)
        layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    int pct = atoi(argv[1]);
    if (pct < 0 || pct > 100) {
        fprintf(stderr, "dimmer: brightness must be 0..100\n");
        return 2;
    }
    if (pct >= 100)
        return 0;
    alpha = (unsigned char)lround((100 - pct) * 255.0 / 100.0);

    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        fprintf(stderr, "dimmer: cannot connect to Wayland display\n");
        return 1;
    }
    struct wl_registry *reg = wl_display_get_registry(display);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(display);
    wl_registry_destroy(reg);

    if (!compositor || !shm || !layer_shell) {
        fprintf(stderr, "dimmer: compositor/shm/layer-shell missing\n");
        return 1;
    }
    if (!output)
        output = first_output;

    surface = wl_compositor_create_surface(compositor);
    /* Empty input region: all pointer/keyboard events pass through. */
    struct wl_region *empty = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(surface, empty);
    wl_region_destroy(empty);

    struct zwlr_layer_surface_v1 *ls = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, surface, output, layer, "dimmer");
    zwlr_layer_surface_v1_add_listener(ls, &layer_listener, NULL);
    zwlr_layer_surface_v1_set_anchor(ls,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_size(ls, 0, 0);
    /* -1: ignore wf-panel-pi's exclusive zone, cover the full output
     * including the dock strip (see dimmer-popup.c). */
    zwlr_layer_surface_v1_set_exclusive_zone(ls, -1);
    wl_surface_commit(surface);

    while (wl_display_dispatch(display) != -1) {
    }
    fprintf(stderr, "dimmer: display disconnected\n");
    return 1;
}
