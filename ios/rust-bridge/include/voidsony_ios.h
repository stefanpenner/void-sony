#ifndef VOIDSONY_IOS_H
#define VOIDSONY_IOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VS_EMU_WIDTH      640
#define VS_EMU_HEIGHT     480
#define VS_EMU_RGBA_BYTES 1228800

typedef struct {
    bool     lan_active;
    bool     lan_connected;
    bool     menu_open;
    bool     recording;
    bool     playback;
    bool     ael;
    int32_t  theme_idx;
    int32_t  layout_idx;
    int32_t  battery_pct;
    uint32_t shots;
    uint32_t focus_pos;
    int32_t  rtt_ms;
    uint32_t pending_count;
    uint32_t ack_seq;
    char     model[64];
    char     fw[24];
    char     mode[16];
    char     shutter[24];
    char     aperture[24];
    char     iso[24];
    char     ev[24];
    char     wb[24];
    char     af[24];
    char     status_line[160];
} vs_snapshot_t;

/* Lifecycle */
void vs_init(void);
void vs_reset(void);

/* Render next 640x480 RGBA8888 frame (from live WebSocket JPEG when LAN active, else C99 emulator).
 * Returns true if framebuffer updated. */
bool vs_tick_and_copy_rgba(uint8_t *dst_rgba, size_t dst_cap);

/* Read current telemetry snapshot (works both offline & LAN-connected). */
void vs_get_snapshot(vs_snapshot_t *out);

/* LAN WebSocket connection (RFC 6455 /api/ws + /api/state + /api/media).
 * Returns true on success; on failure writes error message to err_buf. */
bool vs_lan_connect(const char *url, char *err_buf, size_t err_cap);
void vs_lan_disconnect(void);

/* Camera controls (transparently route to LAN WebSocket when connected, else local C99 emulator). */
void vs_send_event(int32_t hui_evt);
void vs_touch(int32_t phase, int32_t x, int32_t y); /* phase: 0=down, 1=move, 2=up */
void vs_step_setting(int32_t setting_id, int32_t delta);
void vs_set_theme(int32_t idx);
void vs_set_layout(int32_t idx);
void vs_shutter_half(void);
void vs_shutter_full(void);
void vs_rec_toggle(void);
void vs_af_on(void);
void vs_ael_toggle(void);
void vs_playback_toggle(void);
void vs_c_btn(int32_t c_num);
void vs_focus_abs(int32_t pos_0_to_65535);
void vs_focus_pull(int32_t action); /* 1=Mark A, 2=Pull->A, 3=Astro Inf, 4=Bracket */

/* O_RDONLY Camera Media API (returns malloc'd buffer freed via vs_free_bytes / vs_free_str). */
char    *vs_lan_list_media_json(void);
uint8_t *vs_lan_download_media(const char *filename, size_t *out_len);
void     vs_free_str(char *p);
void     vs_free_bytes(uint8_t *p, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VOIDSONY_IOS_H */
