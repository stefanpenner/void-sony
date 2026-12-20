/*
 * hui_link_tcb.c — Minimal, Zero-Heap, Single-Thread Camera Network TCB (VLK1).
 *
 * Locked post-Astra spec: docs/specs/VOIDSONY_LINK_TCB_SPEC.md
 * Reviewable line-by-line in ~10 minutes:
 *   - 0 malloc/calloc/realloc/free, 0 VLAs, 0 filesystem writes, 0 floating-point.
 *   - 1 static joinable poll() worker, max 1 active + 1 pre-auth candidate socket.
 *   - Serialized lifecycle state machine (OFF/STARTING/RUNNING/STOPPING/SHUTDOWN).
 *   - Explicit little-endian fixed frames: HELLO=24B, CMD=24B, STATE=48B.
 *   - Stop-and-wait backpressure, immutable TX buffer, absolute monotonic deadlines.
 *   - Authenticated takeover on Wi-Fi drop; invalid candidate never disturbs active.
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1

#include "hui_link_tcb.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ---- Explicit Little-Endian Wire Codec (W01-W06, zero struct padding) ---- */

static inline void put_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}
static inline void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}
static inline uint16_t get_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline bool magic_ok(const uint8_t *p) {
    return p[0] == 'V' && p[1] == 'L' && p[2] == 'K' && p[3] == '1';
}

void vlk_encode_hello(uint8_t out[VLK_HELLO_BYTES], const uint8_t token[VLK_TOKEN_BYTES]) {
    out[0] = 'V'; out[1] = 'L'; out[2] = 'K'; out[3] = '1';
    put_u16(out + 4, VLK_PROTO_VER);
    put_u16(out + 6, VLK_KIND_HELLO);
    memcpy(out + 8, token, VLK_TOKEN_BYTES);
}

bool vlk_decode_hello(const uint8_t in[VLK_HELLO_BYTES], uint8_t out_token[VLK_TOKEN_BYTES]) {
    if (!magic_ok(in)) return false;
    if (get_u16(in + 4) != VLK_PROTO_VER || get_u16(in + 6) != VLK_KIND_HELLO) return false;
    memcpy(out_token, in + 8, VLK_TOKEN_BYTES);
    return true;
}

void vlk_encode_cmd(uint8_t out[VLK_CMD_BYTES], const vlk_cmd_t *cmd) {
    out[0] = 'V'; out[1] = 'L'; out[2] = 'K'; out[3] = '1';
    put_u16(out + 4, VLK_PROTO_VER);
    put_u16(out + 6, VLK_KIND_CMD);
    put_u32(out + 8, cmd->seq);
    put_u16(out + 12, cmd->op);
    put_u16(out + 14, 0u);
    put_u32(out + 16, (uint32_t)cmd->arg0);
    put_u32(out + 20, (uint32_t)cmd->arg1);
}

bool vlk_decode_cmd(const uint8_t in[VLK_CMD_BYTES], vlk_cmd_t *out) {
    if (!magic_ok(in)) return false;
    if (get_u16(in + 4) != VLK_PROTO_VER || get_u16(in + 6) != VLK_KIND_CMD) return false;
    uint32_t seq = get_u32(in + 8);
    uint16_t resv = get_u16(in + 14);
    if (seq == 0u || resv != 0u) return false;
    out->seq  = seq;
    out->op   = get_u16(in + 12);
    out->arg0 = (int32_t)get_u32(in + 16);
    out->arg1 = (int32_t)get_u32(in + 20);
    return true;
}

void vlk_encode_state(uint8_t out[VLK_STATE_BYTES], uint32_t ack_seq,
                      vlk_result_t res, const vlk_telemetry_t *t) {
    memset(out, 0, VLK_STATE_BYTES);
    out[0] = 'V'; out[1] = 'L'; out[2] = 'K'; out[3] = '1';
    put_u16(out + 4, VLK_PROTO_VER);
    put_u16(out + 6, VLK_KIND_STATE);
    put_u32(out + 8, ack_seq);
    put_u32(out + 12, t->body_tag);
    put_u32(out + 16, t->fw_ver);
    out[20] = (uint8_t)res;
    out[21] = t->battery;
    out[22] = t->mode;
    out[23] = 0u;
    put_u16(out + 24, t->valid_mask);
    put_u16(out + 26, (uint16_t)t->shutter_idx);
    put_u16(out + 28, (uint16_t)t->aperture_idx);
    put_u16(out + 30, (uint16_t)t->lens_f_min);
    put_u16(out + 32, (uint16_t)t->lens_f_max);
    put_u16(out + 34, (uint16_t)t->wb_kelvin_idx);
    put_u16(out + 36, t->focus_pos);
    put_u16(out + 38, (uint16_t)t->lcd_bright);
}

