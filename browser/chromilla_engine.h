/* Chromilla WebKit 2.44.4 Browser Engine C API (Stage 4).
 * Strictly isolated from <Multiverse.h> so Mac OS 9 Toolbox UI and WebKit C++
 * compile in separate translation units with zero header/macro collisions. */
#ifndef CHROMILLA_ENGINE_H
#define CHROMILLA_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ChromillaEngine ChromillaEngine;

enum {
    CHROMILLA_MOD_SHIFT = 1 << 0,
    CHROMILLA_MOD_CTRL  = 1 << 1,
    CHROMILLA_MOD_ALT   = 1 << 2,
    CHROMILLA_MOD_META  = 1 << 3
};

typedef struct ChromillaEngineCallbacks {
    void *ctx;
    void (*on_title)(void *ctx, const char *title_utf8);
    void (*on_url)(void *ctx, const char *url_utf8);
    void (*on_status)(void *ctx, const char *status_utf8);
    void (*on_progress)(void *ctx, double progress, int is_loading);
    void (*on_dirty)(void *ctx);
    void (*on_log)(void *ctx, const char *line);
} ChromillaEngineCallbacks;

ChromillaEngine *chromilla_engine_create(int view_w, int view_h, const ChromillaEngineCallbacks *cb);
void chromilla_engine_destroy(ChromillaEngine *eng);

void chromilla_engine_resize(ChromillaEngine *eng, int view_w, int view_h);

void chromilla_engine_load_url(ChromillaEngine *eng, const char *url_utf8);
void chromilla_engine_load_home(ChromillaEngine *eng);
void chromilla_engine_go_back(ChromillaEngine *eng);
void chromilla_engine_go_forward(ChromillaEngine *eng);
void chromilla_engine_reload(ChromillaEngine *eng);
void chromilla_engine_stop(ChromillaEngine *eng);

int chromilla_engine_can_go_back(ChromillaEngine *eng);
int chromilla_engine_can_go_forward(ChromillaEngine *eng);
int chromilla_engine_is_loading(ChromillaEngine *eng);
double chromilla_engine_progress(ChromillaEngine *eng);

void chromilla_engine_mouse_down(ChromillaEngine *eng, int x, int y, int click_count, unsigned modifiers);
void chromilla_engine_mouse_up(ChromillaEngine *eng, int x, int y, int click_count, unsigned modifiers);
void chromilla_engine_mouse_move(ChromillaEngine *eng, int x, int y, int button_down, unsigned modifiers);
void chromilla_engine_key_down(ChromillaEngine *eng, int char_code, int mac_key_code, unsigned modifiers);

void chromilla_engine_scroll_by(ChromillaEngine *eng, int dx, int dy);
void chromilla_engine_scroll_to(ChromillaEngine *eng, int x, int y);
void chromilla_engine_get_scroll(ChromillaEngine *eng, int *scroll_y, int *content_h, int *view_h);

void chromilla_engine_set_adblock(ChromillaEngine *eng, int enabled);
int chromilla_engine_get_adblock(ChromillaEngine *eng);
unsigned chromilla_engine_blocked_count(ChromillaEngine *eng);

void chromilla_engine_set_js_enabled(ChromillaEngine *eng, int enabled);
int chromilla_engine_get_js_enabled(ChromillaEngine *eng);
void chromilla_engine_clear_cookies(ChromillaEngine *eng);

/* Pump Open Transport networking + WebKit RunLoop timers/work. Returns active network count. */
int chromilla_engine_pump(ChromillaEngine *eng);

int chromilla_engine_is_dirty(ChromillaEngine *eng);

/* Paint dirty WebKit viewport region into caller's ARGB32 buffer (0xAARRGGBB on PPC32 BE).
 * Writes painted rect into out_x/y/w/h (if non-NULL). Returns 1 if painted, 0 if clean. */
int chromilla_engine_paint(ChromillaEngine *eng, uint8_t *argb_buf, int stride_bytes,
                           int *out_x, int *out_y, int *out_w, int *out_h);

/* Upload-friendly diagnostic snapshot string (current URL, title, scroll, blocked count). */
void chromilla_engine_get_page_info(ChromillaEngine *eng, char *out, int out_cap);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_ENGINE_H */
