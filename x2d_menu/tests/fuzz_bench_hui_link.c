/*
 * fuzz_bench_hui_link.c — Thorough verification, fuzzing, concurrency stress,
 * and latency/throughput benchmark suite for VoidSony Link (hui_link.c).
 *
 * Designed to run cleanly under:
 *   1. Standard -O2 (benchmarks + full functional/fuzz/stress)
 *   2. -fsanitize=address,undefined (ASan + UBSan memory & UB verification)
 *   3. -fsanitize=thread (TSan data-race verification)
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1

#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "hui_link.h"

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static uint64_t g_rng = 0x9E3779B97F4A7C15ULL;
static uint64_t xorshift64(void) {
    uint64_t x = g_rng;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng = x;
    return x * 2685821657736338717ULL;
}

static uint8_t g_bench_jpeg[45 * 1024];
static size_t g_bench_jpeg_len = 0;

static void init_bench_jpeg(void) {
    g_bench_jpeg[0] = 0xFF;
    g_bench_jpeg[1] = 0xD8;
    g_bench_jpeg[2] = 0xFF;
    g_bench_jpeg[3] = 0xE0;
    for (size_t i = 4; i + 2 < sizeof(g_bench_jpeg); ++i) {
        g_bench_jpeg[i] = (uint8_t)((i * 73u + 19u) & 0xFFu);
    }
    g_bench_jpeg[sizeof(g_bench_jpeg) - 2] = 0xFF;
    g_bench_jpeg[sizeof(g_bench_jpeg) - 1] = 0xD9;
    g_bench_jpeg_len = sizeof(g_bench_jpeg);
}

static size_t bench_jpeg_cb(void *ctx, uint8_t *out, size_t cap) {
    (void)ctx;
    if (cap < g_bench_jpeg_len) return 0;
    memcpy(out, g_bench_jpeg, g_bench_jpeg_len);
    return g_bench_jpeg_len;
}

static int g_reload_count = 0;
static char g_last_staged[256] = {0};
static bool bench_reload_cb(void *ctx, const char *staged_path, const char *sha) {
    (void)ctx;
    (void)sha;
    g_reload_count++;
    if (g_last_staged[0] && strcmp(g_last_staged, staged_path) != 0) {
        unlink(g_last_staged);
    }
    snprintf(g_last_staged, sizeof(g_last_staged), "%s", staged_path);
    return true;
}

static int tcp_connect(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    struct timeval tv = {2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static bool send_exact(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent,
#ifdef MSG_NOSIGNAL
                         MSG_NOSIGNAL
#else
                         0
#endif
        );
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static bool recv_exact_cli(int fd, uint8_t *buf, size_t len) {
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, buf + got, len - got, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

static int http_exchange(uint16_t port, const void *req, size_t req_len, char *resp, size_t cap) {
    int fd = tcp_connect(port);
    assert(fd >= 0);
    (void)send_exact(fd, req, req_len);
    size_t got = 0;
    while (got + 1 < cap) {
        ssize_t n = recv(fd, resp + got, cap - 1 - got, 0);
        if (n <= 0) break;
        got += (size_t)n;
    }
    resp[got] = '\0';
    close(fd);
    return (int)got;
}

static int ws_connect_client(uint16_t port, const char *token) {
    int fd = tcp_connect(port);
    if (fd < 0) return -1;
    char req[512];
    int n = snprintf(req, sizeof(req),
        "GET /api/ws?t=%s HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n",
        token);
    if (!send_exact(fd, req, (size_t)n)) { close(fd); return -1; }
    char hdr[512];
    size_t hlen = 0;
    while (hlen + 1 < sizeof(hdr)) {
        ssize_t r = recv(fd, hdr + hlen, 1, 0);
        if (r != 1) { close(fd); return -1; }
        hlen++;
        hdr[hlen] = '\0';
        if (hlen >= 4 && memcmp(hdr + hlen - 4, "\r\n\r\n", 4) == 0) break;
    }
    if (!strstr(hdr, "101 Switching Protocols") ||
        !strstr(hdr, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=")) {
        close(fd);
        return -1;
    }
    return fd;
}

static bool ws_send_masked(int fd, uint8_t op, const void *data, size_t len) {
    uint8_t hdr[14];
    size_t hlen = 2;
    hdr[0] = (uint8_t)(0x80u | (op & 0x0Fu));
    if (len < 126) {
        hdr[1] = (uint8_t)(0x80u | len);
    } else if (len <= 65535) {
        hdr[1] = (uint8_t)(0x80u | 126u);
        hdr[2] = (uint8_t)(len >> 8);
        hdr[3] = (uint8_t)(len & 0xFFu);
        hlen = 4;
    } else {
        return false;
    }
    const uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
    memcpy(hdr + hlen, mask, 4);
    hlen += 4;
    if (!send_exact(fd, hdr, hlen)) return false;
    if (len > 0) {
        uint8_t *tmp = (uint8_t *)malloc(len);
        if (!tmp) return false;
        const uint8_t *src = (const uint8_t *)data;
        for (size_t i = 0; i < len; ++i) tmp[i] = src[i] ^ mask[i & 3u];
        bool ok = send_exact(fd, tmp, len);
        free(tmp);
        return ok;
    }
    return true;
}

static int ws_read_one(int fd, uint8_t *out, size_t cap, size_t *out_len) {
    uint8_t h2[2];
    if (!recv_exact_cli(fd, h2, 2)) return -1;
    int op = h2[0] & 0x0Fu;
    size_t plen = h2[1] & 0x7Fu;
    if (plen == 126) {
        uint8_t ex[2];
        if (!recv_exact_cli(fd, ex, 2)) return -1;
        plen = ((size_t)ex[0] << 8) | ex[1];
    } else if (plen == 127) {
        uint8_t ex[8];
        if (!recv_exact_cli(fd, ex, 8)) return -1;
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | ex[i];
        plen = (size_t)v;
    }
    if (plen >= cap) return -1;
    if (plen > 0 && !recv_exact_cli(fd, out, plen)) return -1;
    out[plen] = '\0';
    *out_len = plen;
    return op;
}

/* ---- 1. NIST SHA-256 + Audit Scanner Verification ---- */

