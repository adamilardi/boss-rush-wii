/* Wii network agent - a tiny TCP command server for remote housekeeping.
 *
 * Run it from the Homebrew Channel (or wiiload it). It mounts the SD card
 * and USB drives, joins the network, and listens on port 9777. Send it one
 * plain-text command per line from any PC on the same LAN:
 *
 *   PING                  -> PONG bossagent/1
 *   INFO                  -> IP, port, uptime
 *   LIST [path]           -> OK, then "D name" / "F name size" lines, then .
 *   CAT <path>            -> "OK <size>" then that many raw bytes
 *   STAT <path>           -> OK <size> <isdir>
 *   HASH <path>           -> OK <crc32 hex> <size>
 *   FREE [path]           -> OK <total bytes> <free bytes>
 *   WRITE <path> <n>      -> then n raw bytes from you, replies OK
 *   MKDIR <path>          -> OK
 *   DEL <path>            -> OK
 *   REN <old> <new>       -> OK
 *   QUIT                  -> BYE, then back to the Homebrew Channel
 *
 * The agent stays up across connections, idle time and disconnects.
 * It exits only on QUIT (above), Wiimote HOME, or GameCube START.
 *
 * Paths must start with sd:/, usb1:/ or usb2:/ and contain no "..".
 * Errors reply "ERR <message>". Only one client at a time.
 *
 * Network setup mirrors devkitPro's sockettest example for this libogc:
 * if_config() alone (no net_init()), server loop in an LWP thread,
 * accept() with a real sockaddr buffer, main thread in SYS_MainLoop.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fat.h>
#include <network.h>
#include <gccore.h>
#include <ogcsys.h>
#include <ogc/console.h>
#include <ogc/system.h>
#include <ogc/video.h>
#include <ogc/video_types.h>
#include <wiiuse/wpad.h>
#include <ogc/pad.h>

#define AGENT_PORT 9777
#define CMD_LINE_MAX 1024
#define CHUNK 16384
#define WRITE_MAX (64LL * 1024 * 1024)

static time_t t0;
static char my_ip[16] = "?";
static volatile int quit_flag = 0;

/* ------------------------------------------------------------ crc32 */
static unsigned crc_table[256];
static void crc_init(void) {
    for (unsigned n = 0; n < 256; n++) {
        unsigned c = n;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}
static unsigned crc_update(unsigned crc, const unsigned char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) crc = crc_table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

/* ------------------------------------------------------------ io */
static int send_all(int fd, const void *buf, size_t len) {
    const char *p = (const char *)buf;
    while (len > 0) {
        int n = (int)send(fd, p, len, 0);
        if (n <= 0) return -1;
        p += n; len -= (size_t)n;
    }
    return 0;
}
static int send_str(int fd, const char *s) { return send_all(fd, s, strlen(s)); }

typedef struct { int fd; unsigned char buf[8192]; int pos, len; } Conn;

static int conn_fill(Conn *c) {
    if (c->pos >= c->len) {
        int n = (int)recv(c->fd, c->buf, sizeof c->buf, 0);
        if (n <= 0) return -1;
        c->pos = 0; c->len = n;
    }
    return 0;
}
/* read one \n-terminated line (newline stripped); -1 on EOF */
static int conn_line(Conn *c, char *out, int cap) {
    int i = 0;
    for (;;) {
        if (conn_fill(c) < 0) return -1;
        unsigned char ch = c->buf[c->pos++];
        if (ch == '\n') break;
        if (ch != '\r' && i < cap - 1) out[i++] = (char)ch;
    }
    out[i] = 0;
    return i;
}
/* read exactly n bytes through the buffered reader; -1 on EOF */
static int conn_exact(Conn *c, unsigned char *out, size_t n) {
    size_t got = 0;
    while (got < n) {
        if (conn_fill(c) < 0) return -1;
        size_t avail = (size_t)(c->len - c->pos);
        size_t take = avail < n - got ? avail : n - got;
        memcpy(out + got, c->buf + c->pos, take);
        c->pos += (int)take; got += take;
    }
    return 0;
}

/* ------------------------------------------------------------ paths */
static int ok_path(const char *p) {
    if (!p || !*p) return 0;
    if (strncmp(p, "sd:/", 4) && strncmp(p, "usb1:/", 6) && strncmp(p, "usb2:/", 6)) return 0;
    if (strstr(p, "..")) return 0;
    return 1;
}
static void err(int fd, const char *m) {
    char b[128];
    snprintf(b, sizeof b, "ERR %s\n", m);
    send_str(fd, b);
}

/* split "CMD rest" -> cmd in place, returns rest or "" */
static char *after_cmd(char *line) {
    char *sp = strchr(line, ' ');
    if (!sp) return line + strlen(line);
    *sp = 0;
    return sp + 1;
}

/* ------------------------------------------------------------ commands */
static void cmd_list(int fd, char *path) {
    if (!*path) strcpy(path, "sd:/");
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    DIR *d = opendir(path);
    if (!d) { err(fd, "opendir"); return; }
    send_str(fd, "OK\n");
    char full[1088], msg[512];
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        snprintf(full, sizeof full, "%s%s%s", path, path[strlen(path) - 1] == '/' ? "" : "/", de->d_name);
        struct stat st;
        if (stat(full, &st) == 0 && S_ISDIR(st.st_mode))
            snprintf(msg, sizeof msg, "D %s\n", de->d_name);
        else
            snprintf(msg, sizeof msg, "F %s %lld\n", de->d_name, stat(full, &st) == 0 ? (long long)st.st_size : -1LL);
        send_str(fd, msg);
    }
    closedir(d);
    send_str(fd, ".\n");
}