bool vlk_decode_state(const uint8_t in[VLK_STATE_BYTES], uint32_t *out_ack_seq,
                      vlk_result_t *out_res, vlk_telemetry_t *t) {
    if (!magic_ok(in)) return false;
    if (get_u16(in + 4) != VLK_PROTO_VER || get_u16(in + 6) != VLK_KIND_STATE) return false;
    if (in[23] != 0u) return false;
    for (int i = 40; i < 48; ++i) {
        if (in[i] != 0u) return false;
    }
    if (in[20] > (uint8_t)VLK_RES_UNAVAILABLE) return false;
    *out_ack_seq     = get_u32(in + 8);
    *out_res         = (vlk_result_t)in[20];
    t->body_tag      = get_u32(in + 12);
    t->fw_ver        = get_u32(in + 16);
    t->battery       = in[21];
    t->mode          = in[22];
    t->valid_mask    = get_u16(in + 24);
    t->shutter_idx   = (int16_t)get_u16(in + 26);
    t->aperture_idx  = (int16_t)get_u16(in + 28);
    t->lens_f_min    = (int16_t)get_u16(in + 30);
    t->lens_f_max    = (int16_t)get_u16(in + 32);
    t->wb_kelvin_idx = (int16_t)get_u16(in + 34);
    t->focus_pos     = get_u16(in + 36);
    t->lcd_bright    = (int16_t)get_u16(in + 38);
    return true;
}

/* ---- Static Zero-Heap TCB Runtime State ---- */

typedef enum {
    TCB_OFF      = 0,
    TCB_STARTING = 1,
    TCB_RUNNING  = 2,
    TCB_STOPPING = 3,
    TCB_SHUTDOWN = 4
} tcb_phase_t;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t  cv;
    tcb_phase_t     phase;
    bool            shutdown_req;
    int             stop_req;

    vlk_config_t    cfg;
    int             listen_fd;
    uint16_t        bound_port;
    pthread_t       worker;
    bool            worker_alive;

    uint8_t         token[VLK_TOKEN_BYTES];
    char            url[VLK_URL_CAP];
} vlk_tcb_t;

static vlk_tcb_t g_tcb = {
    .mu           = PTHREAD_MUTEX_INITIALIZER,
    .cv           = PTHREAD_COND_INITIALIZER,
    .phase        = TCB_OFF,
    .shutdown_req = false,
    .stop_req     = 0,
    .listen_fd    = -1,
    .bound_port   = 0,
    .worker_alive = false
};

