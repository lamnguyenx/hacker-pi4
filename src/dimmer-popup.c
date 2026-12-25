/* dimmer-popup - artificial brightness overlay that also covers the dock.
 *
 * dimmer (plain layer-shell OVERLAY surface) does not dim wf-panel-pi:
 * the panel bar renders above every layer-shell layer (verified by strip
 * luminance: identical with/without a near-opaque overlay, any layer, any
 * creation order). Labwc reparents xdg_popups of layer surfaces into its
 * topmost layer_popup_tree, so this client instead shows a fullscreen
 * xdg_popup (child of an invisible fullscreen layer anchor) filled with
 * black alpha. Input region is empty, so clicks pass through. If the
 * compositor dismisses the popup (popup_done), it is recreated at once.
 *
 * The anchor must be on the BOTTOM layer: labwc only moves layer popups
 * into its topmost layer_popup_tree when the parent layer is BACKGROUND
 * or BOTTOM (layers.c: move_popup_to_top_layer condition). With a TOP or
 * OVERLAY anchor the popup stays in the anchor's tree, below the panel.
 * The anchor also needs exclusive_zone -1, or the panel's exclusive zone
 * shrinks the arranged rect to below the dock strip.
 *
 * Usage: dimmer-popup <brightness-percent 5..99>  (100 = exit, no overlay)
 * Build: same as dimmer, plus xdg-shell client header/code generated from
 * /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml.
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
#include "xdg-shell-client-protocol.h"
#include "viewport-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct xdg_wm_base *wm_base;
static struct wp_viewporter *viewporter;
static struct wl_output *output;
static struct wl_output *first_output;
static struct wl_surface *anchor_surface;
static struct zwlr_layer_surface_v1 *anchor_ls;
static struct wl_surface *popup_surface;
static struct xdg_surface *popup_xdg;
static struct xdg_popup *popup;
static struct xdg_positioner *positioner;
static struct wp_viewport *popup_viewport;
static int out_w, out_h;       /* logical output size (layer configure) */
static int phys_w, phys_h;     /* physical output size (wl_output mode) */
static int popup_w, popup_h;   /* popup logical size (popup configure) */
static int surface_acked;      /* latched on first xdg_surface ack */
static unsigned char alpha;

struct slot {
    struct wl_buffer *buf;
    void *data;
    size_t size;
    int fd;
};
static struct slot anchor_buf, popup_buf;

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

/* (Re)create the buffer in slot with solid ARGB8888 colour (a<<24)|rgb. */
static int fill_buffer(struct slot *s, int w, int h, uint32_t value)
{
    size_t size = (size_t)w * (size_t)h * 4;
    int fd = memfd_create("dimmer-popup", MFD_CLOEXEC);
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
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
        px[i] = value;

    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4,
                                                      WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!buf) {
        munmap(data, size);
        close(fd);
        return -1;
    }
    if (s->buf) {
        struct dead_buffer *d = calloc(1, sizeof(*d));
        if (d) {
            d->buf = s->buf;
            d->data = s->data;
            d->size = s->size;
            d->fd = s->fd;
            d->next = dead_list;
            dead_list = d;
            wl_buffer_add_listener(s->buf, &buffer_listener, d);
        }
    }
    s->buf = buf;
    s->data = data;
    s->size = size;
    s->fd = fd;
    return 0;
}

static void popup_configure(void *data, struct xdg_popup *p, int32_t x, int32_t y,
                            int32_t w, int32_t h);
static void popup_done(void *data, struct xdg_popup *p);
static void create_popup(void);

static const struct xdg_popup_listener popup_listener = {
    .configure = popup_configure,
    .popup_done = popup_done,
};

static void maybe_attach(void)
{
    if (!surface_acked || !popup_buf.buf || popup_w <= 0 || popup_h <= 0)
        return;
    if (popup_viewport)
        wp_viewport_set_destination(popup_viewport, popup_w, popup_h);
    wl_surface_attach(popup_surface, popup_buf.buf, 0, 0);
    wl_surface_damage(popup_surface, 0, 0, popup_w, popup_h);
    wl_surface_commit(popup_surface);
}

static void popup_configure(void *data, struct xdg_popup *p, int32_t x, int32_t y,
                            int32_t w, int32_t h)
{
    if (w <= 0 || h <= 0)
        return;
    if (w != popup_w || h != popup_h) {
        popup_w = w;
        popup_h = h;
        int bw = phys_w > 0 ? phys_w : w * 2;
        int bh = phys_h > 0 ? phys_h : h * 2;
        if (fill_buffer(&popup_buf, bw, bh, (uint32_t)alpha << 24) < 0) {
            fprintf(stderr, "dimmer-popup: buffer alloc failed\n");
            return;
        }
    }
    maybe_attach();
}

static void popup_done(void *data, struct xdg_popup *p)
{
    fprintf(stderr, "dimmer-popup: popup dismissed, recreating\n");
    if (positioner) {
        xdg_positioner_destroy(positioner);
        positioner = NULL;
    }
    xdg_popup_destroy(popup);
    popup = NULL;
    if (popup_viewport) {
        wp_viewport_destroy(popup_viewport);
        popup_viewport = NULL;
    }
    if (popup_xdg) {
        xdg_surface_destroy(popup_xdg);
        popup_xdg = NULL;
    }
    if (popup_surface) {
        wl_surface_destroy(popup_surface);
        popup_surface = NULL;
    }
    popup_w = popup_h = 0;
    surface_acked = 0;
    create_popup();
}

