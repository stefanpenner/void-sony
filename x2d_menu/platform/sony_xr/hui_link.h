#ifndef HUI_LINK_H
#define HUI_LINK_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "hui_state.h"
#include "hui_gfx.h"

/*
 * hui_link.h — Unified RAM-only LAN substrate for VoidSony (HTTP/1.1 + SSE + MJPEG).
 *
 * Powers BOTH:
 *   1. Instant Phone / Laptop Remote Control (REST + 20 Hz SSE telemetry + MJPEG live view
 *      + strictly O_RDONLY photo gallery + QR pairing URL).
 *   2. Dev C99 UI Hot-Reload (POST /api/dev/reload with SHA-256 + forbidden-token audit
 *      + atomic UI-thread swap).
 *
 * Safety:
 *   - Strictly RAM-only (/tmp_wbshd for staged dev UI modules, O_RDONLY only for DCIM media).
 *   - OFF by default; gated by a per-session random bearer token.
 *   - Background socket thread NEVER touches appFw.so or libObj.so directly; commands and
 *     hot-reload payloads are queued and drained strictly on the camera's UI thread.
 */

#define HUI_LINK_DEFAULT_PORT      4242
#define HUI_LINK_MAX_TOKEN_LEN     32
#define HUI_LINK_MAX_URL_LEN       96
#define HUI_LINK_MAX_UI_BYTES      (512 * 1024)
#define HUI_LINK_CMD_QUEUE_CAP     32
#define HUI_LINK_UI_ABI_V1         0x56535531u /* "VSU1" */

/* Pure-C99 hot-swappable UI module vtable (resolved via dlsym("hui_ui_entry_v1")) */
typedef struct {
    uint32_t abi_version;
    uint32_t struct_size;
    void (*render)(const hui_state_t *st, hui_pixel_t *fb_argb8888);
    bool (*handle_event)(hui_state_t *st, hui_event_t ev);
    void (*tick_timers)(hui_state_t *st);
} hui_ui_api_v1_t;

typedef const hui_ui_api_v1_t *(*hui_ui_entry_fn_t)(void);

/* Remote command kinds queued from LAN -> drained strictly on camera UI thread */
typedef enum {
    HUI_LCMD_NONE = 0,
    HUI_LCMD_STEP_SETTING,   /* arg0 = hui_setting_id_t, arg1 = delta */
    HUI_LCMD_SET_SETTING,    /* arg0 = hui_setting_id_t, arg1 = value */
    HUI_LCMD_EVENT,          /* arg0 = hui_event_type_t */
    HUI_LCMD_TOUCH,          /* arg0 = kind (0=down,1=move,2=up), arg1 = x, arg2 = y */
    HUI_LCMD_SET_LAYOUT,     /* arg0 = hui_layout_mode_t */
    HUI_LCMD_SET_THEME,      /* arg0 = hui_theme_t */
    HUI_LCMD_CAPTURE,        /* arg0 = 0 (full shutter), 1 (half-press AF) */
    HUI_LCMD_REC_TOGGLE,     /* Movie REC start/stop */
    HUI_LCMD_PLAYBACK_TOGGLE,/* Playback toggle */
    HUI_LCMD_FOCUS_PULL      /* arg0 = 0..4 (Mark A, Pull->A, Inf, Bracket, Cancel) */
} hui_link_cmd_kind_t;

typedef struct {
    hui_link_cmd_kind_t kind;
    int32_t             arg0;
    int32_t             arg1;
    int32_t             arg2;
} hui_link_cmd_t;

/* Optional live-view JPEG provider callback (called on socket thread; returns JPEG byte len or 0) */
typedef size_t (*hui_link_jpeg_cb_t)(void *ctx, uint8_t *out_buf, size_t out_cap);

/* Optional dev hot-reload validator/loader callback (runs on UI thread on drain) */
typedef bool (*hui_link_reload_cb_t)(void *ctx, const char *staged_path, const char *sha256_hex);

/* Host configuration passed to hui_link_start() */
typedef struct {
    uint16_t             port;              /* Default 4242 if 0 */
    bool                 allow_dev_reload;  /* False by default; true ONLY for dev sessions */
    const char          *token_override;    /* Optional fixed token (for tests); NULL = random */
    const char          *model_name;        /* e.g. "Sony a1 II" */
    const char          *model_code;        /* e.g. "ILCE-1M2" */
    const char          *firmware;          /* e.g. "4.00" */
    const char          *stage_dir;         /* RAM disk dir, e.g. "/tmp_wbshd" */
    const char          *media_dir;         /* Optional O_RDONLY DCIM root, e.g. "/mnt/slot1/DCIM" */
    const char          *wasm_path;         /* Optional O_RDONLY path to hui_menu.wasm for GET /hui_menu.wasm */
    hui_link_jpeg_cb_t   live_jpeg_cb;      /* Optional live-view MJPEG frame producer */
    void                *live_jpeg_ctx;
    hui_link_reload_cb_t reload_cb;         /* Optional UI-thread hot-reload handler */
    void                *reload_ctx;
} hui_link_config_t;

typedef struct hui_link_server hui_link_server_t;

/* Lifecycle (all safe to call from main/UI thread) */
hui_link_server_t *hui_link_start(const hui_link_config_t *cfg);
void               hui_link_stop(hui_link_server_t *srv);
bool               hui_link_is_running(const hui_link_server_t *srv);

/* Pairing info for LCD QR code & status readout */
uint16_t    hui_link_port(const hui_link_server_t *srv);
const char *hui_link_token(const hui_link_server_t *srv);
const char *hui_link_url(const hui_link_server_t *srv);      /* "http://<ip>:<port>/#t=<token>" */
const char *hui_link_ui_sha(const hui_link_server_t *srv);   /* Active hot-reloaded UI SHA-256 */
void        hui_link_set_ui_sha(hui_link_server_t *srv, const char *sha_hex);

/* UI-thread bridge: publish latest state snapshot & drain queued remote commands/reloads */
void hui_link_publish_state(hui_link_server_t *srv, const hui_state_t *st,
                            bool recording, bool playback, uint32_t shot_count);
int  hui_link_drain_cmds(hui_link_server_t *srv, hui_link_cmd_t *out_cmds, int max_cmds);
bool hui_link_apply_pending_reload(hui_link_server_t *srv);

/* Helper: apply a drained hui_link_cmd_t directly to a hui_state_t (shared by camera & simulator) */
void hui_link_apply_cmd_to_state(hui_state_t *st, const hui_link_cmd_t *cmd);

/* Built-in SHA-256 & safety audit helper (verifies zero AGENTS.md forbidden tokens) */
void hui_link_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);
bool hui_link_audit_payload(const uint8_t *data, size_t len);

#endif /* HUI_LINK_H */
