#ifndef HUI_LINK_TCB_H
#define HUI_LINK_TCB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * hui_link_tcb.h — Minimal, Zero-Heap, Single-Thread Camera Network TCB (VLK1).
 *
 * Locked post-Astra spec: docs/specs/VOIDSONY_LINK_TCB_SPEC.md
 * - Zero application heap allocation (0 malloc/calloc/free).
 * - Zero filesystem writes (only 16-byte /dev/urandom read on OFF->ON).
 * - Zero UI/GRM/xr_lock dependencies (pure typed vlk_ops_t boundary).
 * - Fixed binary frames: HELLO = 24 B, CMD = 24 B, STATE = 48 B.
 */

#define VLK_DEFAULT_PORT   4242u
#define VLK_PROTO_VER      1u
#define VLK_HELLO_BYTES    24u
#define VLK_CMD_BYTES      24u
#define VLK_STATE_BYTES    48u
#define VLK_TOKEN_BYTES    16u
#define VLK_URL_CAP        96u
#define VLK_DEADLINE_MS    3000u
#define VLK_POLL_MAX_MS    25u

/* Wire message kinds */
#define VLK_KIND_HELLO     1u
#define VLK_KIND_CMD       2u
#define VLK_KIND_STATE     3u

/* Native command opcodes (no emulated SET-via-STEP!) */
#define VLK_OP_PING          0u
#define VLK_OP_STEP_RELATIVE 1u
#define VLK_OP_SET_ABSOLUTE  2u

/* Explicit allowlisted native target IDs */
#define VLK_TGT_SHUTTER       0  /* relative step */
#define VLK_TGT_APERTURE      1  /* relative step (requires valid ordered lens bounds) */
#define VLK_TGT_ISO           2  /* relative step */
#define VLK_TGT_EV            3  /* relative step */
#define VLK_TGT_WB_MODE       4  /* relative step */
#define VLK_TGT_AF_AREA       5  /* relative step */
#define VLK_TGT_CREATIVE_LOOK 6  /* relative step */
#define VLK_TGT_WB_KELVIN     16 /* absolute set [0..74] */
#define VLK_TGT_FOCUS_ABS     17 /* absolute set [0..65535] */

/* Explicit command result codes */
typedef enum {
    VLK_RES_OK          = 0,
    VLK_RES_BUSY        = 1,
    VLK_RES_UNSUPPORTED = 2,
    VLK_RES_INVALID     = 3,
    VLK_RES_UNAVAILABLE = 4
} vlk_result_t;

/* Explicit validity bitmask for authoritative hardware telemetry in STATE */
#define VLK_VALID_BATTERY     (1u << 0)
#define VLK_VALID_MODE        (1u << 1)
#define VLK_VALID_SHUTTER     (1u << 2)
#define VLK_VALID_APERTURE    (1u << 3)
#define VLK_VALID_LENS_BOUNDS (1u << 4)
#define VLK_VALID_WB_KELVIN   (1u << 5)
#define VLK_VALID_FOCUS_POS   (1u << 6)
#define VLK_VALID_LCD_BRIGHT  (1u << 7)

typedef struct {
    uint32_t seq;
    uint16_t op;
    int32_t  arg0; /* target ID */
    int32_t  arg1; /* relative delta [-12..12] or absolute value */
} vlk_cmd_t;

typedef struct {
    uint32_t body_tag;
    uint32_t fw_ver;
    uint8_t  battery;
    uint8_t  mode;         /* 0=STILL, 1=MOVIE, 2=PLAYBACK, 0xFF=UNKNOWN */
    uint16_t valid_mask;
    int16_t  shutter_idx;  /* -1 if invalid */
    int16_t  aperture_idx; /* -1 if invalid */
    int16_t  lens_f_min;   /* -1 if invalid */
    int16_t  lens_f_max;   /* -1 if invalid */
    int16_t  wb_kelvin_idx;/* -1 if invalid */
    uint16_t focus_pos;
    int16_t  lcd_bright;   /* -1 if invalid */
} vlk_telemetry_t;

/* Camera adapter boundary + optional test hooks (clock & entropy injection for mechanical verifier) */
typedef struct {
    void *ctx;
    vlk_result_t (*exec_cmd)(void *ctx, const vlk_cmd_t *cmd);
    void         (*sample_state)(void *ctx, vlk_telemetry_t *out);
    /* Optional deterministic test hooks (NULL in production -> CLOCK_MONOTONIC & /dev/urandom) */
    uint64_t     (*now_ms)(void *ctx);
    bool         (*fill_random)(void *ctx, uint8_t out[VLK_TOKEN_BYTES]);
    uint16_t      port;       /* 0 = ephemeral (tests), else VLK_DEFAULT_PORT */
    bool          loopback_only;
} vlk_config_t;

/* Pure wire codec helpers (explicit little-endian, zero struct-padding dependence) */
void vlk_encode_hello(uint8_t out[VLK_HELLO_BYTES], const uint8_t token[VLK_TOKEN_BYTES]);
bool vlk_decode_hello(const uint8_t in[VLK_HELLO_BYTES], uint8_t out_token[VLK_TOKEN_BYTES]);
void vlk_encode_cmd(uint8_t out[VLK_CMD_BYTES], const vlk_cmd_t *cmd);
bool vlk_decode_cmd(const uint8_t in[VLK_CMD_BYTES], vlk_cmd_t *out);
void vlk_encode_state(uint8_t out[VLK_STATE_BYTES], uint32_t ack_seq,
                      vlk_result_t res, const vlk_telemetry_t *tel);
bool vlk_decode_state(const uint8_t in[VLK_STATE_BYTES], uint32_t *out_ack_seq,
                      vlk_result_t *out_res, vlk_telemetry_t *out_tel);

/* Serialized lifecycle (singleton static TCB — zero heap allocation!) */
void     hui_link_tcb_reset_for_init(void); /* Call only on overlay init to clear terminal SHUTDOWN */
bool     hui_link_tcb_start(const vlk_config_t *cfg);
void     hui_link_tcb_stop(void);           /* OFF: joinable clean teardown, re-activatable */
void     hui_link_tcb_shutdown(void);       /* Terminal SHUTDOWN: beats any concurrent start */
bool     hui_link_tcb_is_running(void);
uint16_t hui_link_tcb_port(void);
bool     hui_link_tcb_get_token(uint8_t out[VLK_TOKEN_BYTES]);
bool     hui_link_tcb_get_url(char out[VLK_URL_CAP]);

#endif /* HUI_LINK_TCB_H */
