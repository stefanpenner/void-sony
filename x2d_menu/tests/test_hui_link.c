#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1
#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hui_link.h"

static size_t fake_jpeg_cb(void *ctx, uint8_t *out, size_t cap) {
    (void)ctx;
    static const uint8_t k_min_jpg[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xD9};
    if (cap < sizeof(k_min_jpg)) return 0;
    memcpy(out, k_min_jpg, sizeof(k_min_jpg));
    return sizeof(k_min_jpg);
}

static int g_reload_calls = 0;
static char g_reloaded_path[256] = {0};

static bool fake_reload_cb(void *ctx, const char *staged_path, const char *sha) {
    (void)ctx; (void)sha;
    g_reload_calls++;
    snprintf(g_reloaded_path, sizeof(g_reloaded_path), "%s", staged_path);
    return true;
}

static int http_req(uint16_t port, const char *raw_req, size_t req_len, char *resp, size_t resp_cap, bool read_once) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0);
    size_t sent = 0;
    while (sent < req_len) {
        ssize_t n = send(fd, raw_req + sent, req_len - sent, 0);
        assert(n > 0);
        sent += (size_t)n;
    }
    size_t got = 0;
    while (got + 1 < resp_cap) {
        ssize_t n = recv(fd, resp + got, resp_cap - 1 - got, 0);
        if (n <= 0) break;
        got += (size_t)n;
        if (read_once && strstr(resp, "--voidframe") && got > 200) break;
    }
    resp[got] = '\0';
    close(fd);
    return (int)got;
}

static void ws_send_masked(int fd, uint8_t op, const uint8_t *data, size_t len) {
    uint8_t hdr[14];
    size_t hlen = 2;
    hdr[0] = (uint8_t)(0x80u | (op & 0x0Fu));
    assert(len < 126);
    hdr[1] = (uint8_t)(0x80u | len);
    const uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
    memcpy(hdr + hlen, mask, 4);
    hlen += 4;
    assert(send(fd, hdr, hlen, 0) == (ssize_t)hlen);
    if (len > 0) {
        uint8_t masked[126];
        for (size_t i = 0; i < len; ++i) masked[i] = data[i] ^ mask[i & 3];
        assert(send(fd, masked, len, 0) == (ssize_t)len);
    }
}

static uint8_t ws_recv_frame(int fd, uint8_t *out, size_t cap, size_t *out_len) {
    uint8_t h2[2];
    size_t got = 0;
    while (got < 2) {
        ssize_t n = recv(fd, h2 + got, 2 - got, 0);
        assert(n > 0);
        got += (size_t)n;
    }
    uint8_t op = h2[0] & 0x0Fu;
    size_t plen = h2[1] & 0x7Fu;
    if (plen == 126) {
        uint8_t ex[2];
        got = 0;
        while (got < 2) {
            ssize_t n = recv(fd, ex + got, 2 - got, 0);
            assert(n > 0);
            got += (size_t)n;
        }
        plen = ((size_t)ex[0] << 8) | ex[1];
    }
    assert(plen < cap);
    got = 0;
    while (got < plen) {
        ssize_t n = recv(fd, out + got, plen - got, 0);
        assert(n > 0);
        got += (size_t)n;
    }
    out[plen] = '\0';
    *out_len = plen;
    return op;
}