static uint64_t tcb_now_ms(const vlk_config_t *cfg) {
    if (cfg && cfg->now_ms) return cfg->now_ms(cfg->ctx);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static bool tcb_read_entropy(const vlk_config_t *cfg, uint8_t out[VLK_TOKEN_BYTES]) {
    if (cfg && cfg->fill_random) return cfg->fill_random(cfg->ctx, out);
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return false;
    size_t got = 0;
    while (got < VLK_TOKEN_BYTES) {
        ssize_t n = read(fd, out + got, VLK_TOKEN_BYTES - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            close(fd);
            memset(out, 0, VLK_TOKEN_BYTES);
            return false;
        }
        got += (size_t)n;
    }
    close(fd);
    return true;
}

static bool ct_eq16(const uint8_t a[16], const uint8_t b[16]) {
    uint8_t diff = 0u;
    for (int i = 0; i < 16; ++i) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0u;
}

static bool set_nonblock_and_opts(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return false;
    int one = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    return true;
}

static void detect_lan_ip(char out[48], bool loopback_only) {
    snprintf(out, 48, "127.0.0.1");
    if (loopback_only) return;
    struct ifaddrs *ifap = NULL;
    if (getifaddrs(&ifap) != 0 || !ifap) return;
    for (struct ifaddrs *ifa = ifap; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
        uint32_t ip = ntohl(sin->sin_addr.s_addr);
        if ((ip >> 24) == 127u || (ip >> 16) == 0xA9FEu) continue;
        char buf[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
            snprintf(out, 48, "%s", buf);
            break;
        }
    }
    freeifaddrs(ifap);
}

/* ---- Single-Thread Nonblocking poll() Worker (N01-N15, R01-R10) ---- */

static void *tcb_worker_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&g_tcb.mu);
    const vlk_config_t cfg = g_tcb.cfg;
    const int listen_fd = g_tcb.listen_fd;
    uint8_t tok[VLK_TOKEN_BYTES];
    memcpy(tok, g_tcb.token, VLK_TOKEN_BYTES);
    pthread_mutex_unlock(&g_tcb.mu);

    int      active_fd = -1;
    uint8_t  active_rx[VLK_CMD_BYTES];
    size_t   active_rx_used = 0;
    uint64_t active_rx_deadline = 0;

    uint8_t  active_tx[VLK_STATE_BYTES];
    size_t   active_tx_len = 0;
    size_t   active_tx_sent = 0;
    uint64_t active_tx_deadline = 0;

    int      cand_fd = -1;
    uint8_t  cand_rx[VLK_HELLO_BYTES];
    size_t   cand_rx_used = 0;
    uint64_t cand_deadline = 0;

    while (!__atomic_load_n(&g_tcb.stop_req, __ATOMIC_ACQUIRE)) {
        uint64_t now = tcb_now_ms(&cfg);

        /* Enforce absolute deadlines (N09, N10 — never extended by partial bytes) */
        if (cand_fd >= 0 && now >= cand_deadline) {
            close(cand_fd); cand_fd = -1; cand_rx_used = 0; cand_deadline = 0;
        }
        if (active_fd >= 0 && active_rx_used > 0 && now >= active_rx_deadline) {
            close(active_fd); active_fd = -1; active_rx_used = 0; active_tx_len = 0; active_tx_sent = 0;
        }
        if (active_fd >= 0 && active_tx_sent < active_tx_len && now >= active_tx_deadline) {
            close(active_fd); active_fd = -1; active_rx_used = 0; active_tx_len = 0; active_tx_sent = 0;
        }

        /* Build bounded poll set (max 3 fds; listener omitted while candidate occupied -> N11) */
        struct pollfd pfds[3];
        int nfds = 0;
        int idx_listen = -1, idx_cand = -1, idx_active = -1;

        if (cand_fd < 0) {
            idx_listen = nfds;
            pfds[nfds].fd = listen_fd; pfds[nfds].events = POLLIN; pfds[nfds].revents = 0;
            nfds++;
        }
        if (cand_fd >= 0) {
            idx_cand = nfds;
            pfds[nfds].fd = cand_fd; pfds[nfds].events = POLLIN; pfds[nfds].revents = 0;
            nfds++;
        }
        if (active_fd >= 0) {
            short ev = 0;
            if (active_tx_sent < active_tx_len) ev |= POLLOUT; /* N12 + W09 stop-and-wait */
            else ev |= POLLIN;
            idx_active = nfds;
            pfds[nfds].fd = active_fd; pfds[nfds].events = ev; pfds[nfds].revents = 0;
            nfds++;
        }

        /* Compute bounded poll timeout <= 25ms and <= nearest deadline (N15) */
        int timeout_ms = (int)VLK_POLL_MAX_MS;
        uint64_t next_dl = 0;
        if (cand_fd >= 0 && cand_deadline > 0) next_dl = cand_deadline;
        if (active_fd >= 0 && active_rx_used > 0 && active_rx_deadline > 0 &&
            (next_dl == 0 || active_rx_deadline < next_dl)) next_dl = active_rx_deadline;
        if (active_fd >= 0 && active_tx_sent < active_tx_len && active_tx_deadline > 0 &&
            (next_dl == 0 || active_tx_deadline < next_dl)) next_dl = active_tx_deadline;
        if (next_dl > 0) {
            uint64_t rem = (next_dl > now) ? (next_dl - now) : 0u;
            if (rem < (uint64_t)timeout_ms) timeout_ms = (int)rem;
        }

        int pr = poll(pfds, (nfds_t)nfds, timeout_ms);
        if (pr <= 0) continue;
        now = tcb_now_ms(&cfg);

        /* 1. Accept at most 1 pre-auth candidate per tick */
        if (idx_listen >= 0 && (pfds[idx_listen].revents & POLLIN)) {
            int cfd = accept(listen_fd, NULL, NULL);
            if (cfd >= 0) {
                if (!set_nonblock_and_opts(cfd)) {
                    close(cfd);
                } else {
                    cand_fd       = cfd;
                    cand_rx_used  = 0;
                    cand_deadline = now + VLK_DEADLINE_MS;
                    continue; /* N14: topology changed -> rebuild poll set */
                }
            }
        }

        /* 2. Service candidate authentication (always serviceable even if active is stalled -> N13) */
        if (idx_cand >= 0 && (pfds[idx_cand].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL))) {
            ssize_t n = recv(cand_fd, cand_rx + cand_rx_used, VLK_HELLO_BYTES - cand_rx_used, 0);
            if (n > 0) {
                cand_rx_used += (size_t)n;
                if (cand_rx_used == VLK_HELLO_BYTES) {
                    uint8_t got_tok[VLK_TOKEN_BYTES];
                    bool auth = vlk_decode_hello(cand_rx, got_tok) && ct_eq16(got_tok, tok);
                    memset(got_tok, 0, sizeof(got_tok));
                    if (!auth) {
                        /* A06: invalid candidate never affects active client */
                        close(cand_fd); cand_fd = -1; cand_rx_used = 0; cand_deadline = 0;
                    } else {
                        /* A07/A09/N14: authenticated takeover -> discard old active, promote candidate */
                        if (active_fd >= 0) close(active_fd);
                        active_fd          = cand_fd;
                        active_rx_used     = 0;
                        active_rx_deadline = 0;
                        cand_fd            = -1;
                        cand_rx_used       = 0;
                        cand_deadline      = 0;

                        vlk_telemetry_t tel;
                        memset(&tel, 0, sizeof(tel));
                        if (cfg.sample_state) cfg.sample_state(cfg.ctx, &tel);
                        vlk_encode_state(active_tx, 0u, VLK_RES_OK, &tel);
                        active_tx_len      = VLK_STATE_BYTES;
                        active_tx_sent     = 0;
                        active_tx_deadline = now + VLK_DEADLINE_MS;
                    }
                    continue; /* N14: topology changed -> rebuild poll set */
                }
            } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                close(cand_fd); cand_fd = -1; cand_rx_used = 0; cand_deadline = 0;
                continue;
            }
        }

        /* 3. Service active client TX (immutable frame) or RX (stop-and-wait) */
        if (idx_active >= 0) {
            short re = pfds[idx_active].revents;
            if (re & (POLLERR | POLLHUP | POLLNVAL)) {
                close(active_fd); active_fd = -1; active_rx_used = 0; active_tx_len = 0; active_tx_sent = 0;
                continue;
            }
            if (active_tx_sent < active_tx_len && (re & POLLOUT)) {
                ssize_t n = send(active_fd, active_tx + active_tx_sent, active_tx_len - active_tx_sent,
#ifdef MSG_NOSIGNAL
                                 MSG_NOSIGNAL
#else
                                 0
#endif
                );
                if (n > 0) {
                    active_tx_sent += (size_t)n;
                    if (active_tx_sent == active_tx_len) {
                        active_tx_len = 0;
                        active_tx_sent = 0;
                        active_tx_deadline = 0;
                    }
                } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                    close(active_fd); active_fd = -1; active_rx_used = 0; active_tx_len = 0; active_tx_sent = 0;
                }
                continue;
            }
            if (active_tx_sent == active_tx_len && (re & POLLIN)) {
                ssize_t n = recv(active_fd, active_rx + active_rx_used, VLK_CMD_BYTES - active_rx_used, 0);
                if (n > 0) {
                    if (active_rx_used == 0) active_rx_deadline = now + VLK_DEADLINE_MS;
                    active_rx_used += (size_t)n;
                    if (active_rx_used == VLK_CMD_BYTES) {
                        vlk_cmd_t cmd;
                        bool valid = vlk_decode_cmd(active_rx, &cmd);
                        active_rx_used = 0;
                        active_rx_deadline = 0;
                        if (!valid) {
                            /* W05/W06: malformed CMD frame -> disconnect cleanly */
                            close(active_fd); active_fd = -1; active_tx_len = 0; active_tx_sent = 0;
                            continue;
                        }
                        vlk_result_t res = cfg.exec_cmd ? cfg.exec_cmd(cfg.ctx, &cmd) : VLK_RES_UNSUPPORTED;
                        vlk_telemetry_t tel;
                        memset(&tel, 0, sizeof(tel));
                        if (cfg.sample_state) cfg.sample_state(cfg.ctx, &tel);
                        vlk_encode_state(active_tx, cmd.seq, res, &tel);
                        active_tx_len      = VLK_STATE_BYTES;
                        active_tx_sent     = 0;
                        active_tx_deadline = tcb_now_ms(&cfg) + VLK_DEADLINE_MS;
                    }
                } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                    close(active_fd); active_fd = -1; active_rx_used = 0; active_tx_len = 0; active_tx_sent = 0;
                }
            }
        }
    }

    if (cand_fd >= 0) close(cand_fd);
    if (active_fd >= 0) close(active_fd);
    memset(tok, 0, sizeof(tok));
    return NULL;
}

