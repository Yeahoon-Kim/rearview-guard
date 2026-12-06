/* cam_drv: camera driver as a QNX resource manager (/dev/rg_cam0), priority 45. A user-space process, not a kernel module.
 * Produces a synthetic 30 fps frame (moving square, sequence number, capture time, checksum). read() returns the latest frame.
 * Fault-injection hook (simulated driver bugs): write "F<c>\n" to the device; the handler replies first, then misbehaves:
 *   c = crash (NULL write -> SIGSEGV), s = spin (infinite loop in the handler thread, self-exit after 3 s as a test safety),
 *   b = block (hold the frame lock forever), f = freeze (stop producing new frames, keep serving the last one),
 *   k = black (fresh frames, all black, valid checksum), x = corrupt (fresh frames, pixels damaged, checksum wrong), 0 = clear. */
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include "rg.h"
#include "scene.h"

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static uint8_t cur[FRAME_BYTES];
static frame_hdr_t curh;
static volatile int f_freeze, f_black, f_corrupt;
static ctl_t *C;
static int src_mode;                  /* 0 default, 1 scene, 2 raw video file (see scene.h) */
static uint8_t *raw_buf; static int raw_n;
static uint8_t base_img[FRAME_BYTES];

static void *synth(void *arg) {
    (void)arg;
    static uint8_t img[FRAME_BYTES];
    int64_t next = now_ns(); uint32_t seq = 0;
    for (;;) {
        next += FRAME_PERIOD_NS;
        struct timespec ts = {next / 1000000000LL, next % 1000000000LL};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        if (f_freeze) continue;
        int64_t t = now_ns();
        seq++;
        int bx = (int)((seq * 4) % (W - 40)), by = 76 + (int)((seq / 3) % 40);
        if (src_mode == 1) { memcpy(img, base_img, FRAME_BYTES); scene_dynamic(img, seq); stamp(img, seq); }
        else if (src_mode == 2) { memcpy(img, raw_buf + (size_t)(seq % raw_n) * FRAME_BYTES, FRAME_BYTES); stamp(img, seq); }
        else
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                uint8_t p = (uint8_t)(40 + (x * 60) / W + (y * 40) / H);
                if (x >= bx && x < bx + 40 && y >= by && y < by + 40) p = 240;
                if (y > H - 20 && ((x / 16) & 1)) p = 120;
                img[y * W + x] = p;
            }
        if (f_black) memset(img, 0, FRAME_BYTES);
        uint32_t cs = pix_csum(img, NULL);
        if (f_corrupt) { for (int i = 0; i < FRAME_BYTES; i += 7) img[i] ^= 0x5a; }   /* damage after the checksum was taken */
        pthread_mutex_lock(&mu);
        memcpy(cur, img, FRAME_BYTES);
        curh.magic = FMAGIC; curh.seq = seq; curh.t_cap = t; curh.w = W; curh.h = H; curh.csum = cs;
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb) {
    int rc = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (rc != EOK) return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    static uint8_t out[FRAME_TOTAL];
    pthread_mutex_lock(&mu);
    if (curh.seq == 0) { pthread_mutex_unlock(&mu); return EAGAIN; }   /* no frame produced yet (just started) */
    memcpy(out, &curh, sizeof(curh));
    memcpy(out + sizeof(curh), cur, FRAME_BYTES);
    pthread_mutex_unlock(&mu);
    size_t n = msg->i.nbytes < FRAME_TOTAL ? msg->i.nbytes : FRAME_TOTAL;
    _IO_SET_READ_NBYTES(ctp, n);
    SETIOV(ctp->iov, out, n);
    return _RESMGR_NPARTS(1);
}