static void test_crypto_and_audit(void) {
    char hex[65];

    /* NIST FIPS 180-4 vectors */
    hui_link_sha256_hex((const uint8_t *)"", 0, hex);
    assert(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);

    hui_link_sha256_hex((const uint8_t *)"abc", 3, hex);
    assert(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    const char *v2 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    hui_link_sha256_hex((const uint8_t *)v2, strlen(v2), hex);
    assert(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);

    /* Exact block boundary lengths (55, 56, 63, 64, 65) */
    uint8_t block64[65];
    memset(block64, 'a', sizeof(block64));
    hui_link_sha256_hex(block64, 55, hex);
    assert(strcmp(hex, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318") == 0);
    hui_link_sha256_hex(block64, 56, hex);
    assert(strcmp(hex, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a") == 0);
    hui_link_sha256_hex(block64, 64, hex);
    assert(strcmp(hex, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb") == 0);

    /* Forbidden token audit across NUL bytes and buffer boundaries */
    assert(hui_link_audit_payload(NULL, 10) == false);
    assert(hui_link_audit_payload((const uint8_t *)"x", 0) == false);
    assert(hui_link_audit_payload((const uint8_t *)"x", HUI_LINK_MAX_UI_BYTES + 1) == false);

    static const char *const k_bad[] = {
        "ld.so.preload", "Backup_write", "mkdosfs", "uc_mkfs", "pformat",
        "/dev/nflash", "/dev/mmcb", "reboot", "poweroff", "insmod", "rmmod"
    };
    for (size_t i = 0; i < sizeof(k_bad) / sizeof(k_bad[0]); ++i) {
        const char *tok = k_bad[i];
        size_t tlen = strlen(tok);
        /* At offset 0 */
        assert(hui_link_audit_payload((const uint8_t *)tok, tlen) == false);
        /* Preceded by NUL bytes (ELF binary simulation) */
        uint8_t buf[128];
        memset(buf, 0, sizeof(buf));
        memcpy(buf + 64, tok, tlen);
        assert(hui_link_audit_payload(buf, 64 + tlen) == false);
        /* 1 byte shorter should pass */
        assert(hui_link_audit_payload((const uint8_t *)tok, tlen - 1) == true);
    }

    /* 50,000 random payload fuzz checks */
    uint8_t rbuf[512];
    for (int it = 0; it < 50000; ++it) {
        size_t len = 1 + (size_t)(xorshift64() % sizeof(rbuf));
        for (size_t j = 0; j < len; ++j) rbuf[j] = (uint8_t)(xorshift64() & 0xFFu);
        (void)hui_link_audit_payload(rbuf, len);
    }
    printf("PASS [1/5]: NIST SHA-256 vectors + 50,000 payload-audit fuzz checks\n");
}

/* ---- 2. Security, Protocol Edge Cases & 16-Client Cap / Clean Stop ---- */

static void test_security_and_edge_cases(const char *tmpdir, const char *media_dir) {
    /* Create a symlink inside media_dir pointing to /etc/hosts to verify lstat blocks it */
    char sym_path[300];
    snprintf(sym_path, sizeof(sym_path), "%s/EVIL.JPG", media_dir);
    unlink(sym_path);
    assert(symlink("/etc/hosts", sym_path) == 0);

    hui_state_t st;
    hui_state_init(&st, NULL);
    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port = 0;
    cfg.allow_dev_reload = true;
    cfg.token_override = "sec0123456789abc";
    cfg.model_name = "Sony a1 II";
    cfg.model_code = "ILCE-1M2";
    cfg.firmware = "4.00";
    cfg.stage_dir = tmpdir;
    cfg.media_dir = media_dir;
    cfg.live_jpeg_cb = bench_jpeg_cb;
    cfg.reload_cb = bench_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    assert(srv != NULL);
    uint16_t port = hui_link_port(srv);
    hui_link_publish_state(srv, &st, false, false, 0);

    char req[1024], resp[8192];

    /* Auth: prefix/suffix/empty rejected, Bearer & X-Void-Token accepted */
    const char *bad_tokens[] = {"", "sec0123456789ab", "sec0123456789abcd", "wrong"};
    for (size_t i = 0; i < 4; ++i) {
        int n = snprintf(req, sizeof(req), "GET /api/state?t=%s HTTP/1.1\r\nHost: x\r\n\r\n", bad_tokens[i]);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "401 Unauthorized") != NULL);
    }
    {
        int n = snprintf(req, sizeof(req),
            "GET /api/state HTTP/1.1\r\nHost: x\r\nAuthorization: Bearer sec0123456789abc\r\n\r\n");
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "200 OK") != NULL);
    }

    /* Symlink escape & path traversal refused */
    const char *bad_paths[] = {
        "/api/media/EVIL.JPG?t=sec0123456789abc",
        "/api/media/..%2F..%2Fetc%2Fpasswd?t=sec0123456789abc",
        "/api/media/../../etc/passwd?t=sec0123456789abc",
        "/api/media/notes.txt?t=sec0123456789abc",
        "/api/media/.hidden.JPG?t=sec0123456789abc"
    };
    for (size_t i = 0; i < 5; ++i) {
        int n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: x\r\n\r\n", bad_paths[i]);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "404 Not Found") != NULL);
    }

    /* Strict Content-Length rejections */
    const char *bad_cls[] = {"-5", "0", "10abc", "999999999999999999999999", "8192"};
    for (size_t i = 0; i < 5; ++i) {
        int n = snprintf(req, sizeof(req),
            "POST /api/cmd HTTP/1.1\r\nHost: x\r\nX-Void-Token: sec0123456789abc\r\nContent-Length: %s\r\n\r\n{}",
            bad_cls[i]);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "413 Payload Too Large") != NULL);
    }

    /* Embedded NUL byte in HTTP headers closes cleanly */
    {
        char nul_req[] = "GET /api/state?t=sec0123456789abc HTTP/1.1\r\nX-Foo: a\0b\r\n\r\n";
        int r = http_exchange(port, nul_req, sizeof(nul_req) - 1, resp, sizeof(resp));
        assert(r == 0);
    }

    /* Malformed JSON commands rejected cleanly; focus_abs clamped to [0, 65535] */
    const char *bad_json[] = {
        "{\"op\":\"step",
        "{\"op\":::\"step\"}",
        "{\"op\":\"unknown_op\"}",
        "{}",
        "not json at all"
    };
    for (size_t i = 0; i < 5; ++i) {
        int n = snprintf(req, sizeof(req),
            "POST /api/cmd HTTP/1.1\r\nHost: x\r\nX-Void-Token: sec0123456789abc\r\nContent-Length: %zu\r\n\r\n%s",
            strlen(bad_json[i]), bad_json[i]);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "400 Bad Request") != NULL);
    }
    {
        const char *neg = "{\"op\":\"focus_abs\",\"arg0\":-50000}";
        int n = snprintf(req, sizeof(req),
            "POST /api/cmd HTTP/1.1\r\nHost: x\r\nX-Void-Token: sec0123456789abc\r\nContent-Length: %zu\r\n\r\n%s",
            strlen(neg), neg);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "200 OK") != NULL);
        const char *hi = "{\"op\":\"focus_abs\",\"arg0\":999999}";
        n = snprintf(req, sizeof(req),
            "POST /api/cmd HTTP/1.1\r\nHost: x\r\nX-Void-Token: sec0123456789abc\r\nContent-Length: %zu\r\n\r\n%s",
            strlen(hi), hi);
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "200 OK") != NULL);

        hui_link_cmd_t cmds[4];
        int dc = hui_link_drain_cmds(srv, cmds, 4);
        assert(dc == 2);
        hui_link_apply_cmd_to_state(&st, &cmds[0]);
        assert(st.cam.focus_pos == 0);
        hui_link_apply_cmd_to_state(&st, &cmds[1]);
        assert(st.cam.focus_pos == 65535);
    }

    /* 1-byte-at-a-time fragmented HTTP + WebSocket delivery */
    {
        int wfd = tcp_connect(port);
        assert(wfd >= 0);
        const char *ws_req =
            "GET /api/ws?t=sec0123456789abc HTTP/1.1\r\n"
            "Host: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
        for (size_t i = 0; ws_req[i]; ++i) assert(send_exact(wfd, &ws_req[i], 1));
        char hdr[512];
        size_t hlen = 0;
        while (hlen + 1 < sizeof(hdr)) {
            assert(recv(wfd, hdr + hlen, 1, 0) == 1);
            hlen++;
            hdr[hlen] = '\0';
            if (hlen >= 4 && memcmp(hdr + hlen - 4, "\r\n\r\n", 4) == 0) break;
        }
        assert(strstr(hdr, "101 Switching Protocols") != NULL);
        /* Send Ping 1 byte at a time */
        uint8_t ping_frame[] = {0x89, 0x82, 0x11, 0x22, 0x33, 0x44, 'o' ^ 0x11, 'k' ^ 0x22};
        for (size_t i = 0; i < sizeof(ping_frame); ++i) assert(send_exact(wfd, &ping_frame[i], 1));
        uint8_t *buf = (uint8_t *)malloc(64 * 1024);
        assert(buf != NULL);
        bool saw_pong = false;
        for (int tries = 0; tries < 6; ++tries) {
            size_t flen = 0;
            int op = ws_read_one(wfd, buf, 64 * 1024, &flen);
            if (op == 0xA && flen == 2 && memcmp(buf, "ok", 2) == 0) { saw_pong = true; break; }
        }
        assert(saw_pong);
        free(buf);
        close(wfd);
    }

    /* Client cap (16) -> 17th gets 503 -> hui_link_stop() cleanly tears down all 16 live WS clients! */
    int fds[16];
    for (int i = 0; i < 16; ++i) {
        fds[i] = ws_connect_client(port, "sec0123456789abc");
        assert(fds[i] >= 0);
    }
    {
        int n = snprintf(req, sizeof(req), "GET /api/state?t=sec0123456789abc HTTP/1.1\r\nHost: x\r\n\r\n");
        http_exchange(port, req, (size_t)n, resp, sizeof(resp));
        assert(strstr(resp, "503 Service Unavailable") != NULL);
    }
    /* Deliberately call hui_link_stop() WHILE all 16 WS sockets are still open (tests zero UAF/hang!) */
    uint64_t t0 = now_us();
    hui_link_stop(srv);
    uint64_t stop_ms = (now_us() - t0) / 1000ULL;
    assert(stop_ms < 2000);
    for (int i = 0; i < 16; ++i) close(fds[i]);
    unlink(sym_path);

    printf("PASS [2/5]: Security, protocol edge cases, 16-client cap & live shutdown (%llu ms)\n",
           (unsigned long long)stop_ms);
}