/* ---- Serialized Lifecycle State Machine (A01-A13, R01, R11) ---- */

void hui_link_tcb_reset_for_init(void) {
    pthread_mutex_lock(&g_tcb.mu);
    while (g_tcb.phase == TCB_STARTING || g_tcb.phase == TCB_STOPPING) {
        pthread_cond_wait(&g_tcb.cv, &g_tcb.mu);
    }
    if (g_tcb.phase == TCB_SHUTDOWN) {
        g_tcb.phase = TCB_OFF;
    }
    g_tcb.shutdown_req = false;
    pthread_mutex_unlock(&g_tcb.mu);
}

bool hui_link_tcb_start(const vlk_config_t *cfg) {
    if (!cfg || !cfg->exec_cmd || !cfg->sample_state) return false;

    pthread_mutex_lock(&g_tcb.mu);
    while (g_tcb.phase == TCB_STARTING || g_tcb.phase == TCB_STOPPING) {
        pthread_cond_wait(&g_tcb.cv, &g_tcb.mu);
    }
    if (g_tcb.phase == TCB_RUNNING) {
        pthread_mutex_unlock(&g_tcb.mu);
        return true;
    }
    if (g_tcb.phase == TCB_SHUTDOWN || g_tcb.shutdown_req) {
        pthread_mutex_unlock(&g_tcb.mu);
        return false;
    }
    g_tcb.phase = TCB_STARTING;
    pthread_mutex_unlock(&g_tcb.mu);

    /* Transactional resource acquisition outside lock (R11) */
    uint8_t tok[VLK_TOKEN_BYTES];
    int lfd = -1;
    uint16_t bport = 0;
    char url[VLK_URL_CAP];
    url[0] = '\0';

    if (!tcb_read_entropy(cfg, tok)) goto fail;

    lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) goto fail;
    int one = 1;
    (void)setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (!set_nonblock_and_opts(lfd)) goto fail;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(cfg->loopback_only ? INADDR_LOOPBACK : INADDR_ANY);
    addr.sin_port        = htons(cfg->port);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(lfd, 4) != 0) goto fail;

    socklen_t alen = sizeof(addr);
    bport = (getsockname(lfd, (struct sockaddr *)&addr, &alen) == 0) ? ntohs(addr.sin_port) : cfg->port;

    char ip[48];
    detect_lan_ip(ip, cfg->loopback_only);
    static const char hex[] = "0123456789abcdef";
    char hex_tok[33];
    for (int i = 0; i < 16; ++i) {
        hex_tok[i * 2]     = hex[tok[i] >> 4];
        hex_tok[i * 2 + 1] = hex[tok[i] & 0xFu];
    }
    hex_tok[32] = '\0';
    snprintf(url, sizeof(url), "vlk://%s:%u#%s", ip, (unsigned)bport, hex_tok);
    memset(hex_tok, 0, sizeof(hex_tok));

    /* Recheck cancellation BEFORE spawning worker (A13: shutdown always beats start!) */
    pthread_mutex_lock(&g_tcb.mu);
    if (g_tcb.shutdown_req || g_tcb.phase != TCB_STARTING) {
        pthread_mutex_unlock(&g_tcb.mu);
        goto fail;
    }
    g_tcb.cfg        = *cfg;
    g_tcb.listen_fd  = lfd;
    g_tcb.bound_port = bport;
    memcpy(g_tcb.token, tok, VLK_TOKEN_BYTES);
    memcpy(g_tcb.url, url, sizeof(url));
    __atomic_store_n(&g_tcb.stop_req, 0, __ATOMIC_RELEASE);

    if (pthread_create(&g_tcb.worker, NULL, tcb_worker_main, NULL) != 0) {
        g_tcb.listen_fd = -1;
        g_tcb.bound_port = 0;
        memset(g_tcb.token, 0, VLK_TOKEN_BYTES);
        g_tcb.url[0] = '\0';
        g_tcb.phase = g_tcb.shutdown_req ? TCB_SHUTDOWN : TCB_OFF;
        pthread_cond_broadcast(&g_tcb.cv);
        pthread_mutex_unlock(&g_tcb.mu);
        close(lfd);
        memset(tok, 0, sizeof(tok));
        return false;
    }
    g_tcb.worker_alive = true;
    g_tcb.phase        = TCB_RUNNING;
    pthread_cond_broadcast(&g_tcb.cv);
    pthread_mutex_unlock(&g_tcb.mu);
    memset(tok, 0, sizeof(tok));
    return true;

