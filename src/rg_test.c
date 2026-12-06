/* rg_test: test harness on the QNX target (priority 60). Starts the stack, injects faults, plays the gear lever, logs times.
 *   rg_test c4    <dead|freeze|block|black|corrupt|none|freeze_auto|crash_auto> <A|B> <n> <seed>
 *   rg_test bench <iso|mono> <normal|stop|hang|crash|camcrash|camspin|camblock> <n> <seed>
 *   rg_test c7    <A|B|C> <n> <seed>                  (CPU budget cap test, see run_c7)
 *   rg_test c8    <crash|spin|block|none> <n> <seed>  (driver faults, see run_c8)
 *   rg_test c9    <none|crash|spin|block|mem> <n> <seed>  (AI distance coexistence, see run_c9; RG_AI=off for the N0 baseline)
 *                 (RG_AI=inline: control test C9b, the AI inside rear_view; a reset between phases then kills rear_view_inline)
 *   rg_test c9c   <none|crash|spin|block|mem> <n> <seed>  (depth distance coexistence, see run_c9c; RG_AI=off RG_DEPTH=off for D0)
 * Environment RG_SUP: plms (default) = QNX PLMS restarts cam_drv; builtin = the supervisor restarts it itself. Printed in CFG as sup=.
 * Output (stdout, times in ns of CLOCK_MONOTONIC of this VM):
 *   CFG ...
 *   K <ep> <fault> <timing> <t_K>            fault injected (K = right after the injection call returned)
 *   R <rid> <t_sent> <fault> <timing> ep=<ep>   gear lever to R;  D <rid> <t>  gear lever away from R
 *   END <last rid>
 * C4 timing A: fault first, then R after d = U(0,1.0 s) (R arrives while the camera is faulty).  B: R first, camera healthy
 * and streaming for 0.8 s, then the fault (the picture on screen must not freeze silently).
 * Faults for c4 are "latched" (the supervisor does not bring cam_drv back) except *_auto, which test the normal self-healing path. */