/* ---- 3. Live Socket Mutation Fuzzer (HTTP + JSON + WebSocket frames) ---- */

static void run_live_fuzzer(const char *tmpdir, const char *media_dir, int iters) {
    hui_state_t st;
    hui_state_init(&st, NULL);
    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port = 0;
    cfg.allow_dev_reload = true;
    cfg.token_override = "fuzz1234567890ab";
    cfg.stage_dir = tmpdir;
    cfg.media_dir = media_dir;
    cfg.live_jpeg_cb = bench_jpeg_cb;
    cfg.reload_cb = bench_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    assert(srv != NULL);
    uint16_t port = hui_link_port(srv);
    hui_link_publish_state(srv, &st, false, false, 0);

    uint8_t fuzz[1024];
    for (int i = 0; i < iters; ++i) {
        int mode = i % 4;
        if (mode == 0) {
            /* Raw random bytes straight into HTTP parser */
            int fd = tcp_connect(port);
            if (fd < 0) continue;
            size_t len = 1 + (size_t)(xorshift64() % 256);
            for (size_t j = 0; j < len; ++j) fuzz[j] = (uint8_t)(xorshift64() & 0xFFu);
            if ((i & 3) == 0 && len > 8) memcpy(fuzz + len - 4, "\r\n\r\n", 4);
            (void)send_exact(fd, fuzz, len);
            close(fd);
        } else if (mode == 1) {
            /* Valid HTTP POST /api/cmd with mutated JSON payload */
            int fd = tcp_connect(port);
            if (fd < 0) continue;
            char body[128];
            size_t blen = 1 + (size_t)(xorshift64() % 96);
            for (size_t j = 0; j < blen; ++j) {
                static const char alpha[] = "{\"op\":\"step\",\"arg0\":-1234567890,[]\\ \t\n\r";
                body[j] = alpha[xorshift64() % (sizeof(alpha) - 1)];
            }
            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                "POST /api/cmd?t=fuzz1234567890ab HTTP/1.1\r\nHost: x\r\nContent-Length: %zu\r\n\r\n", blen);
            (void)send_exact(fd, hdr, (size_t)hlen);
            (void)send_exact(fd, body, blen);
            char tmp[256];
            (void)recv(fd, tmp, sizeof(tmp), 0);
            close(fd);
        } else if (mode == 2) {
            /* Valid WS upgrade followed by mutated/truncated/oversized WS frames */
            int fd = ws_connect_client(port, "fuzz1234567890ab");
            if (fd < 0) continue;
            size_t len = 1 + (size_t)(xorshift64() % 180);
            for (size_t j = 0; j < len; ++j) fuzz[j] = (uint8_t)(xorshift64() & 0xFFu);
            (void)send_exact(fd, fuzz, len);
            close(fd);
        } else {
            /* Mutated /api/media paths */
            int fd = tcp_connect(port);
            if (fd < 0) continue;
            char pbuf[64];
            size_t plen = 1 + (size_t)(xorshift64() % 48);
            for (size_t j = 0; j < plen; ++j) {
                static const char pchars[] = "abc../\\0123.%JPG%2e";
                pbuf[j] = pchars[xorshift64() % (sizeof(pchars) - 1)];
            }
            pbuf[plen] = '\0';
            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                "GET /api/media/%s?t=fuzz1234567890ab HTTP/1.1\r\nHost: x\r\n\r\n", pbuf);
            (void)send_exact(fd, hdr, (size_t)hlen);
            char tmp[256];
            (void)recv(fd, tmp, sizeof(tmp), 0);
            close(fd);
        }
        /* Periodically drain queue so UI state transitions are also fuzzed */
        if ((i & 15) == 0) {
            hui_link_cmd_t cmds[16];
            int dc = hui_link_drain_cmds(srv, cmds, 16);
            for (int k = 0; k < dc; ++k) hui_link_apply_cmd_to_state(&st, &cmds[k]);
        }
    }

    /* Verify server is still 100% healthy after all fuzz iterations */
    char ok_req[128], ok_resp[4096];
    int n = snprintf(ok_req, sizeof(ok_req), "GET /api/state?t=fuzz1234567890ab HTTP/1.1\r\nHost: x\r\n\r\n");
    http_exchange(port, ok_req, (size_t)n, ok_resp, sizeof(ok_resp));
    assert(strstr(ok_resp, "200 OK") && strstr(ok_resp, "\"shutter\":"));

    hui_link_stop(srv);
    printf("PASS [3/5]: Live TCP/HTTP/JSON/WS/Media mutation fuzzer (%d adversarial sessions, 0 crashes)\n", iters);
}

