/* rc6_cam (L-user, priority 45): user-space camera daemon. Same 30 fps synthesis as the QNX camera; answers over a unix datagram socket.
 * Fault injection: on receiving a datagram 'F'+mode character, the request-handling (main) thread runs the bug immediately
 *   c = NULL dereference (process dies by SIGSEGV), s = endless loop (user space, preemptible), b = wait forever holding the frame lock. */
#include "rc6.h"
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static uint8_t cur[FRAME_BYTES]; static frame_hdr_t curh;
static volatile int *nullp;
static void *synth(void *arg) {
    (void)arg; static uint8_t img[FRAME_BYTES];
    int64_t next = now_ns(); uint32_t seq = 0;
    for (;;) {
        next += FRAME_PERIOD_NS;
        struct timespec ts = {next / 1000000000LL, next % 1000000000LL};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        int64_t t = now_ns(); seq++;
        int bx = (int)((seq * 4) % (W - 40)), by = 76 + (int)((seq / 3) % 40);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            uint8_t p = (uint8_t)(40 + (x * 60) / W + (y * 40) / H);
            if (x >= bx && x < bx + 40 && y >= by && y < by + 40) p = 240;
            if (y > H - 20 && ((x / 16) & 1)) p = 120;
            img[y * W + x] = p;
        }
        pthread_mutex_lock(&mu); memcpy(cur, img, FRAME_BYTES);
        curh.magic = FMAGIC; curh.seq = seq; curh.t_cap = t; curh.w = W; curh.h = H; pthread_mutex_unlock(&mu);
    }
    return NULL;
}
int main(void) {
    rt_init(45);
    mkdir("/run/rc6", 0777); unlink(CAM_SOCK);
    int s = socket(AF_UNIX, SOCK_DGRAM, 0);
    struct sockaddr_un a; memset(&a, 0, sizeof(a)); a.sun_family = AF_UNIX; strcpy(a.sun_path, CAM_SOCK);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind cam"); return 1; }
    chmod(CAM_SOCK, 0666);
    pthread_t th; pthread_create(&th, NULL, synth, NULL);
    static uint8_t out[sizeof(frame_hdr_t) + FRAME_BYTES];
    for (;;) {
        char q[4]; struct sockaddr_un from; socklen_t fl = sizeof(from);
        ssize_t r = recvfrom(s, q, sizeof(q), 0, (struct sockaddr *)&from, &fl);
        if (r < 1) continue;
        if (q[0] == 'F' && r >= 2) {
            if (q[1] == 'c') { *nullp = 1; }
            else if (q[1] == 's') { for (;;) { __asm__ volatile("pause"); } }
            else if (q[1] == 'b') { pthread_mutex_lock(&mu); for (;;) pause(); }
            continue;
        }
        pthread_mutex_lock(&mu); memcpy(out, &curh, sizeof(curh)); memcpy(out + sizeof(curh), cur, FRAME_BYTES); pthread_mutex_unlock(&mu);
        sendto(s, out, sizeof(out), MSG_DONTWAIT, (struct sockaddr *)&from, fl);
    }
}