#include "rg.h"
static ctl_t *C; static uint32_t rid;
static int64_t jit(int64_t m) { return (int64_t)((double)rand() / RAND_MAX * (double)m); }
static void send_R(const char *f, const char *tm, int ep) { rid++; gear_send(1, rid); printf("R %u %lld %s %s ep=%d\n", rid, (long long)now_ns(), f, tm, ep); }
static void send_D(void) { gear_send(0, rid); printf("D %u %lld\n", rid, (long long)now_ns()); }
static const char *sup_kind = "plms";      /* default: QNX PLMS restarts cam_drv; RG_SUP=builtin: the supervisor does */
static void start_stack(const char *mode, int init_ms, const char *host) {
    pid_t p = fork();
    if (p == 0) { char path[128], im[16]; snprintf(path, sizeof(path), BASE "supervisor"); snprintf(im, sizeof(im), "%d", init_ms); execl(path, path, mode, im, host, sup_kind, (char *)NULL); _exit(127); }
    int64_t until = now_ns() + 10000000000LL; int up = 0, st;
    while (now_ns() < until && !up) {
        if (waitpid(p, &st, WNOHANG) == p) { fprintf(stderr, "rg_test: supervisor exited (status %d) - stack did not start\n", WIFEXITED(st) ? WEXITSTATUS(st) : -1); printf("ERROR supervisor exited\n"); exit(1); }
        ctl_t *c = NULL; int fd = shm_open(SHM_NAME, O_RDWR, 0666); if (fd >= 0) { c = mmap(NULL, sizeof(ctl_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd); if (c == MAP_FAILED) c = NULL; }
        if (c) { C = c; if (C->cam_gen && C->info_ready && C->pid_sup == p) { up = 1; break; } } sleep_ns(10000000); }
    if (!up) { fprintf(stderr, "rg_test: stack did not start within 10 s (camera driver or infotainment not up)\n"); printf("ERROR stack did not start\n"); fflush(stdout); kill(p, SIGKILL);
        int r = system("slay -9 -f plms gear_svc cam_drv rear_view infotainment screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline >/dev/null 2>&1"); (void)r; exit(1); }   /* they hold our stdout (ssh) */
}
/* Evidence of who (re)started cam_drv: name of the parent process of the running cam_drv, from /proc/<pid>/exefile. */
static const char *cam_parent(void) {
    static char b[64]; char path[48]; int pp = C->pid_cam_parent; snprintf(b, sizeof(b), "unknown");
    if (pp <= 0) return b;
    snprintf(path, sizeof(path), "/proc/%d/exefile", pp);
    FILE *f = fopen(path, "r"); if (!f) return b;
    size_t n = fread(b, 1, sizeof(b) - 1, f); fclose(f); b[n] = 0;
    for (char *q = b; *q; q++) if (*q == ' ' || *q == '\n') *q = '_';
    const char *s = strrchr(b, '/'); if (s) memmove(b, s + 1, strlen(s));
    return b[0] ? b : "unknown";
}
static void print_par(const char *when) {
    printf("PAR %s sup=%s cam_pid=%d cam_parent_pid=%d cam_parent=%s supervisor_pid=%d restarts_cam=%d screen_view_pid=%d restarts_screen_view=%d\n", when, sup_kind, C->pid_cam_self,
           C->pid_cam_parent, cam_parent(), C->pid_sup, C->restarts_cam, C->pid_scr, C->restarts_scr);
    fflush(stdout);
}
static void teardown(void) {
    print_par("end");
    if (C->sup_plms) { int r = system("slay -9 -f plms >/dev/null 2>&1"); (void)r; }   /* stop PLMS first, or it restarts cam_drv */
    if (C->ai_mode || C->depth_mode) { int r = system("slay -9 -f can_vloop >/dev/null 2>&1"); (void)r; }
    C->quit = 1; kill(C->pid_sup, SIGKILL);
    int ps[9] = {C->pid_gear, C->pid_cam, C->pid_view, C->pid_info, C->pid_cam_self, C->pid_scr, C->pid_ai, C->pid_tx, C->pid_depth};
    for (int i = 0; i < 9; i++) if (ps[i] > 0) kill(ps[i], SIGKILL);
    sleep_ns(300000000LL); while (waitpid(-1, NULL, WNOHANG) > 0) { }
}
static int wait_cam_healthy(int64_t since) {   /* a probe after `since` succeeded and frames are progressing */
    int64_t until = now_ns() + 8000000000LL;
    while (now_ns() < until) {
        if (C->pid_cam > 0 && !C->kill_pending && C->t_probe_ok > since && now_ns() - C->t_progress < 150000000LL) return 1;
        sleep_ns(5000000);
    }
    return 0;
}
static void warm_arp(void) {
    int w = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in h; memset(&h, 0, sizeof(h)); h.sin_family = AF_INET; h.sin_port = htons(9); inet_pton(AF_INET, C->host_ip, &h.sin_addr);
    for (int i = 0; i < 5; i++) { sendto(w, "w", 1, 0, (struct sockaddr *)&h, sizeof(h)); sleep_ns(100000000LL); } close(w);
}

static int run_c4(const char *fault, const char *timing, int n) {
    int A = timing[0] == 'A';
    int latched = !strstr(fault, "_auto") && strcmp(fault, "none");
    for (int ep = 1; ep <= n; ep++) {
        int64_t t_reset = now_ns();
        C->latch_cam = 0;
        if (ep > 1 || 1) { if (C->pid_cam > 0) kill(C->pid_cam, SIGKILL); sleep_ns(50000000LL); }
        int healthy = wait_cam_healthy(t_reset);
        sleep_ns(700000000LL);
        int64_t d = A ? jit(1000000000LL) : 800000000LL;
        int64_t K = 0, tR = 0;
        if (latched) C->latch_cam = 1;
        if (!A) { tR = now_ns(); send_R(fault, timing, ep); sleep_ns(d); }
        if (strcmp(fault, "none")) {
            const char *f = fault; int r = 0;
            if (!strncmp(f, "dead", 4) || !strncmp(f, "crash_auto", 10)) { if (C->pid_cam > 0) kill(C->pid_cam, SIGKILL); }
            else r = cam_fault_write(!strncmp(f, "freeze", 6) ? 'f' : !strcmp(f, "block") ? 'b' : !strcmp(f, "black") ? 'k' : 'x');
            K = now_ns(); printf("K %d %s %s %lld healthy=%d write=%d\n", ep, fault, timing, (long long)K, healthy, r);
        } else { K = now_ns(); printf("K %d %s %s %lld healthy=%d write=0\n", ep, fault, timing, (long long)K, healthy); }
        if (A) { sleep_ns(d); tR = now_ns(); send_R(fault, timing, ep); }
        sleep_ns(1500000000LL);
        send_D();
        printf("EP %d %s %s K=%lld R=%lld d=%lld healthy=%d detect=%lld kill=%lld death=%lld restarts_cam=%d view_alive=%d\n", ep, fault, timing, (long long)K, (long long)tR, (long long)d, healthy,
               (long long)C->t_detect, (long long)C->t_kill, (long long)C->t_death, C->restarts_cam, C->pid_view > 0 && kill(C->pid_view, 0) == 0);
        C->t_detect = C->t_kill = C->t_death = 0;
        fflush(stdout);
        sleep_ns(400000000LL);
    }
    return 0;
}
static int run_bench(const char *cond, int n) {
    const int64_t TAIL = 1500000000LL;
    if (!strcmp(cond, "crash")) {
        int eps = (n + 5) / 6;
        for (int e = 1; e <= eps; e++) {
            while (!C->info_ready) sleep_ns(10000000);
            int64_t tk = now_ns(); kill(C->pid_info, SIGKILL); printf("K %d crash x %lld\n", e, (long long)tk);
            for (int j = 0; j < 6; j++) {
                int64_t at = tk + 100000000LL + j * 500000000LL + jit(30000000LL); while (now_ns() < at) sleep_ns(2000000);
                send_R("crash", "x", e); sleep_ns(300000000LL); send_D();
            }
            while (now_ns() < tk + 6000000000LL) sleep_ns(10000000);
        }
    } else if (!strncmp(cond, "cam", 3)) {
        char k = !strcmp(cond, "camcrash") ? 'c' : !strcmp(cond, "camspin") ? 's' : 'b';
        for (int ep = 1; ep <= n; ep++) {
            int64_t t_reset = now_ns(); if (ep > 1) wait_cam_healthy(t_reset - 3000000000LL); sleep_ns(700000000LL);
            int r = cam_fault_write(k); int64_t K = now_ns(); printf("K %d %s x %lld write=%d\n", ep, cond, (long long)K, r);
            sleep_ns(100000000LL + jit(400000000LL)); send_R(cond, "x", ep); sleep_ns(500000000LL); send_D(); sleep_ns(800000000LL);
        }
    } else {
        if (!strcmp(cond, "stop")) { kill(C->pid_info, SIGSTOP); printf("K 1 stop x %lld\n", (long long)now_ns()); }
        else if (!strcmp(cond, "hang")) { kill(C->pid_info, SIGUSR1); printf("K 1 hang x %lld\n", (long long)now_ns()); }
        sleep_ns(500000000LL);
        for (int i = 1; i <= n; i++) { sleep_ns(300000000LL + jit(33000000LL)); send_R(cond, "x", i); sleep_ns(400000000LL); send_D(); }
    }
    sleep_ns(TAIL);
    return 0;
}
/* C7: infotainment CPU load (hog, all CPUs busy for 3 s) in variant A/B/C, R at K + 0.2 s + U(0, 2.8 s), gear R held 2.5 s,
 * observed until R + 3.0 s. K = hog started (right after fork). The harness (priority 60) also SIGKILLs the hog at K + 3.3 s. */
static int run_c7(const char *var, int n) {
    for (int ep = 1; ep <= n; ep++) {
        int healthy = wait_cam_healthy(0);
        sleep_ns(700000000LL);
        int rs0 = C->restarts_cam; pid_t view0 = C->pid_view; C->t_hog_start = 0;
        int64_t d = 200000000LL + jit(2800000000LL);
        pid_t h = fork();
        if (h == 0) { if (rg_pin_on()) rg_runmask(RG_SAFE_MASK, RG_SAFE_MASK, NULL, NULL);   /* C10: the infotainment load stays on the safety cores */
                      execl(BASE "hog", "hog", var, "3000", (char *)NULL); _exit(127); }
        int64_t K = now_ns();
        printf("K %d %s x %lld healthy=%d\n", ep, var, (long long)K, healthy);
        int64_t tR = 0, tD = 0, t_exit = 0; int st = -1, hkill = 0, reaped = 0;
        for (;;) {
            int64_t now = now_ns();
            if (!tR && now >= K + d) { tR = now_ns(); send_R(var, "x", ep); }
            if (tR && !tD && now >= tR + 2500000000LL) { send_D(); tD = now_ns(); }
            if (!reaped) { int s; pid_t r = waitpid(h, &s, WNOHANG); if (r == h) { reaped = 1; t_exit = now_ns(); st = WIFEXITED(s) ? WEXITSTATUS(s) : 1000 + WTERMSIG(s); } }
            if (!reaped && now >= K + 3300000000LL && !hkill) { kill(h, SIGKILL); hkill = 1; }
            if (tR && now >= tR + 3000000000LL && reaped) break;
            sleep_ns(2000000LL);
        }
        printf("EP %d %s K=%lld R=%lld d=%lld healthy=%d hog_start=%lld hog_exit=%lld hog_status=%d harness_kill=%d rs_cam=%d view_same=%d view_alive=%d sup_alive=%d\n",
               ep, var, (long long)K, (long long)tR, (long long)d, healthy, (long long)C->t_hog_start, (long long)t_exit, st, hkill, C->restarts_cam - rs0,
               C->pid_view == view0, C->pid_view > 0 && kill(C->pid_view, 0) == 0, kill(C->pid_sup, 0) == 0);
        fflush(stdout);
        sleep_ns(1200000000LL);
    }
    return 0;
}
/* C8: driver faults (same injection as C6: F-crash, F-spin, F-block), R at K + 0.2 s + U(0, 2.8 s), held 2.5 s, observed to R + 3.0 s.
 * Restart of cam_drv by the builtin supervisor (default) or by PLMS (RG_SUP=plms). Recovery = cam_ready - K. */
static int run_c8(const char *fault, int n) {
    char k = !strcmp(fault, "crash") ? 'c' : !strcmp(fault, "spin") ? 's' : !strcmp(fault, "block") ? 'b' : 0;
    for (int ep = 1; ep <= n; ep++) {
        int healthy = wait_cam_healthy(0);
        sleep_ns(700000000LL);
        int rs0 = C->restarts_cam; pid_t view0 = C->pid_view, cam0 = C->pid_cam;
        C->t_detect = C->t_kill = C->t_death = 0;
        int64_t d = 200000000LL + jit(2800000000LL);
        int r = k ? cam_fault_write(k) : 0;
        int64_t K = now_ns();
        printf("K %d %s x %lld healthy=%d write=%d\n", ep, fault, (long long)K, healthy, r);
        while (now_ns() < K + d) sleep_ns(1000000LL);
        int64_t tR = now_ns(); send_R(fault, "x", ep);
        sleep_ns(2500000000LL); send_D();
        while (now_ns() < tR + 3000000000LL) sleep_ns(5000000LL);
        int64_t cr = C->t_cam_ready > K ? C->t_cam_ready : -1, po = C->t_probe_ok > K ? C->t_probe_ok : -1;
        printf("EP %d %s sup=%s K=%lld R=%lld d=%lld healthy=%d detect=%lld kill=%lld death=%lld cam_ready=%lld probe_ok=%lld rs_cam=%d cam_pid_changed=%d view_same=%d view_alive=%d sup_alive=%d cam_parent=%s\n",
               ep, fault, sup_kind, (long long)K, (long long)tR, (long long)d, healthy, (long long)(C->t_detect > K ? C->t_detect : -1), (long long)(C->t_kill > K ? C->t_kill : -1),
               (long long)(C->t_death > K ? C->t_death : -1), (long long)cr, (long long)po, C->restarts_cam - rs0, C->pid_cam != cam0,
               C->pid_view == view0, C->pid_view > 0 && kill(C->pid_view, 0) == 0, kill(C->pid_sup, 0) == 0, cam_parent());
        fflush(stdout);
        sleep_ns(1200000000LL);
    }
    return 0;
}
/* C9: AI distance coexistence (docs/concept.md C9). cond: none (N0 when the stack runs with RG_AI=off, N1 with AI on), crash, spin, block, mem.
 * One episode = two phases:
 *   P1 (C9-3, fault while the distance is shown): R, 1.2 s later the AI fault K1 (none: marker only), R held 1.2 s more, D.
 *      Measures the time from K1 to the first frame / message that says NO DISTANCE, and that no old distance is shown as fresh.
 *   P2 (pre-registered T_img): healthy AI again (restarted), fault K2, R at K2 + 0.2 s + U(0, 2.8 s), held 2.5 s, observed to R + 3.0 s.
 * Between the phases and episodes a faulty ai_dist is killed (the supervisor restarts it) and the harness waits until the new one has
 * loaded the model. R lines carry the phase as the timing field (P1 / P2). */
static const ai_shm_t *AI;
static const ai_shm_t *ai_map(void) {
    if (!AI) { int fd = shm_open(AI_SHM, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(ai_shm_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) AI = p; } }
    return AI;
}
static int ai_ready(int64_t since, int64_t tmo) {   /* an ai_dist started after `since` has loaded the model and its heartbeat runs */
    int64_t until = now_ns() + tmo;
    while (now_ns() < until) {
        const ai_shm_t *a = ai_map();
        if (a && (C->ai_mode == 2 ? C->pid_view : C->pid_ai) > 0 && a->t_start > since && a->t_ready > since && now_ns() - a->t_beat < 100000000LL && !a->fault) return 1;
        sleep_ns(5000000LL);
    }
    return 0;
}
static int ai_reset(void) {   /* kill the (possibly faulty) ai_dist (RG_AI=inline: rear_view_inline, C9b); the supervisor restarts it */
    int64_t t = now_ns(); pid_t p = C->ai_mode == 2 ? C->pid_view : C->pid_ai;
    if (p > 0) kill(p, SIGKILL);
    return ai_ready(t, 8000000000LL);
}
static void ai_inject(char f) { C->ai_fault = f; __sync_synchronize(); C->ai_fault_seq++; }
static int run_c9(const char *cond, int n) {
    char k = !strcmp(cond, "crash") ? 'c' : !strcmp(cond, "spin") ? 's' : !strcmp(cond, "block") ? 'b' : !strcmp(cond, "mem") ? 'm' : 0;
    int ai = C->ai_mode;
    if (ai) { int r = ai_ready(0, 15000000000LL); printf("AIREADY %d t_ready=%lld\n", r, AI ? (long long)AI->t_ready : -1LL); }
    for (int ep = 1; ep <= n; ep++) {
        int healthy = wait_cam_healthy(0), aiok = ai ? (k ? ai_reset() : ai_ready(0, 8000000000LL)) : 0;
        int rs_ai0 = C->restarts_ai, rs_view0 = C->restarts_view; pid_t view0 = C->pid_view;
        sleep_ns(500000000LL);
        /* phase 1 */
        send_R(cond, "P1", ep); sleep_ns(1200000000LL);
        uint32_t nres1 = AI ? AI->n_results : 0;
        int64_t K1 = now_ns(); if (k) ai_inject(k);
        printf("K %d %s P1 %lld healthy=%d ai_ok=%d nres=%u\n", ep, cond, (long long)K1, healthy, aiok, nres1); fflush(stdout);
        sleep_ns(1200000000LL); send_D();
        int64_t ack1 = AI && AI->t_fault > K1 ? AI->t_fault : -1; uint32_t mem1 = AI ? AI->mem_mb : 0, sp1 = AI ? AI->spin_prio : 0;
        sleep_ns(300000000LL);
        int aiok2 = ai ? (k ? ai_reset() : 1) : 0; int healthy2 = wait_cam_healthy(0);
        sleep_ns(700000000LL);
        /* phase 2 */
        int64_t d = 200000000LL + jit(2800000000LL);
        int64_t K2 = now_ns(); if (k) ai_inject(k);
        printf("K %d %s P2 %lld healthy=%d ai_ok=%d\n", ep, cond, (long long)K2, healthy2, aiok2); fflush(stdout);
        while (now_ns() < K2 + d) sleep_ns(1000000LL);
        int64_t tR = now_ns(); send_R(cond, "P2", ep);
        sleep_ns(2500000000LL); send_D();
        while (now_ns() < tR + 3000000000LL) sleep_ns(5000000LL);
        int64_t ack2 = AI && AI->t_fault > K2 ? AI->t_fault : -1;
        printf("EP %d %s ai=%d K1=%lld K2=%lld R2=%lld d=%lld ack1=%lld ack2=%lld mem_mb1=%u mem_mb2=%u spin_prio1=%u spin_prio2=%u rs_ai=%d rs_view=%d ai_wd_kill=%lld view_same=%d view_alive=%d sup_alive=%d\n",
               ep, cond, ai, (long long)K1, (long long)K2, (long long)tR, (long long)d, (long long)ack1, (long long)ack2, mem1, AI ? AI->mem_mb : 0, sp1, AI ? AI->spin_prio : 0,
               C->restarts_ai - rs_ai0, C->restarts_view - rs_view0, (long long)C->t_ai_kill, C->pid_view == view0, C->pid_view > 0 && kill(C->pid_view, 0) == 0, kill(C->pid_sup, 0) == 0);
        fflush(stdout);
        if (k && ai) ai_reset();
        sleep_ns(800000000LL);
    }
    return 0;
}
/* C9c: depth distance coexistence (docs/concept.md C9c). Same two phases as C9, but the fault goes to ai_depth (depth_fault_seq):
 *   P1 (C9c-3): R, 1.2 s later the depth fault K1, R held 1.2 s more, D.   P2 (T_img): healthy depth again, fault K2, R at K2 + U(0.2, 3.0 s),
 *   held 2.5 s, observed to R + 3.0 s. Between phases / episodes a faulty ai_depth is killed and the harness waits until the new one has loaded
 *   the model. ai_dist (RG_AI) runs alongside untouched. EP lines add the depth fields; the D-spin priorities of every compute thread are
 *   printed (spin_thr=tid:policy:prio,...). */
static const depth_shm_t *DP;
static const depth_shm_t *dp_map(void) {
    if (!DP) { int fd = shm_open(DEPTH_SHM, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(depth_shm_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) DP = p; } }
    return DP;
}
static int dp_ready(int64_t since, int64_t tmo) {
    int64_t until = now_ns() + tmo;
    while (now_ns() < until) {
        const depth_shm_t *a = dp_map();
        if (a && C->pid_depth > 0 && a->t_start > since && a->t_ready > since && now_ns() - a->t_beat < 300000000LL && !a->fault) return 1;
        sleep_ns(5000000LL);
    }
    return 0;
}
static int dp_reset(void) { int64_t t = now_ns(); if (C->pid_depth > 0) kill(C->pid_depth, SIGKILL); return dp_ready(t, 15000000000LL); }
static void dp_inject(char f) { C->depth_fault = f; __sync_synchronize(); C->depth_fault_seq++; }
static void dp_threads(char *b, size_t n, int spin) {   /* tid:policy:prio per compute thread */
    b[0] = 0; if (!DP) return;
    for (uint32_t i = 0; i < DP->nthr && i < DEPTH_MAXTHR; i++) {
        size_t l = strlen(b);
        if (spin) snprintf(b + l, n - l, "%s%d:%d:%d", i ? "," : "", DP->spin_tid[i], DP->spin_pol[i], DP->spin_prio_t[i]);
        else snprintf(b + l, n - l, "%s%d:%d:%d(inh %d:%d)", i ? "," : "", DP->thr_tid[i], DP->thr_pol[i], DP->thr_prio[i], DP->thr_inh_pol[i], DP->thr_inh_prio[i]);
    }
}
static int run_c9c(const char *cond, int n) {
    char k = !strcmp(cond, "crash") ? 'c' : !strcmp(cond, "spin") ? 's' : !strcmp(cond, "block") ? 'b' : !strcmp(cond, "mem") ? 'm' : 0;
    int dm = C->depth_mode, am = C->ai_mode; char tb[400];
    if (dm) { int r = dp_ready(0, 20000000000LL); dp_threads(tb, sizeof(tb), 0); printf("DEPTHREADY %d t_ready=%lld threads=%s sporadic=%d\n", r, DP ? (long long)DP->t_ready : -1LL, tb, SCHED_SPORADIC); }
    if (am) { int r = ai_ready(0, 15000000000LL); printf("AIREADY %d\n", r); }
    fflush(stdout);
    for (int ep = 1; ep <= n; ep++) {
        int healthy = wait_cam_healthy(0), dok = dm ? (k ? dp_reset() : dp_ready(0, 8000000000LL)) : 0;
        int rs_d0 = C->restarts_depth, rs_view0 = C->restarts_view, rs_ai0 = C->restarts_ai; pid_t view0 = C->pid_view;
        sleep_ns(500000000LL);
        send_R(cond, "P1", ep); sleep_ns(1200000000LL);
        uint32_t nres1 = DP ? DP->n_results : 0;
        int64_t K1 = now_ns(); if (k && dm) dp_inject(k);
        printf("K %d %s P1 %lld healthy=%d depth_ok=%d nres=%u\n", ep, cond, (long long)K1, healthy, dok, nres1); fflush(stdout);
        sleep_ns(1200000000LL); send_D();
        int64_t ack1 = DP && DP->t_fault > K1 ? DP->t_fault : -1; uint32_t mem1 = DP ? DP->mem_mb : 0, sp1 = DP ? DP->spin_prio : 0;
        char st1[200]; dp_threads(st1, sizeof(st1), 1);
        sleep_ns(300000000LL);
        int dok2 = dm ? (k ? dp_reset() : 1) : 0; int healthy2 = wait_cam_healthy(0);
        sleep_ns(700000000LL);
        int64_t d = 200000000LL + jit(2800000000LL);
        int64_t K2 = now_ns(); if (k && dm) dp_inject(k);
        printf("K %d %s P2 %lld healthy=%d depth_ok=%d\n", ep, cond, (long long)K2, healthy2, dok2); fflush(stdout);
        while (now_ns() < K2 + d) sleep_ns(1000000LL);
        int64_t tR = now_ns(); send_R(cond, "P2", ep);
        sleep_ns(2500000000LL); send_D();
        while (now_ns() < tR + 3000000000LL) sleep_ns(5000000LL);
        int64_t ack2 = DP && DP->t_fault > K2 ? DP->t_fault : -1;
        char st2[200]; dp_threads(st2, sizeof(st2), 1);
        printf("EP %d %s depth=%d ai=%d K1=%lld K2=%lld R2=%lld d=%lld ack1=%lld ack2=%lld mem_mb1=%u mem_mb2=%u spin_prio1=%u spin_prio2=%u spin_thr1=%s spin_thr2=%s rs_depth=%d rs_ai=%d rs_view=%d depth_wd_kill=%lld nres=%u fitfail=%u view_same=%d view_alive=%d sup_alive=%d\n",
               ep, cond, dm, am, (long long)K1, (long long)K2, (long long)tR, (long long)d, (long long)ack1, (long long)ack2, mem1, DP ? DP->mem_mb : 0, sp1, DP ? DP->spin_prio : 0,
               st1[0] ? st1 : "-", st2[0] ? st2 : "-", C->restarts_depth - rs_d0, C->restarts_ai - rs_ai0, C->restarts_view - rs_view0, (long long)C->t_depth_kill,
               DP ? DP->n_results : 0, DP ? DP->n_fit_fail : 0, C->pid_view == view0, C->pid_view > 0 && kill(C->pid_view, 0) == 0, kill(C->pid_sup, 0) == 0);
        fflush(stdout);
        if (k && dm) dp_reset();
        sleep_ns(800000000LL);
    }
    return 0;
}
int main(int argc, char **argv) {
    if (getenv("RG_SUP") && !strcmp(getenv("RG_SUP"), "builtin")) sup_kind = "builtin";
    printf("PIN ncpu=%d pin=%s safe_mask=0x%x ai_mask=0x%x\n", rg_ncpu(), rg_pin_on() ? "on" : "off", RG_SAFE_MASK, RG_AI_MASK);   /* C10 */
    if (argc >= 5 && !strcmp(argv[1], "c9c")) {   /* rg_test c9c <none|crash|spin|block|mem> <n> <seed>   (RG_AI=off RG_DEPTH=off for D0) */
        set_rr(60);
        const char *host = getenv("RG_HOST") ? getenv("RG_HOST") : DEFAULT_HOST_IP;
        srand(atoi(argv[4]));
        printf("CFG test=c9c cond=%s n=%d seed=%s sup=%s ai_env=%s depth_env=%s depth_stale_ms=%d det_stale_ms=%d window=0.2-3.0s cam=%s\n", argv[2], atoi(argv[3]), argv[4], sup_kind,
               getenv("RG_AI") ? getenv("RG_AI") : "auto", getenv("RG_DEPTH") ? getenv("RG_DEPTH") : "auto", (int)(DEPTH_STALE_NS / 1000000), (int)(AI_STALE_NS / 1000000),
               getenv("RG_CAM") ? getenv("RG_CAM") : "default");
        fflush(stdout);
        int64_t t0 = now_ns();
        start_stack("iso", 0, host); print_par("start");
        printf("AI mode=%d depth_mode=%d pid_ai=%d pid_depth=%d pid_tx=%d\n", C->ai_mode, C->depth_mode, C->pid_ai, C->pid_depth, C->pid_tx); fflush(stdout);
        warm_arp(); sleep_ns(1200000000LL);
        run_c9c(argv[2], atoi(argv[3]));
        printf("DEPTHEND restarts_depth=%d restarts_ai=%d restarts_tx=%d depth_results=%u depth_fit_fail=%u ai_results=%u run_s=%.1f\n", C->restarts_depth, C->restarts_ai, C->restarts_tx,
               DP ? DP->n_results : 0, DP ? DP->n_fit_fail : 0, ai_map() ? AI->n_results : 0, (now_ns() - t0) / 1e9);
        teardown();
        printf("END %u\n", rid);
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "c9")) {   /* rg_test c9 <none|crash|spin|block|mem> <n> <seed>   (RG_AI=off for N0) */
        set_rr(60);
        const char *host = getenv("RG_HOST") ? getenv("RG_HOST") : DEFAULT_HOST_IP;
        srand(atoi(argv[4]));
        printf("CFG test=c9 cond=%s n=%d seed=%s sup=%s ai_env=%s stale_ms=%d window=0.2-3.0s cam=%s\n", argv[2], atoi(argv[3]), argv[4], sup_kind,
               getenv("RG_AI") ? getenv("RG_AI") : "auto", (int)(AI_STALE_NS / 1000000), getenv("RG_CAM") ? getenv("RG_CAM") : "default");
        fflush(stdout);
        start_stack("iso", 0, host); print_par("start");
        printf("AI mode=%d pid_ai=%d pid_tx=%d\n", C->ai_mode, C->pid_ai, C->pid_tx); fflush(stdout);
        warm_arp(); sleep_ns(1200000000LL);
        run_c9(argv[2], atoi(argv[3]));
        printf("AIEND restarts_ai=%d restarts_tx=%d n_results=%u\n", C->restarts_ai, C->restarts_tx, AI ? AI->n_results : 0);
        teardown();
        printf("END %u\n", rid);
        return 0;
    }
    if (argc >= 5 && (!strcmp(argv[1], "c7") || !strcmp(argv[1], "c8"))) {   /* rg_test c7 <A|B|C> <n> <seed> | rg_test c8 <crash|spin|block|none> <n> <seed> */
        set_rr(60);
        const char *host = getenv("RG_HOST") ? getenv("RG_HOST") : DEFAULT_HOST_IP;
        srand(atoi(argv[4]));
        printf("CFG test=%s cond=%s n=%d seed=%s sup=%s window=0.2-3.0s probe_ms=%d stall_ms=%d\n", argv[1], argv[2], atoi(argv[3]), argv[4], sup_kind, (int)(PROBE_PERIOD_NS / 1000000), (int)(STALL_NS / 1000000));
        fflush(stdout);
        start_stack("iso", 0, host); print_par("start"); warm_arp(); sleep_ns(1200000000LL);
        if (argv[1][1] == '7') run_c7(argv[2], atoi(argv[3])); else run_c8(argv[2], atoi(argv[3]));
        teardown();
        printf("END %u\n", rid);
        return 0;
    }
    if (argc < 6) { fprintf(stderr, "usage: rg_test c4 <fault> <A|B> <n> <seed> | rg_test bench <iso|mono> <cond> <n> <seed>\n"); return 2; }
    set_rr(60);
    const char *host = getenv("RG_HOST") ? getenv("RG_HOST") : DEFAULT_HOST_IP;
    if (!strcmp(argv[1], "c4")) {
        srand(atoi(argv[5])); printf("CFG test=c4 sup=%s fault=%s timing=%s n=%d seed=%s fresh_ms=%d warn_after_ms=%d probe_ms=%d stall_ms=%d\n", sup_kind, argv[2], argv[3], atoi(argv[4]), argv[5], (int)(FRESH_NS / 1000000), (int)(WARN_AFTER_NS / 1000000), (int)(PROBE_PERIOD_NS / 1000000), (int)(STALL_NS / 1000000));
        start_stack("iso", 0, host); print_par("start"); warm_arp(); sleep_ns(1200000000LL);
        run_c4(argv[2], argv[3], atoi(argv[4]));
    } else {
        srand(atoi(argv[5])); const char *mode = argv[2], *cond = argv[3]; int n = atoi(argv[4]);
        printf("CFG test=bench sup=%s mode=%s cond=%s n=%d seed=%s\n", sup_kind, mode, cond, n, argv[5]);
        start_stack(mode, !strcmp(cond, "crash") ? 0 : 0, host);
        print_par("start");
        if (!strcmp(cond, "crash")) C->info_init_ms = 5000;     /* from now on the head unit needs 5 s to come back */
        warm_arp(); sleep_ns(1200000000LL);
        run_bench(cond, n);
    }
    teardown();
    printf("END %u\n", rid);
    return 0;
}