/* ---- 4. Multi-Client Concurrency Stress (TSan + ASan verification) ---- */

typedef struct {
    uint16_t port;
    int      id;
    int      stop;
    int      frames_rx;
    int      states_rx;
    int      cmds_tx;
} stress_worker_t;

static void *ws_stress_worker(void *arg) {
    stress_worker_t *w = (stress_worker_t *)arg;
    int fd = ws_connect_client(w->port, "stress1234567890");
    if (fd < 0) return NULL;
    uint8_t *buf = (uint8_t *)malloc(64 * 1024);
    assert(buf != NULL);
    struct timeval tv = {0, 40000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    while (!__atomic_load_n(&w->stop, __ATOMIC_ACQUIRE)) {
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "{\"op\":\"focus_abs\",\"arg0\":%d}", (w->cmds_tx * 137 + w->id * 999) & 0xFFFF);
        if (!ws_send_masked(fd, 0x1, cmd, strlen(cmd))) break;
        w->cmds_tx++;

        size_t flen = 0;
        int op = ws_read_one(fd, buf, 64 * 1024, &flen);
        if (op == 0x1) {
            w->states_rx++;
        } else if (op == 0x2) {
            w->frames_rx++;
            (void)ws_send_masked(fd, 0x1, "{\"op\":\"ack\"}", 12);
        }
    }
    (void)ws_send_masked(fd, 0x8, NULL, 0);
    close(fd);
    free(buf);
    return NULL;
}

