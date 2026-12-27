#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

/* Compact 5x7 uppercase/digit/symbol font */
struct glyph { char ch; uint8_t rows[7]; };
static const struct glyph FONT[] = {
    {' ', {0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
    {'-', {0x00,0x00,0x00,0x1f,0x00,0x00,0x00}},
    {'.', {0x00,0x00,0x00,0x00,0x00,0x0c,0x0c}},
    {'0', {0x0e,0x11,0x13,0x15,0x19,0x11,0x0e}},
    {'1', {0x04,0x0c,0x04,0x04,0x04,0x04,0x0e}},
    {'2', {0x0e,0x11,0x01,0x02,0x04,0x08,0x1f}},
    {'3', {0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e}},
    {'6', {0x0e,0x10,0x10,0x1e,0x11,0x11,0x0e}},
    {'7', {0x1f,0x01,0x02,0x04,0x08,0x08,0x08}},
    {'8', {0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e}},
    {'A', {0x0e,0x11,0x11,0x1f,0x11,0x11,0x11}},
    {'B', {0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e}},
    {'C', {0x0e,0x11,0x10,0x10,0x10,0x11,0x0e}},
    {'D', {0x1c,0x12,0x11,0x11,0x11,0x12,0x1c}},
    {'E', {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f}},
    {'G', {0x0e,0x11,0x10,0x17,0x11,0x11,0x0e}},
    {'H', {0x11,0x11,0x11,0x1f,0x11,0x11,0x11}},
    {'I', {0x0e,0x04,0x04,0x04,0x04,0x04,0x0e}},
    {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}},
    {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1f}},
    {'M', {0x11,0x1b,0x15,0x15,0x11,0x11,0x11}},
    {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
    {'O', {0x0e,0x11,0x11,0x11,0x11,0x11,0x0e}},
    {'P', {0x1e,0x11,0x11,0x1e,0x10,0x10,0x10}},
    {'R', {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11}},
    {'S', {0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e}},
    {'T', {0x1f,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0e}},
    {'V', {0x11,0x11,0x11,0x11,0x11,0x0a,0x04}},
    {'X', {0x11,0x11,0x0a,0x04,0x0a,0x11,0x11}},
    {'Z', {0x1f,0x01,0x02,0x04,0x08,0x10,0x1f}},
    {'x', {0x00,0x00,0x11,0x0a,0x04,0x0a,0x11}},
};

static const uint8_t *find_glyph(char c) {
    size_t i;
    for (i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++)
        if (FONT[i].ch == c) return FONT[i].rows;
    return FONT[0].rows;
}

static void fill_rect(uint32_t *fb, uint32_t stride_px, uint32_t w, uint32_t h,
                      uint32_t x, uint32_t y, uint32_t rw, uint32_t rh, uint32_t col) {
    uint32_t yy, xx;
    for (yy = y; yy < y + rh && yy < h; yy++)
        for (xx = x; xx < x + rw && xx < w; xx++)
            fb[yy * stride_px + xx] = col;
}

static void draw_str(uint32_t *fb, uint32_t stride_px, uint32_t w, uint32_t h,
                     uint32_t x, uint32_t y, const char *s, int scale, uint32_t col) {
    uint32_t cx = x;
    while (*s) {
        const uint8_t *g = find_glyph(*s++);
        int ry, rx;
        for (ry = 0; ry < 7; ry++)
            for (rx = 0; rx < 5; rx++)
                if (g[ry] & (1U << (4 - rx)))
                    fill_rect(fb, stride_px, w, h, cx + rx * scale, y + ry * scale,
                              scale, scale, col);
        cx += 6 * scale;
    }
}

int main(int argc, char **argv) {
    const char *dev = (argc > 1) ? argv[1] : "/dev/dri/card0";
    int hold_sec = (argc > 2) ? atoi(argv[2]) : 120;
    int fd = open(dev, O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("open drm"); return 1; }

    struct drm_mode_card_res res = {0};
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { perror("GETRESOURCES"); return 1; }
    uint32_t *conns = calloc(res.count_connectors ? res.count_connectors : 1, 4);
    uint32_t *crtcs = calloc(res.count_crtcs ? res.count_crtcs : 1, 4);
    res.connector_id_ptr = (uint64_t)(uintptr_t)conns;
    res.crtc_id_ptr = (uint64_t)(uintptr_t)crtcs;
    res.count_fbs = 0;
    res.count_encoders = 0;
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { perror("GETRESOURCES2"); return 1; }
    if (!res.count_connectors || !res.count_crtcs) {
        fprintf(stderr, "No connectors/crtcs\n");
        return 1;
    }

    uint32_t conn_id = conns[0];
    uint32_t crtc_id = crtcs[0];
    struct drm_mode_get_connector conn = {0};
    conn.connector_id = conn_id;
    if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &conn) < 0) { perror("GETCONNECTOR"); return 1; }
    struct drm_mode_modeinfo *modes = calloc(conn.count_modes ? conn.count_modes : 1, sizeof(*modes));
    uint32_t *props = calloc(conn.count_props ? conn.count_props : 1, 4);
    uint64_t *propvals = calloc(conn.count_props ? conn.count_props : 1, 8);
    uint32_t *encs = calloc(conn.count_encoders ? conn.count_encoders : 1, 4);
    conn.modes_ptr = (uint64_t)(uintptr_t)modes;
    conn.props_ptr = (uint64_t)(uintptr_t)props;
    conn.prop_values_ptr = (uint64_t)(uintptr_t)propvals;
    conn.encoders_ptr = (uint64_t)(uintptr_t)encs;
    if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &conn) < 0) { perror("GETCONNECTOR2"); return 1; }
    if (!conn.count_modes) { fprintf(stderr, "No modes\n"); return 1; }

    struct drm_mode_modeinfo mode = modes[0];
    printf("DISPLAY: conn=%u crtc=%u mode=%ux%u@%u\n",
           conn_id, crtc_id, mode.hdisplay, mode.vdisplay, mode.vrefresh);

    struct drm_mode_create_dumb creq = {0};
    creq.width = mode.hdisplay;
    creq.height = mode.vdisplay;
    creq.bpp = 32;
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) { perror("CREATE_DUMB"); return 1; }

    struct drm_mode_fb_cmd fbcmd = {0};
    fbcmd.width = mode.hdisplay;
    fbcmd.height = mode.vdisplay;
    fbcmd.pitch = creq.pitch;
    fbcmd.bpp = 32;
    fbcmd.depth = 24;
    fbcmd.handle = creq.handle;
    if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &fbcmd) < 0) { perror("ADDFB"); return 1; }

    struct drm_mode_map_dumb mreq = {0};
    mreq.handle = creq.handle;
    if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) { perror("MAP_DUMB"); return 1; }

    uint8_t *map = mmap(0, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mreq.offset);
    if (map == MAP_FAILED) { perror("mmap"); return 1; }

    uint32_t stride_px = creq.pitch / 4;
    uint32_t *shadow = calloc(1, creq.size);
    if (!shadow) { perror("calloc shadow"); return 1; }

    /* Enterprise dark charcoal canvas + Cobalt header + crisp calibration bars */
    fill_rect(shadow, stride_px, mode.hdisplay, mode.vdisplay, 0, 0, mode.hdisplay, mode.vdisplay, 0x000B0F14U);
    fill_rect(shadow, stride_px, mode.hdisplay, mode.vdisplay, 0, 0, mode.hdisplay, 180, 0x002563EBU);
    fill_rect(shadow, stride_px, mode.hdisplay, mode.vdisplay, 48, 220, mode.hdisplay - 96, 4, 0x00242C37U);

    draw_str(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64, 62, "TITAN 2 ELITE", 8, 0x00FFFFFFU);
    draw_str(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64, 270, "LINUX 7.2 NATIVE", 7, 0x00F8FAFCU);
    draw_str(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64, 355, "POSTMARKETOS BRINGUP", 5, 0x0094A3B8U);
    draw_str(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64, 425, "VTDR6130A 1080x1200", 5, 0x0038BDF8U);
    draw_str(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64, 495, "MT6878 - 12GB - 8 CORE", 4, 0x0022C55EU);

    /* Crisp calibration bars */
    const uint32_t bars[6] = {0x00FFFFFFU, 0x002563EBU, 0x0022C55EU, 0x00EAB308U, 0x00EF4444U, 0x0006B6D4U};
    uint32_t bw = (mode.hdisplay - 128) / 6;
    for (int i = 0; i < 6; i++)
        fill_rect(shadow, stride_px, mode.hdisplay, mode.vdisplay, 64 + i * bw, 600, bw - 8, 260, bars[i]);

    memcpy(map, shadow, creq.size);
    free(shadow);

    struct drm_mode_crtc crtc = {0};
    crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&conn_id;
    crtc.count_connectors = 1;
    crtc.fb_id = fbcmd.fb_id;
    crtc.crtc_id = crtc_id;
    crtc.mode = mode;
    crtc.mode_valid = 1;
    if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &crtc) < 0) { perror("SETCRTC"); return 1; }

    /* Critical for command-mode AMOLED panel */
    struct drm_clip_rect clip = {0, 0, mode.hdisplay, mode.vdisplay};
    struct drm_mode_fb_dirty_cmd dirty = {0};
    dirty.fb_id = fbcmd.fb_id;
    dirty.num_clips = 1;
    dirty.clips_ptr = (uint64_t)(uintptr_t)&clip;
    if (ioctl(fd, DRM_IOCTL_MODE_DIRTYFB, &dirty) < 0)
        fprintf(stderr, "DIRTYFB note: %s\n", strerror(errno));

    printf("DISPLAY_TEST_PRESENTED fb=%u size=%llu pitch=%u\n",
           fbcmd.fb_id, (unsigned long long)creq.size, creq.pitch);
    fflush(stdout);
    if (hold_sec > 0) sleep((unsigned)hold_sec);
    return 0;
}