static void anchor_xdg_configure(void *data, struct xdg_surface *s, uint32_t serial);
static const struct xdg_surface_listener anchor_xdg_listener = {
    .configure = anchor_xdg_configure,
};

static void create_popup(void)
{
    if (!anchor_ls || !out_w || !out_h)
        return;
    popup_surface = wl_compositor_create_surface(compositor);
    struct wl_region *empty = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(popup_surface, empty);
    wl_region_destroy(empty);
    if (viewporter)
        popup_viewport = wp_viewporter_get_viewport(viewporter, popup_surface);
    popup_xdg = xdg_wm_base_get_xdg_surface(wm_base, popup_surface);
    xdg_surface_add_listener(popup_xdg, &anchor_xdg_listener, NULL);

    positioner = xdg_wm_base_create_positioner(wm_base);
    xdg_positioner_set_size(positioner, out_w, out_h);
    xdg_positioner_set_anchor_rect(positioner, 0, 0, 1, 1);
    xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
    xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_positioner_set_constraint_adjustment(positioner, 0);

    /* NULL parent, then reparent to the layer anchor: labwc moves layer
     * popups into its topmost layer_popup_tree (above the panel bar). */
    popup = xdg_surface_get_popup(popup_xdg, NULL, positioner);
    zwlr_layer_surface_v1_get_popup(anchor_ls, popup);
    xdg_positioner_destroy(positioner);
    positioner = NULL;
    xdg_popup_add_listener(popup, &popup_listener, NULL);
    wl_surface_commit(popup_surface);
}

static void anchor_xdg_configure(void *data, struct xdg_surface *s, uint32_t serial)
{
    /* xdg_popup.configure carries no serial; the ack lives here. The two
     * configure events can arrive in either order, so attach is driven
     * from both handlers via maybe_attach() once acked. Committing before
     * the first ack is the "has never been configured" protocol error. */
    xdg_surface_ack_configure(s, serial);
    surface_acked = 1;
    maybe_attach();
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *ls,
                            uint32_t serial, uint32_t w, uint32_t h)
{
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (w == 0 || h == 0)
        return;
    if ((int)w != out_w || (int)h != out_h) {
        out_w = (int)w;
        out_h = (int)h;
        /* Invisible anchor buffer (alpha 0). */
        if (fill_buffer(&anchor_buf, out_w, out_h, 0) < 0)
            fprintf(stderr, "dimmer-popup: anchor buffer failed\n");
    }
    if (anchor_buf.buf) {
        wl_surface_attach(anchor_surface, anchor_buf.buf, 0, 0);
        wl_surface_damage(anchor_surface, 0, 0, out_w, out_h);
        wl_surface_commit(anchor_surface);
    }
    if (!popup)
        create_popup();
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *ls)
{
    fprintf(stderr, "dimmer-popup: layer surface closed by compositor\n");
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
                        int32_t h, int32_t r)
{
    if (o == output || o == first_output) {
        phys_w = w;
        phys_h = h;
    }
}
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

static void wm_ping(void *data, struct xdg_wm_base *wm, uint32_t serial)
{
    xdg_wm_base_pong(wm, serial);
}

static const struct xdg_wm_base_listener wm_listener = {
    .ping = wm_ping,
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
    } else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
        uint32_t v = version < 6 ? version : 6;
        wm_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, v);
        xdg_wm_base_add_listener(wm_base, &wm_listener, NULL);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0) {
        viewporter = wl_registry_bind(reg, name, &wp_viewporter_interface, 1);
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
    if (argc != 2) {
        fprintf(stderr, "usage: dimmer-popup <brightness-percent>\n");
        return 2;
    }
    int pct = atoi(argv[1]);
    if (pct < 0 || pct > 100) {
        fprintf(stderr, "dimmer-popup: brightness must be 0..100\n");
        return 2;
    }
    if (pct >= 100)
        return 0;
    alpha = (unsigned char)lround((100 - pct) * 255.0 / 100.0);

    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        fprintf(stderr, "dimmer-popup: cannot connect to Wayland display\n");
        return 1;
    }
    struct wl_registry *reg = wl_display_get_registry(display);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(display);
    wl_registry_destroy(reg);

    if (!compositor || !shm || !layer_shell || !wm_base) {
        fprintf(stderr, "dimmer-popup: required globals missing\n");
        return 1;
    }
    if (!output)
        output = first_output;

    anchor_surface = wl_compositor_create_surface(compositor);
    struct wl_region *empty = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(anchor_surface, empty);
    wl_region_destroy(empty);

    anchor_ls = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, anchor_surface, output, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
        "dimmer-anchor");
    zwlr_layer_surface_v1_add_listener(anchor_ls, &layer_listener, NULL);
    zwlr_layer_surface_v1_set_anchor(anchor_ls,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_size(anchor_ls, 0, 0);
    /* -1: ignore the panel's exclusive zone and cover the full output.
     * Without this the anchor (and popup) are arranged below the dock
     * strip instead of under it - that, not stacking, kept the dock
     * undimmed in every earlier test. */
    zwlr_layer_surface_v1_set_exclusive_zone(anchor_ls, -1);
    wl_surface_commit(anchor_surface);

    while (wl_display_dispatch(display) != -1) {
    }
    fprintf(stderr, "dimmer-popup: display disconnected\n");
    return 1;
}