static void *http_stress_worker(void *arg) {
    stress_worker_t *w = (stress_worker_t *)arg;
    char req[256], resp[4096];
    while (!__atomic_load_n(&w->stop, __ATOMIC_ACQUIRE)) {
        int n = snprintf(req, sizeof(req), "GET /api/state?t=stress1234567890 HTTP/1.1\r\nHost: x\r\n\r\n");
        http_exchange(w->port, req, (size_t)n, resp, sizeof(resp));
        if (strstr(resp, "200 OK")) w->states_rx++;
        n = snprintf(req, sizeof(req), "GET /api/media?t=stress1234567890 HTTP/1.1\r\nHost: x\r\n\r\n");
        http_exchange(w->port, req, (size_t)n, resp, sizeof(resp));
        if (strstr(resp, "200 OK")) w->cmds_tx++;
    }
    return NULL;
}

static void run_concurrency_stress(const char *tmpdir, const char *media_dir) {
    hui_state_t st;
    hui_state_init(&st, NULL);
    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port = 0;
    cfg.allow_dev_reload = true;
    cfg.token_override = "stress1234567890";
    cfg.stage_dir = tmpdir;
    cfg.media_dir = media_dir;
    cfg.live_jpeg_cb = bench_jpeg_cb;
    cfg.reload_cb = bench_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    assert(srv != NULL);
    uint16_t port = hui_link_port(srv);
    hui_link_publish_state(srv, &st, false, false, 0);

    stress_worker_t ws_w[4];
    stress_worker_t http_w[2];
    pthread_t th[6];
    memset(ws_w, 0, sizeof(ws_w));
    memset(http_w, 0, sizeof(http_w));

    for (int i = 0; i < 4; ++i) {
        ws_w[i].port = port;
        ws_w[i].id = i;
        assert(pthread_create(&th[i], NULL, ws_stress_worker, &ws_w[i]) == 0);
    }
    for (int i = 0; i < 2; ++i) {
        http_w[i].port = port;
        http_w[i].id = i;
        assert(pthread_create(&th[4 + i], NULL, http_stress_worker, &http_w[i]) == 0);
    }

    /* Run 60Hz camera UI loop for 1.2s while all 6 clients hammer concurrently */
    uint32_t applied = 0;
    for (int tick = 0; tick < 75; ++tick) {
        hui_link_cmd_t cmds[32];
        int dc = hui_link_drain_cmds(srv, cmds, 32);
        for (int k = 0; k < dc; ++k) {
            hui_link_apply_cmd_to_state(&st, &cmds[k]);
            applied++;
        }
        hui_link_publish_state(srv, &st, (tick & 1) != 0, false, applied);
        struct timespec ts = {0, 16 * 1000 * 1000};
        nanosleep(&ts, NULL);
    }

    for (int i = 0; i < 4; ++i) __atomic_store_n(&ws_w[i].stop, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 2; ++i) __atomic_store_n(&http_w[i].stop, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 6; ++i) pthread_join(th[i], NULL);

    int total_frames = 0, total_states = 0, total_http = 0;
    for (int i = 0; i < 4; ++i) {
        total_frames += ws_w[i].frames_rx;
        total_states += ws_w[i].states_rx;
    }
    for (int i = 0; i < 2; ++i) total_http += http_w[i].states_rx;
    assert(applied > 20 && total_frames > 10 && total_states > 10 && total_http > 10);

    hui_link_stop(srv);
    printf("PASS [4/5]: 6-client concurrent stress (applied=%u cmds, ws_frames=%d, ws_states=%d, http=%d)\n",
           applied, total_frames, total_states, total_http);
}