struct fake_dev { volatile int reg; };
static struct fake_dev *volatile dev_state = NULL;   /* never initialized: a classic driver bug */
static int io_write(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb) {
    int rc = iofunc_write_verify(ctp, msg, ocb, NULL);
    if (rc != EOK) return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    char cmd[16]; memset(cmd, 0, sizeof(cmd));
    size_t n = msg->i.nbytes < 15 ? msg->i.nbytes : 15;
    if (resmgr_msgread(ctp, cmd, n, sizeof(msg->i)) < 0) return errno;
    if (cmd[0] != 'F') return EINVAL;
    char k = cmd[1];
    if (k == '0') { f_freeze = f_black = f_corrupt = 0; _IO_SET_WRITE_NBYTES(ctp, msg->i.nbytes); return _RESMGR_NPARTS(0); }
    if (k == 'f') f_freeze = 1;
    else if (k == 'k') f_black = 1;
    else if (k == 'x') f_corrupt = 1;
    if (k == 'f' || k == 'k' || k == 'x') { C->t_fault = now_ns(); _IO_SET_WRITE_NBYTES(ctp, msg->i.nbytes); return _RESMGR_NPARTS(0); }
    MsgReply(ctp->rcvid, (int)msg->i.nbytes, NULL, 0);   /* reply first so the caller is not stuck, then misbehave */
    C->t_fault = now_ns();
    if (k == 'c') { dev_state->reg = 1; }
    else if (k == 's') {
        volatile double x = 1.0; int64_t t0 = now_ns();
        for (;;) { for (int i = 0; i < 2000; i++) x = x * 1.0000001 + 0.5; if (now_ns() - t0 > SPIN_SAFETY_NS) _exit(99); }
    } else if (k == 'b') { pthread_mutex_lock(&mu); for (;;) sleep(1000); }
    return _RESMGR_NOREPLY;
}

int main(void) {
    /* C10 CPU pinning: PLMS starts this process with an inherit mask of all CPUs (seen in the kernel samples: the frame thread ran on cores
     * 2-3 although PLMS itself is on 0-1), so the driver pins itself (runmask and inherit mask) to the safety cores as its first action. Before that (the dynamic loader) it can
     * run on any core for a moment; a "runmask" key that the PLMS binary knows was not accepted in our configuration tries. */
    if (rg_pin_on()) {
        unsigned rm = 0, im = 0;
        if (rg_runmask(RG_SAFE_MASK, RG_SAFE_MASK, &rm, &im) < 0) perror("cam_drv: runmask");
        else fprintf(stderr, "cam_drv: pinned to 0x%x (was runmask 0x%x, inherit mask 0x%x)\n", RG_SAFE_MASK, rm, im);
    }
    set_rr(45);
    C = map_ctl(0);
    const char *cs = getenv("RG_CAM");
    if (cs && !strcmp(cs, "scene")) { src_mode = 1; scene_base(base_img); }
    else if (cs && !strncmp(cs, "raw:", 4)) {
        FILE *f = fopen(cs + 4, "rb"); if (!f) { perror("RG_CAM raw file"); return 1; }
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET); raw_n = (int)(sz / FRAME_BYTES);
        if (raw_n < 1) { fprintf(stderr, "raw file has no complete 256x192 frame\n"); return 1; }
        raw_buf = malloc((size_t)raw_n * FRAME_BYTES); if (!raw_buf || fread(raw_buf, FRAME_BYTES, raw_n, f) != (size_t)raw_n) { perror("read raw"); return 1; }
        fclose(f); src_mode = 2;
    }
    /* Latch test hook with the default PLMS restart: PLMS restarts cam_drv whatever the latch says, so a restarted driver stays
     * unregistered (no /dev/rg_cam0 = camera dead) until the latch is released. With RG_SUP=builtin the supervisor enforces it. */
    while (C->sup_plms && C->latch_cam && !C->quit) sleep_ns(10000000LL);
    if (C->quit) return 0;                                         /* stack is being stopped */
    dispatch_t *dpp = dispatch_create();
    resmgr_attr_t ra; resmgr_connect_funcs_t cf; resmgr_io_funcs_t iof; iofunc_attr_t attr;
    memset(&ra, 0, sizeof(ra)); ra.nparts_max = 1; ra.msg_max_size = 512;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cf, _RESMGR_IO_NFUNCS, &iof);
    iof.read = io_read; iof.write = io_write;
    iofunc_attr_init(&attr, S_IFNAM | 0666, NULL, NULL);
    pthread_t th; pthread_create(&th, NULL, synth, NULL);
    if (!dpp || resmgr_attach(dpp, &ra, CAM_DEV, _FTYPE_ANY, 0, &cf, &iof, &attr) < 0) { perror("resmgr_attach"); return 1; }
    C->pid_cam_self = getpid(); C->pid_cam_parent = getppid(); C->t_cam_ready = now_ns(); C->cam_gen++;
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) { ctp = dispatch_block(ctp); if (!ctp) break; dispatch_handler(ctp); }
    return 0;
}