static void cmd_cat(int fd, char *path) {
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    FILE *f = fopen(path, "rb");
    if (!f) { err(fd, "open"); return; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char hdr[64];
    snprintf(hdr, sizeof hdr, "OK %ld\n", size);
    if (send_str(fd, hdr) < 0) { fclose(f); return; }
    unsigned char buf[CHUNK];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        if (send_all(fd, buf, n) < 0) break;
    fclose(f);
}

static void cmd_stat(int fd, char *path) {
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    struct stat st;
    if (stat(path, &st) < 0) { err(fd, "stat"); return; }
    char msg[128];
    snprintf(msg, sizeof msg, "OK %lld %d\n", (long long)st.st_size, S_ISDIR(st.st_mode) ? 1 : 0);
    send_str(fd, msg);
}

static void cmd_hash(int fd, char *path) {
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    FILE *f = fopen(path, "rb");
    if (!f) { err(fd, "open"); return; }
    unsigned crc = 0xFFFFFFFFu;
    unsigned char buf[CHUNK];
    size_t n;
    long long total = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) { crc = crc_update(crc, buf, n); total += (long long)n; }
    fclose(f);
    char msg[128];
    snprintf(msg, sizeof msg, "OK %08x %lld\n", crc ^ 0xFFFFFFFFu, total);
    send_str(fd, msg);
}

static void cmd_free(int fd, char *path) {
    if (!*path) strcpy(path, "sd:/");
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    struct statvfs v;
    if (statvfs(path, &v) < 0) { err(fd, "statvfs"); return; }
    char msg[160];
    snprintf(msg, sizeof msg, "OK %lld %lld\n",
             (long long)v.f_blocks * (long long)v.f_frsize,
             (long long)v.f_bavail * (long long)v.f_frsize);
    send_str(fd, msg);
}

static void cmd_write(Conn *c, int fd, char *args) {
    char *sp = strrchr(args, ' ');
    if (!sp) { err(fd, "usage WRITE path n"); return; }
    *sp = 0;
    long long want = strtoll(sp + 1, NULL, 10);
    if (!ok_path(args) || want < 0 || want > WRITE_MAX) { err(fd, "bad args"); return; }
    FILE *f = fopen(args, "wb");
    if (!f) { err(fd, "open"); return; }
    setvbuf(f, NULL, _IOFBF, 65536); /* big stdio buffer: fewer, larger SD writes */
    unsigned char buf[CHUNK];
    long long left = want, done = 0;
    int bad = 0;
    while (left > 0) {
        size_t step = left > CHUNK ? CHUNK : (size_t)left;
        if (conn_exact(c, buf, step) < 0) { bad = 1; break; }
        if (fwrite(buf, 1, step, f) != step) { bad = 1; break; }
        left -= (long long)step;
        done += (long long)step;
        if (done % (1024 * 1024) == 0) printf("  write %lld/%lld\n", done, want);
    }
    fclose(f);
    if (bad) err(fd, "io"); else send_str(fd, "OK\n");
}

static void cmd_mkdir(int fd, char *path) {
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    if (mkdir(path, 0777) < 0) err(fd, "mkdir"); else send_str(fd, "OK\n");
}

static void cmd_del(int fd, char *path) {
    if (!ok_path(path)) { err(fd, "bad path"); return; }
    struct stat st;
    if (stat(path, &st) < 0) { err(fd, "stat"); return; }
    int r = S_ISDIR(st.st_mode) ? rmdir(path) : unlink(path);
    if (r < 0) err(fd, "del"); else send_str(fd, "OK\n");
}

static void cmd_ren(int fd, char *args) {
    char *sp = strchr(args, ' ');
    if (!sp) { err(fd, "usage REN old new"); return; }
    *sp = 0;
    if (!ok_path(args) || !ok_path(sp + 1)) { err(fd, "bad path"); return; }
    if (rename(args, sp + 1) < 0) err(fd, "rename"); else send_str(fd, "OK\n");
}