fail:
    if (lfd >= 0) close(lfd);
    memset(tok, 0, sizeof(tok));
    pthread_mutex_lock(&g_tcb.mu);
    if (g_tcb.phase == TCB_STARTING) {
        g_tcb.phase = g_tcb.shutdown_req ? TCB_SHUTDOWN : TCB_OFF;
        pthread_cond_broadcast(&g_tcb.cv);
    }
    pthread_mutex_unlock(&g_tcb.mu);
    return false;
}

static void tcb_stop_impl(bool terminal_shutdown) {
    pthread_mutex_lock(&g_tcb.mu);
    if (terminal_shutdown) g_tcb.shutdown_req = true;
    for (;;) {
        if (g_tcb.phase == TCB_STARTING || g_tcb.phase == TCB_STOPPING) {
            pthread_cond_wait(&g_tcb.cv, &g_tcb.mu);
            continue;
        }
        if (g_tcb.phase == TCB_OFF) {
            if (g_tcb.shutdown_req) g_tcb.phase = TCB_SHUTDOWN;
            pthread_cond_broadcast(&g_tcb.cv);
            pthread_mutex_unlock(&g_tcb.mu);
            return;
        }
        if (g_tcb.phase == TCB_SHUTDOWN) {
            pthread_mutex_unlock(&g_tcb.mu);
            return;
        }
        /* TCB_RUNNING -> claim teardown */
        g_tcb.phase = TCB_STOPPING;
        __atomic_store_n(&g_tcb.stop_req, 1, __ATOMIC_RELEASE);
        pthread_t w = g_tcb.worker;
        bool alive = g_tcb.worker_alive;
        g_tcb.worker_alive = false;
        int lfd = g_tcb.listen_fd;
        g_tcb.bound_port = 0;
        g_tcb.url[0] = '\0';
        pthread_mutex_unlock(&g_tcb.mu);

        if (alive) pthread_join(w, NULL);
        if (lfd >= 0) close(lfd);

        pthread_mutex_lock(&g_tcb.mu);
        g_tcb.listen_fd = -1;
        memset(g_tcb.token, 0, VLK_TOKEN_BYTES);
        g_tcb.phase = g_tcb.shutdown_req ? TCB_SHUTDOWN : TCB_OFF;
        pthread_cond_broadcast(&g_tcb.cv);
        pthread_mutex_unlock(&g_tcb.mu);
        return;
    }
}