/* ---- 5. Latency, FPS, Backpressure & Throughput Benchmarks ---- */

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

typedef struct {
    hui_link_server_t *srv;
    hui_state_t       *st;
    int                stop;
} bench_ui_ctx_t;

static void *bench_ui_loop(void *arg) {
    bench_ui_ctx_t *u = (bench_ui_ctx_t *)arg;
    while (!__atomic_load_n(&u->stop, __ATOMIC_ACQUIRE)) {
        hui_link_cmd_t cmds[32];
        int dc = hui_link_drain_cmds(u->srv, cmds, 32);
        if (dc > 0) {
            for (int i = 0; i < dc; ++i) hui_link_apply_cmd_to_state(u->st, &cmds[i]);
            hui_link_publish_state(u->srv, u->st, false, false, (uint32_t)u->st->cam.focus_pos);
        }
        struct timespec ts = {0, 1000 * 1000}; /* 1 kHz drain so we measure true WS transport latency */
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void run_benchmarks(const char *tmpdir, const char *media_dir) {
    /* Create a 16 MB mock RAW file for media download throughput benchmark */
    char big_path[300];
    snprintf(big_path, sizeof(big_path), "%s/BENCH16M.ARW", media_dir);
    const size_t big_sz = 16 * 1024 * 1024;
    uint8_t *big_buf = (uint8_t *)malloc(big_sz);
    assert(big_buf != NULL);
    for (size_t i = 0; i < big_sz; ++i) big_buf[i] = (uint8_t)((i * 131u + 7u) & 0xFFu);
    char want_big_sha[65];
    hui_link_sha256_hex(big_buf, big_sz, want_big_sha);
    FILE *fp = fopen(big_path, "wb");
    assert(fp != NULL);
    assert(fwrite(big_buf, 1, big_sz, fp) == big_sz);
    fclose(fp);

    hui_state_t st;
    hui_state_init(&st, NULL);
    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port = 0;
    cfg.allow_dev_reload = true;
    cfg.token_override = "bench1234567890a";
    cfg.stage_dir = tmpdir;
    cfg.media_dir = media_dir;
    cfg.live_jpeg_cb = bench_jpeg_cb;
    cfg.reload_cb = bench_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    assert(srv != NULL);
    uint16_t port = hui_link_port(srv);
    hui_link_publish_state(srv, &st, false, false, 0);

    bench_ui_ctx_t uctx = {srv, &st, 0};
    pthread_t ui_thr;
    assert(pthread_create(&ui_thr, NULL, bench_ui_loop, &uctx) == 0);

    /* Benchmark A: 200 WebSocket focus_abs command RTTs */
    int wfd = ws_connect_client(port, "bench1234567890a");
    assert(wfd >= 0);
    uint8_t *fbuf = (uint8_t *)malloc(64 * 1024);
    assert(fbuf != NULL);
    size_t flen = 0;
    /* Drain initial state + first JPEG frame */
    (void)ws_read_one(wfd, fbuf, 64 * 1024, &flen);

    enum { N_RTT = 200 };
    uint64_t rtts[N_RTT];
    for (int i = 0; i < N_RTT; ++i) {
        int target_focus = 100 + i * 250;
        char cmd[64], needle[48];
        snprintf(cmd, sizeof(cmd), "{\"op\":\"focus_abs\",\"arg0\":%d}", target_focus);
        snprintf(needle, sizeof(needle), "\"focus_pos\":%d", target_focus);
        uint64_t t0 = now_us();
        assert(ws_send_masked(wfd, 0x1, cmd, strlen(cmd)));
        for (;;) {
            int op = ws_read_one(wfd, fbuf, 64 * 1024, &flen);
            assert(op >= 0);
            if (op == 0x1 && strstr((char *)fbuf, needle)) {
                rtts[i] = now_us() - t0;
                break;
            }
        }
    }
    qsort(rtts, N_RTT, sizeof(uint64_t), cmp_u64);

    /* Benchmark B: Sustained Live View JPEG FPS & MB/s with ack backpressure over 1.0s */
    int fast_frames = 0;
    uint64_t fast_bytes = 0;
    uint64_t bt0 = now_us();
    assert(ws_send_masked(wfd, 0x1, "{\"op\":\"ack\"}", 12));
    while (now_us() - bt0 < 1000000ULL) {
        int op = ws_read_one(wfd, fbuf, 64 * 1024, &flen);
        assert(op >= 0);
        if (op == 0x2) {
            assert(flen == g_bench_jpeg_len && fbuf[0] == 0xFF && fbuf[1] == 0xD8);
            fast_frames++;
            fast_bytes += flen;
            assert(ws_send_masked(wfd, 0x1, "{\"op\":\"ack\"}", 12));
        }
    }
    double fast_sec = (double)(now_us() - bt0) / 1e6;
    double fast_fps = (double)fast_frames / fast_sec;
    double fast_mbps = ((double)fast_bytes / (1024.0 * 1024.0)) / fast_sec;
    assert(fast_fps >= 15.0);

    /* Benchmark B2: Slow client backpressure (client waits 180ms per frame -> must drop stale frames!) */
    int slow_frames = 0;
    uint64_t st0 = now_us();
    while (now_us() - st0 < 800000ULL) {
        int op = ws_read_one(wfd, fbuf, 64 * 1024, &flen);
        assert(op >= 0);
        if (op == 0x2) {
            slow_frames++;
            struct timespec ts = {0, 180 * 1000 * 1000};
            nanosleep(&ts, NULL);
            assert(ws_send_masked(wfd, 0x1, "{\"op\":\"ack\"}", 12));
        }
    }
    /* Slow client at 180ms/frame over 800ms should receive ~4-6 frames, NOT 25 queued frames! */
    assert(slow_frames >= 2 && slow_frames <= 8);
    (void)ws_send_masked(wfd, 0x8, NULL, 0);
    close(wfd);
    free(fbuf);

    /* Benchmark C: 16 MB O_RDONLY media download + SHA-256 integrity */
    uint64_t mt0 = now_us();
    int mfd = tcp_connect(port);
    assert(mfd >= 0);
    const char *mreq = "GET /api/media/BENCH16M.ARW?t=bench1234567890a HTTP/1.1\r\nHost: x\r\n\r\n";
    assert(send_exact(mfd, mreq, strlen(mreq)));
    char mhdr[512];
    size_t mhlen = 0;
    while (mhlen + 1 < sizeof(mhdr)) {
        assert(recv(mfd, mhdr + mhlen, 1, 0) == 1);
        mhlen++;
        mhdr[mhlen] = '\0';
        if (mhlen >= 4 && memcmp(mhdr + mhlen - 4, "\r\n\r\n", 4) == 0) break;
    }
    assert(strstr(mhdr, "200 OK") && strstr(mhdr, "Content-Length: 16777216"));
    uint8_t *dl_buf = (uint8_t *)malloc(big_sz);
    assert(dl_buf != NULL);
    assert(recv_exact_cli(mfd, dl_buf, big_sz));
    close(mfd);
    double m_sec = (double)(now_us() - mt0) / 1e6;
    double m_mbps = (16.0) / m_sec;
    char got_big_sha[65];
    hui_link_sha256_hex(dl_buf, big_sz, got_big_sha);
    assert(strcmp(want_big_sha, got_big_sha) == 0);
    free(dl_buf);
    free(big_buf);
    unlink(big_path);

    /* Benchmark D: 256 KB POST /api/dev/reload (SHA-256 + forbidden audit + stage) */
    const size_t rel_sz = 256 * 1024;
    uint8_t *rel_buf = (uint8_t *)malloc(rel_sz);
    assert(rel_buf != NULL);
    for (size_t i = 0; i < rel_sz; ++i) rel_buf[i] = (uint8_t)('A' + (i % 26));
    char rel_sha[65];
    hui_link_sha256_hex(rel_buf, rel_sz, rel_sha);
    uint64_t rt0 = now_us();
    int rfd = tcp_connect(port);
    assert(rfd >= 0);
    char rhdr[512];
    int rhlen = snprintf(rhdr, sizeof(rhdr),
        "POST /api/dev/reload HTTP/1.1\r\nHost: x\r\nX-Void-Token: bench1234567890a\r\n"
        "X-Void-Sha256: %s\r\nContent-Length: %zu\r\n\r\n", rel_sha, rel_sz);
    assert(send_exact(rfd, rhdr, (size_t)rhlen));
    assert(send_exact(rfd, rel_buf, rel_sz));
    char rresp[512];
    ssize_t rn = recv(rfd, rresp, sizeof(rresp) - 1, 0);
    assert(rn > 0);
    rresp[rn] = '\0';
    assert(strstr(rresp, "200 OK") && strstr(rresp, rel_sha));
    close(rfd);
    assert(hui_link_apply_pending_reload(srv) == true);
    double rel_ms = (double)(now_us() - rt0) / 1000.0;
    free(rel_buf);

    __atomic_store_n(&uctx.stop, 1, __ATOMIC_RELEASE);
    pthread_join(ui_thr, NULL);
    hui_link_stop(srv);
    if (g_last_staged[0]) { unlink(g_last_staged); g_last_staged[0] = '\0'; }

    printf("PASS [5/5]: Benchmarks\n");
    printf("  WS 60Hz Cmd RTT (n=%d): p50=%.2f ms  p95=%.2f ms  p99=%.2f ms  max=%.2f ms\n",
           N_RTT,
           (double)rtts[N_RTT / 2] / 1000.0,
           (double)rtts[(N_RTT * 95) / 100] / 1000.0,
           (double)rtts[(N_RTT * 99) / 100] / 1000.0,
           (double)rtts[N_RTT - 1] / 1000.0);
    printf("  WS Live View JPEG (45 KB): %.1f fps  (%.2f MB/s) | slow-client backpressure: %d frames/800ms\n",
           fast_fps, fast_mbps, slow_frames);
    printf("  O_RDONLY Media Download (16 MB ARW, SHA-256 verified): %.1f MB/s (%.1f ms)\n",
           m_mbps, m_sec * 1000.0);
    printf("  Dev Hot-Reload (256 KB upload+SHA256+audit+stage+swap): %.2f ms\n", rel_ms);
}

static int count_open_fds(void) {
    int n = 0;
    for (int fd = 0; fd < 1024; ++fd) {
        if (fcntl(fd, F_GETFD) != -1) n++;
    }
    return n;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    init_bench_jpeg();

    int fuzz_iters = 1000;
    bool run_bench = true;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc) fuzz_iters = atoi(argv[++i]);
        else if (strcmp(argv[i], "--no-bench") == 0) run_bench = false;
    }

    int fds_before = count_open_fds();

    char tmpdir[] = "/tmp/hui_link_fb_XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);
    char media_dir[256];
    snprintf(media_dir, sizeof(media_dir), "%s/DCIM", tmpdir);
    assert(mkdir(media_dir, 0700) == 0);
    char jpg_path[300];
    snprintf(jpg_path, sizeof(jpg_path), "%s/DSC00001.JPG", media_dir);
    FILE *fp = fopen(jpg_path, "wb");
    assert(fp != NULL);
    assert(fwrite(g_bench_jpeg, 1, 1024, fp) == 1024);
    fclose(fp);

    test_crypto_and_audit();
    test_security_and_edge_cases(tmpdir, media_dir);
    run_live_fuzzer(tmpdir, media_dir, fuzz_iters);
    run_concurrency_stress(tmpdir, media_dir);
    if (run_bench) run_benchmarks(tmpdir, media_dir);

    unlink(jpg_path);
    rmdir(media_dir);
    rmdir(tmpdir);

    int fds_after = count_open_fds();
    assert(fds_after == fds_before);
    printf("ALL SUITES PASSED! (open FDs before=%d, after=%d -> 0 leaked)\n", fds_before, fds_after);
    return 0;
}