/* returns 1 if the agent should exit */
static int handle_line(Conn *c, char *line) {
    int fd = c->fd;
    char *arg = after_cmd(line);
    printf("> %s %s\n", line, *arg ? arg : "");
    if (!strcmp(line, "PING")) send_str(fd, "PONG bossagent/1\n");
    else if (!strcmp(line, "INFO")) {
        char msg[256];
        snprintf(msg, sizeof msg, "OK\nIP %s\nPORT %d\nUPTIME %ld\n.\n",
                 my_ip, AGENT_PORT, (long)(time(NULL) - t0));
        send_str(fd, msg);
    }
    else if (!strcmp(line, "HELP")) send_str(fd, "OK PING INFO LIST CAT STAT HASH FREE WRITE MKDIR DEL REN QUIT HELP\n");
    else if (!strcmp(line, "LIST")) cmd_list(fd, arg);
    else if (!strcmp(line, "CAT")) cmd_cat(fd, arg);
    else if (!strcmp(line, "STAT")) cmd_stat(fd, arg);
    else if (!strcmp(line, "HASH")) cmd_hash(fd, arg);
    else if (!strcmp(line, "FREE")) cmd_free(fd, arg);
    else if (!strcmp(line, "WRITE")) cmd_write(c, fd, arg);
    else if (!strcmp(line, "MKDIR")) cmd_mkdir(fd, arg);
    else if (!strcmp(line, "DEL")) cmd_del(fd, arg);
    else if (!strcmp(line, "REN")) cmd_ren(fd, arg);
    else if (!strcmp(line, "QUIT")) { send_str(fd, "BYE\n"); quit_flag = 1; return 1; }
    else err(fd, "unknown command");
    return 0;
}

/* ------------------------------------------------------------ server thread */
static void *agent_main(void *arg) {
    (void)arg;
    int s = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) { printf("socket failed %d\n", errno); quit_flag = 1; return NULL; }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(AGENT_PORT);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) < 0) { printf("bind failed %d\n", errno); quit_flag = 1; return NULL; }
    if (listen(s, 5) < 0) { printf("listen failed %d\n", errno); quit_flag = 1; return NULL; }
    printf("bossagent listening on %s:%d - ping me!\n\n", my_ip, AGENT_PORT);

    while (!quit_flag) {
        struct sockaddr_in client;
        u32 clientlen = sizeof client;
        int fd = accept(s, (struct sockaddr *)&client, &clientlen);
        if (fd < 0) {
            if (quit_flag) break;
            printf("accept err %d, retrying\n", errno);
            continue;
        }
        printf("client connected\n");
        /* no recv timeout: a pause mid-WRITE must never make the agent
         * abandon the payload and start reading it as text commands */
        Conn c = { .fd = fd, .pos = 0, .len = 0 };
        char line[CMD_LINE_MAX];
        while (conn_line(&c, line, sizeof line) >= 0) {
            if (handle_line(&c, line)) break;
        }
        close(fd);
        printf("client gone\n\n");
    }
    close(s);
    return NULL;
}

int main(void) {
    t0 = time(NULL);
    crc_init();
    signal(SIGPIPE, SIG_IGN); /* a vanished client must not kill the agent */

    VIDEO_Init();
    GXRModeObj rmode_obj;
    GXRModeObj *rmode = VIDEO_GetPreferredMode(&rmode_obj);
    void *fb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    int fw = rmode->fbWidth, fh = rmode->xfbHeight;
    memset(fb, 0, fw * fh * VI_DISPLAY_PIX_SZ); /* clear leftover garbage */
    console_init(fb, 20, 20, fw - 40, fh - 40, fw * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(fb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    { char *ds = ctime(&t0); if (ds) { char *nl = strchr(ds, '\n'); if (nl) *nl = 0; printf("Last login: %s on ttys000\n", ds); } }
    printf("bossagent: mounting storage...\n");
    bool mounted = fatInitDefault();
    printf("fatInitDefault: %s (sd:/ usb1:/ usb2:/)\n", mounted ? "ok" : "FAILED");

    printf("bossagent: joining network...\n");
    char nm[16] = "", gw[16] = "";
    s32 r = if_config(my_ip, nm, gw, true, 20);
    printf("if_config: %ld  ip=%s\n", (long)r, my_ip);

    WPAD_Init();
    (void)PAD_Init();

    lwp_t agent_thread;
    LWP_CreateThread(&agent_thread, agent_main, NULL, NULL, 128 * 1024, 50);

    while (SYS_MainLoop() && !quit_flag) {
        VIDEO_WaitVSync();
        WPAD_ScanPads();
        if (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME) {
            printf("bossagent: HOME pressed, quitting\n");
            quit_flag = 1;
        }
        PAD_ScanPads();
        if (PAD_ButtonsDown(0) & PAD_BUTTON_START) {
            printf("bossagent: START pressed, quitting\n");
            quit_flag = 1;
        }
    }

    printf("bossagent: bye, back to the Homebrew Channel\n");
    sleep(1);
    return 0;
}