void hui_link_tcb_stop(void)     { tcb_stop_impl(false); }
void hui_link_tcb_shutdown(void) { tcb_stop_impl(true); }

bool hui_link_tcb_is_running(void) {
    pthread_mutex_lock(&g_tcb.mu);
    bool r = (g_tcb.phase == TCB_RUNNING);
    pthread_mutex_unlock(&g_tcb.mu);
    return r;
}

uint16_t hui_link_tcb_port(void) {
    pthread_mutex_lock(&g_tcb.mu);
    uint16_t p = (g_tcb.phase == TCB_RUNNING) ? g_tcb.bound_port : 0u;
    pthread_mutex_unlock(&g_tcb.mu);
    return p;
}

bool hui_link_tcb_get_token(uint8_t out[VLK_TOKEN_BYTES]) {
    if (!out) return false;
    pthread_mutex_lock(&g_tcb.mu);
    bool ok = (g_tcb.phase == TCB_RUNNING);
    if (ok) memcpy(out, g_tcb.token, VLK_TOKEN_BYTES);
    pthread_mutex_unlock(&g_tcb.mu);
    return ok;
}

bool hui_link_tcb_get_url(char out[VLK_URL_CAP]) {
    if (!out) return false;
    pthread_mutex_lock(&g_tcb.mu);
    bool ok = (g_tcb.phase == TCB_RUNNING && g_tcb.url[0] != '\0');
    if (ok) memcpy(out, g_tcb.url, VLK_URL_CAP);
    pthread_mutex_unlock(&g_tcb.mu);
    return ok;
}
