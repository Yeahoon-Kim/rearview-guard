/* rc6_drv(우선순위 60): 게스트 안 진행자. 호스트가 보내는 "GO <rid> <cond> <d_ms>"를 받으면 에피소드를 한 번 실행한다:
 *  스택이 안정(sup이 첫 좋은 프로브 후 1.0 s 경과)하면 K에 결함 주입, K+d에 R 1회 송신(기어 R 12 s 유지), R+3.0 s에 END 이벤트(생존 상태).
 * GO가 없으면(재부팅한 새 부팅) 아무것도 안 한다. 이벤트는 호스트 UDP와 콘솔로 나간다. */
#include "rc6.h"
static char view_state(pid_t p) {
    if (p <= 0) return 'X';
    char path[64], st[256]; snprintf(path, sizeof(path), "/proc/%d/stat", p);
    FILE *f = fopen(path, "r"); if (!f) return 'X';
    char s = 'X'; if (fgets(st, sizeof(st), f)) { char *q = strrchr(st, ')'); if (q) s = q[2]; } fclose(f); return s;
}
int main(void) {
    rt_init(60);
    ctl6_t *c = map_ctl(0);
    char mode[16] = "user"; cmdline_get("rc.mode", mode, sizeof(mode)); int kmode = !strcmp(mode, "kernel");
    while (!c->t_ready) sleep_ns(10000000);
    int gs = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(PORT_GO); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(gs, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind go"); return 1; }
    int hard = cmdline_int("rc.hard", 0);
    ev_send("BOOT", "mode=%s hard=%d ready_age_ms=%lld", mode, hard, (long long)((now_ns() - c->t_ready) / 1000000));
    char msg[128]; unsigned rid = 0; char cond[16]; int d_ms = 0;
    for (;;) {
        ssize_t r = recvfrom(gs, msg, sizeof(msg) - 1, 0, NULL, NULL); if (r <= 0) continue; msg[r] = 0;
        if (sscanf(msg, "GO %u %15s %d", &rid, cond, &d_ms) == 3) break;
    }
    while (now_ns() < c->t_ready + 1000000000LL) sleep_ns(5000000);
    int sysfd = -1, us = -1; struct sockaddr_un cam; char cmd[2] = {'F', 0};
    if (kmode) { sysfd = open("/sys/class/misc/rccam0/fault", O_WRONLY); if (sysfd < 0) perror("open fault"); }
    else { us = socket(AF_UNIX, SOCK_DGRAM, 0); memset(&cam, 0, sizeof(cam)); cam.sun_family = AF_UNIX; strcpy(cam.sun_path, CAM_SOCK); cmd[1] = cond[0] == 'c' ? 'c' : cond[0] == 's' ? 's' : 'b'; }
    int rs = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in ra; memset(&ra, 0, sizeof(ra)); ra.sin_family = AF_INET; ra.sin_port = htons(PORT_R); ra.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ev_send("K", "rid=%u cond=%s d_ms=%d", rid, cond, d_ms);       /* K 직전에 호스트로 알림 */
    int64_t t_K = now_ns();
    if (kmode) { if (write(sysfd, cond, strlen(cond)) < 0) perror("write fault"); }
    else if (sendto(us, cmd, 2, 0, (struct sockaddr *)&cam, sizeof(cam)) < 0) perror("send fault");
    int64_t t_R = t_K + (int64_t)d_ms * 1000000LL;
    while (now_ns() < t_R) sleep_ns(t_R - now_ns() > 2000000 ? 1000000 : 100000);
    rmsg_t m; m.magic = RMAGIC; m.id = rid; int64_t ts = now_ns(); m.t_sent = ts;
    c->gear_t_sent = ts; c->gear_until = ts + HOLD_NS; c->gear_id = rid;
    sendto(rs, &m, sizeof(m), 0, (struct sockaddr *)&ra, sizeof(ra));
    ev_send("R", "rid=%u t_sent=%lld K=%lld", rid, (long long)ts, (long long)t_K);
    while (now_ns() < ts + 3000000000LL) sleep_ns(10000000);
    uint64_t tk = c->sup_tick; sleep_ns(250000000LL);
    ev_send("END", "rid=%u view=%c supadv=%d restarts_cam=%d restarts_view=%d reload_ok=%d reload_fail=%d stall=%d first_detect_ms=%lld",
            rid, view_state(c->pid_view), c->sup_tick != tk, c->restarts_cam, c->restarts_view, c->reload_ok, c->reload_fail, c->stall_detects,
            c->t_first_detect ? (long long)((c->t_first_detect - t_K) / 1000000) : -1LL);
    for (;;) sleep(3600);
}
