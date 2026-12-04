/* Common header for the Linux C6 test components that run inside the guest. Derived from the earlier common headers: frame format, priorities, freshness criterion and R message are the same.
 * Differences: no file-system part, two camera sources (socket for L-user, /dev/rccam0 for L-kernel), ctl is an mmap of a /dev/shm file, host settings come from the kernel command line (rc.*). */
#ifndef RC6_H
#define RC6_H
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define W 256
#define H 192
#define FRAME_BYTES (W * H)
#define FRAME_PERIOD_NS 33333333LL
#define FRESH_NS 200000000LL
#define PROBE_PERIOD_NS 100000000LL
#define STALL_NS 300000000LL
#define HOLD_NS 12000000000LL          /* 2.5 s in the QNX tests; 12 s here so that gear R is still held when a reboot or recovery takes long */
#define PORT_R 7801
#define PORT_HB 7830
#define PORT_GO 7831
#define STREAM_N 6
#define RMAGIC 0x52454152u
#define FMAGIC 0x46524d45u
#define PMAGIC 0x504b5431u
#define CAM_SOCK "/run/rc6/cam.sock"
#define CAM_DEV "/dev/rccam0"
#define CTL_PATH "/dev/shm/rc6_ctl"

typedef struct { uint32_t magic, seq; int64_t t_cap; uint32_t w, h; } frame_hdr_t;   /* 24 B, pixels follow (same as struct hdr in the module) */
#define FRAME_TOTAL (sizeof(frame_hdr_t) + FRAME_BYTES)
typedef struct { uint32_t magic, id; int64_t t_sent; } rmsg_t;
typedef struct { uint32_t magic, flags, rid, seq; int64_t t_cap, t_rsent, t_rrecv, t_send; uint32_t stale_skipped, pad; } pkt_hdr_t;

typedef struct {
    volatile int32_t pid_cam, pid_view, pid_sup;
    volatile int32_t restarts_cam, restarts_view, reload_ok, reload_fail, stall_detects;
    volatile uint32_t gear_id;
    volatile int64_t gear_t_sent, gear_until;
    volatile int64_t t_ready, last_good, t_first_detect;
    volatile uint64_t sup_tick;
    volatile int32_t wd_open;
} ctl6_t;

static inline int64_t now_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec; }
static inline void sleep_ns(int64_t ns) { if (ns <= 0) return; struct timespec ts = {ns / 1000000000LL, ns % 1000000000LL}; nanosleep(&ts, NULL); }
static inline int set_fifo(int prio) { struct sched_param sp; memset(&sp, 0, sizeof(sp)); sp.sched_priority = prio; return sched_setscheduler(0, SCHED_FIFO, &sp); }
static inline void rt_init(int prio) { if (set_fifo(prio) < 0) perror("sched_setscheduler"); if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0) perror("mlockall"); }
static ctl6_t *map_ctl(int create) {
    int fd = open(CTL_PATH, create ? (O_RDWR | O_CREAT) : O_RDWR, 0666);
    for (int i = 0; fd < 0 && !create && i < 500; i++) { usleep(10000); fd = open(CTL_PATH, O_RDWR); }
    if (fd < 0) { perror("open ctl"); exit(1); }
    if (create && ftruncate(fd, sizeof(ctl6_t)) < 0) { perror("ftruncate"); exit(1); }
    ctl6_t *c = mmap(NULL, sizeof(ctl6_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (c == MAP_FAILED) { perror("mmap ctl"); exit(1); }
    close(fd); return c;
}
/* read rc.<key>=<value> from the kernel command line */
static int cmdline_get(const char *key, char *out, size_t n) {
    char buf[4096]; buf[0] = ' '; int fd = open("/proc/cmdline", O_RDONLY); if (fd < 0) return 0;
    ssize_t r = read(fd, buf + 1, sizeof(buf) - 2); close(fd); if (r <= 0) return 0; buf[r + 1] = 0;
    char pat[64]; snprintf(pat, sizeof(pat), " %s=", key); char *p = strstr(buf, pat);
    if (!p) return 0;
    p += strlen(pat);
    size_t i = 0; while (p[i] && p[i] != ' ' && p[i] != '\n' && i + 1 < n) { out[i] = p[i]; i++; } out[i] = 0; return 1;
}
static int cmdline_int(const char *key, int def) { char v[32]; return cmdline_get(key, v, sizeof(v)) ? atoi(v) : def; }
static int host_frame_port(void) { return cmdline_int("rc.hostport", 7822); }
static void host_addr(struct sockaddr_in *a, int port) {
    char ip[32] = "10.0.2.2"; cmdline_get("rc.host", ip, sizeof(ip));
    memset(a, 0, sizeof(*a)); a->sin_family = AF_INET; a->sin_port = htons(port); inet_pton(AF_INET, ip, &a->sin_addr);
}
/* events: sent to host UDP (frame port+2) and the console at once. Format "EV <name> <guest_mono_ns> <key=val...>" */
static int ev_sock = -1; static struct sockaddr_in ev_to;
static void ev_send(const char *name, const char *fmt, ...) {
    if (ev_sock < 0) { ev_sock = socket(AF_INET, SOCK_DGRAM, 0); host_addr(&ev_to, host_frame_port() + 2); }
    char buf[400]; int n = snprintf(buf, sizeof(buf), "EV %s %lld ", name, (long long)now_ns());
    va_list ap; va_start(ap, fmt); n += vsnprintf(buf + n, sizeof(buf) - n, fmt, ap); va_end(ap);
    sendto(ev_sock, buf, n, 0, (struct sockaddr *)&ev_to, sizeof(ev_to));
    buf[n++] = '\n'; if (write(1, buf, n) < 0) {}
}
static int open_r_socket(void) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(PORT_R); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind R"); exit(1); }
    return s;
}
#endif