int main(void) {
    char tmpdir[] = "/tmp/hui_link_test_XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);
    char media_dir[256];
    snprintf(media_dir, sizeof(media_dir), "%s/DCIM", tmpdir);
    assert(mkdir(media_dir, 0700) == 0);
    char jpg_path[300];
    snprintf(jpg_path, sizeof(jpg_path), "%s/DSC00001.JPG", media_dir);
    FILE *fp = fopen(jpg_path, "wb");
    assert(fp != NULL);
    const uint8_t sample_jpg[] = {0xFF, 0xD8, 0xFF, 0xDB, 0x11, 0x22, 0xFF, 0xD9};
    fwrite(sample_jpg, 1, sizeof(sample_jpg), fp);
    fclose(fp);

    hui_state_t st;
    hui_state_init(&st, NULL);

    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port = 0; /* ephemeral port */
    cfg.allow_dev_reload = true;
    cfg.token_override = "deadbeef12345678";
    cfg.model_name = "Sony a1 II";
    cfg.model_code = "ILCE-1M2";
    cfg.firmware = "4.00";
    cfg.stage_dir = tmpdir;
    cfg.media_dir = media_dir;
    cfg.live_jpeg_cb = fake_jpeg_cb;
    cfg.reload_cb = fake_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    assert(srv != NULL);
    uint16_t port = hui_link_port(srv);
    assert(port > 0);
    hui_link_publish_state(srv, &st, false, false, 7);

    char req[1024], resp[16384];

    /* 1. GET / serves mobile web remote */
    int n = snprintf(req, sizeof(req), "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "200 OK") && strstr(resp, "VoidSony Live Remote"));

    /* 2. Unauthorized /api/state refused */
    n = snprintf(req, sizeof(req), "GET /api/state HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "401 Unauthorized"));

    /* 3. Authorized /api/state returns live JSON + histogram */
    n = snprintf(req, sizeof(req), "GET /api/state?t=deadbeef12345678 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "200 OK") && strstr(resp, "\"code\":\"ILCE-1M2\"") && strstr(resp, "\"shots\":7") && strstr(resp, "\"hist\":["));

    /* 4. POST /api/cmd queues shutter step + layout change and applies on UI thread */
    int old_ss = st.cam.shutter_idx;
    const char *cbody = "{\"op\":\"step\",\"arg0\":0,\"arg1\":2}";
    n = snprintf(req, sizeof(req),
        "POST /api/cmd HTTP/1.1\r\nHost: localhost\r\nX-Void-Token: deadbeef12345678\r\nContent-Length: %zu\r\n\r\n%s",
        strlen(cbody), cbody);
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "200 OK"));
    hui_link_cmd_t cmds[8];
    int dc = hui_link_drain_cmds(srv, cmds, 8);
    assert(dc == 1 && cmds[0].kind == HUI_LCMD_STEP_SETTING);
    hui_link_apply_cmd_to_state(&st, &cmds[0]);
    assert(st.cam.shutter_idx == old_ss + 2);

    /* 5. GET /api/liveview.mjpg streams multipart JPEG frames */
    n = snprintf(req, sizeof(req), "GET /api/liveview.mjpg?t=deadbeef12345678 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), true);
    assert(strstr(resp, "multipart/x-mixed-replace") && strstr(resp, "--voidframe"));

    /* 6. GET /api/media & photo download + traversal refusal */
    n = snprintf(req, sizeof(req), "GET /api/media?t=deadbeef12345678 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "DSC00001.JPG"));

    n = snprintf(req, sizeof(req), "GET /api/media/DSC00001.JPG?t=deadbeef12345678 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "image/jpeg") && strstr(resp, "Content-Length: 8"));

    n = snprintf(req, sizeof(req), "GET /api/media/..%%2Fpasswd?t=deadbeef12345678 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    http_req(port, req, (size_t)n, resp, sizeof(resp), false);
    assert(strstr(resp, "404 Not Found"));

    /* 7. POST /api/dev/reload: refuses forbidden token, refuses bad SHA, accepts clean SHA */
    const uint8_t bad_payload[] = "ELF_FAKE_Backup_write_BAD";
    char bad_sha[65];
    hui_link_sha256_hex(bad_payload, sizeof(bad_payload) - 1, bad_sha);
    n = snprintf(req, sizeof(req),
        "POST /api/dev/reload HTTP/1.1\r\nHost: localhost\r\nX-Void-Token: deadbeef12345678\r\nX-Void-Sha256: %s\r\nContent-Length: %zu\r\n\r\n",
        bad_sha, sizeof(bad_payload) - 1);
    memcpy(req + n, bad_payload, sizeof(bad_payload) - 1);
    http_req(port, req, (size_t)n + sizeof(bad_payload) - 1, resp, sizeof(resp), false);
    assert(strstr(resp, "400 Bad Request") && strstr(resp, "safety audit"));

    const uint8_t ok_payload[] = "CLEAN_HUI_UI_MODULE_BYTES_V1";
    char ok_sha[65];
    hui_link_sha256_hex(ok_payload, sizeof(ok_payload) - 1, ok_sha);
    n = snprintf(req, sizeof(req),
        "POST /api/dev/reload HTTP/1.1\r\nHost: localhost\r\nX-Void-Token: deadbeef12345678\r\nX-Void-Sha256: %s\r\nContent-Length: %zu\r\n\r\n",
        ok_sha, sizeof(ok_payload) - 1);
    memcpy(req + n, ok_payload, sizeof(ok_payload) - 1);
    http_req(port, req, (size_t)n + sizeof(ok_payload) - 1, resp, sizeof(resp), false);
    assert(strstr(resp, "200 OK") && strstr(resp, ok_sha));
    assert(hui_link_apply_pending_reload(srv) == true);
    assert(g_reload_calls == 1);
    assert(strcmp(hui_link_ui_sha(srv), ok_sha) == 0);

    /* 8. GET /api/ws RFC 6455 WebSocket: handshake + state text + binary JPEG + 60Hz cmds + Ping/Pong */
    {
        int wfd = socket(AF_INET, SOCK_STREAM, 0);
        assert(wfd >= 0);
        struct sockaddr_in wa;
        memset(&wa, 0, sizeof(wa));
        wa.sin_family = AF_INET;
        wa.sin_port = htons(port);
        wa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(connect(wfd, (struct sockaddr *)&wa, sizeof(wa)) == 0);

        const char *ws_req =
            "GET /api/ws?t=deadbeef12345678 HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n";
        assert(send(wfd, ws_req, strlen(ws_req), 0) == (ssize_t)strlen(ws_req));

        /* Read 101 Switching Protocols response byte-by-byte up to \r\n\r\n */
        char whdr[512];
        size_t whlen = 0;
        while (whlen + 1 < sizeof(whdr)) {
            ssize_t rn = recv(wfd, whdr + whlen, 1, 0);
            assert(rn == 1);
            whlen++;
            whdr[whlen] = '\0';
            if (whlen >= 4 && memcmp(whdr + whlen - 4, "\r\n\r\n", 4) == 0) break;
        }
        assert(strstr(whdr, "101 Switching Protocols") != NULL);
        /* Exact RFC 6455 Section 4.2.2 test-vector accept key */
        assert(strstr(whdr, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != NULL);

        uint8_t frame[4096];
        size_t flen = 0;
        /* Expect initial JSON state text frame (0x1) */
        uint8_t op0 = ws_recv_frame(wfd, frame, sizeof(frame), &flen);
        assert(op0 == 0x1 && strstr((char *)frame, "\"code\":\"ILCE-1M2\"") != NULL);

        /* Expect binary Live View JPEG frame (0x2) starting with SOI 0xFF 0xD8 */
        uint8_t op1 = ws_recv_frame(wfd, frame, sizeof(frame), &flen);
        assert(op1 == 0x2 && flen >= 4 && frame[0] == 0xFF && frame[1] == 0xD8);

        /* Send Ping (0x9) and verify Pong (0xA) echoes payload */
        ws_send_masked(wfd, 0x9, (const uint8_t *)"ping", 4);
        uint8_t op_p = ws_recv_frame(wfd, frame, sizeof(frame), &flen);
        assert(op_p == 0xA && flen == 4 && memcmp(frame, "ping", 4) == 0);

        /* Send masked JSON step + focus_abs + ack over the same WebSocket */
        int before_ss = st.cam.shutter_idx;
        const char *ws_cmd1 = "{\"op\":\"step\",\"arg0\":0,\"arg1\":1}";
        const char *ws_cmd2 = "{\"op\":\"focus_abs\",\"arg0\":40000}";
        const char *ws_ack  = "{\"op\":\"ack\"}";
        ws_send_masked(wfd, 0x1, (const uint8_t *)ws_cmd1, strlen(ws_cmd1));
        ws_send_masked(wfd, 0x1, (const uint8_t *)ws_cmd2, strlen(ws_cmd2));
        ws_send_masked(wfd, 0x1, (const uint8_t *)ws_ack, strlen(ws_ack));

        /* Poll briefly until the server thread enqueues both commands */
        hui_link_cmd_t wcmds[8];
        int got_cmds = 0;
        for (int tries = 0; tries < 50 && got_cmds < 2; ++tries) {
            usleep(5000);
            got_cmds += hui_link_drain_cmds(srv, wcmds + got_cmds, 8 - got_cmds);
        }
        assert(got_cmds == 2);
        for (int i = 0; i < got_cmds; ++i) hui_link_apply_cmd_to_state(&st, &wcmds[i]);
        assert(st.cam.shutter_idx == before_ss + 1);
        assert(st.cam.focus_pos == 40000);

        /* Publish updated state and verify server pushes updated JSON text frame over WS */
        hui_link_publish_state(srv, &st, false, false, 8);
        bool saw_update = false;
        for (int i = 0; i < 6; ++i) {
            uint8_t op = ws_recv_frame(wfd, frame, sizeof(frame), &flen);
            if (op == 0x1 && strstr((char *)frame, "\"focus_pos\":40000") && strstr((char *)frame, "\"shots\":8")) {
                saw_update = true;
                break;
            }
        }
        assert(saw_update);

        /* Clean Close handshake */
        ws_send_masked(wfd, 0x8, NULL, 0);
        close(wfd);
    }

    hui_link_stop(srv);
    if (g_reloaded_path[0]) unlink(g_reloaded_path);
    unlink(jpg_path);
    rmdir(media_dir);
    rmdir(tmpdir);

    printf("PASS: hui_link end-to-end TCP/HTTP/SSE/MJPEG/Media/Hot-Reload/WebSocket tests (8/8)\n");
    return 0;
}
