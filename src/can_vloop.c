/* can_vloop: virtual loopback CAN "controller" built on the QNX SDP's libcan (hw/libcan.h), for the AI distance message (optional, RG_AI).
 *   can_vloop [unit=9]    -> /dev/can<unit>/tx0 and /dev/can<unit>/rx0 (raw-frame mode, standard libcan devctl interface)
 * Every frame written to tx0 (CAN_DEVCTL_TX_FRAME_RAW) is put into the rx0 queue, as if it had gone out on a bus and come back.
 * There is no hardware and no bus timing: this shows the CAN-format message going through a libcan device with the standard client
 * interface, nothing about CAN timing, arbitration or a real controller. rx0 is read with CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK
 * (`rg_ctl canrx`); a BLOCKING read is not woken up by this driver (libcan wakes blocked readers from an interrupt pulse, which a virtual
 * device does not have), so readers poll. If nobody reads rx0, the oldest frame is dropped when its 64-entry queue is full.
 * The SDP has libcan.a and the header but no documentation; the behaviour used here (library calls transmit() after queuing a TX frame;
 * RX devctl reads the RX queue) was read from the library's object code. Started by the supervisor at priority 12 when RG_CAN is not udp. */
#include <hw/libcan.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>

static CANDEV tx, rx;
static unsigned long n_tx, n_drop;
static void v_transmit(CANDEV *c) {
    canmsg_t *m;
    while ((m = canmsg_dequeue_element(c->msg_queue)) != NULL) {
        canmsg_t *r = canmsg_dequeue_element(rx.free_queue);
        if (!r) { r = canmsg_dequeue_element(rx.msg_queue); n_drop++; }   /* nobody reads rx0: drop the oldest */
        if (r) {
            struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
            r->cmsg = m->cmsg; r->cmsg.ext.timestamp = (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
            canmsg_queue_element(rx.msg_queue, r);
        }
        canmsg_queue_element(c->free_queue, m);
        n_tx++;
    }
}
static int v_devctl(CANDEV *c, io_devctl_t *msg) { (void)c; (void)msg; errno = ENOTSUP; return -1; }   /* let libcan handle the standard commands */
static void v_transmit_raw(CANDEV *c, CAN_MSG m) { (void)c; (void)m; }
static void v_receive_raw(CANDEV *c, CAN_MSG m, uint32_t b) { (void)c; (void)m; (void)b; }
static CANDEV *v_event(void *const h, const int code) { (void)h; (void)code; return NULL; }

int main(int argc, char **argv) {
    int unit = argc > 1 ? atoi(argv[1]) : 9;
    struct sched_param sp; memset(&sp, 0, sizeof(sp)); sp.sched_priority = 12; sched_setscheduler(0, SCHED_RR, &sp);
    static can_drvr_funcs_t f = {v_transmit, v_devctl, v_transmit_raw, v_receive_raw, v_event};
    if (can_resmgr_init(&f, 0) != EOK) { fprintf(stderr, "can_vloop: can_resmgr_init failed (%s)\n", strerror(errno)); return 1; }
    CANDEV_INIT ti = {CANDEV_TYPE_TX, unit, 0, 16, 16, CANDEV_MODE_RAW_FRAME}, ri = {CANDEV_TYPE_RX, unit, 0, 64, 16, CANDEV_MODE_RAW_FRAME};
    if (can_resmgr_init_device(&tx, &ti) != EOK || can_resmgr_create_device(&tx) < 0 ||   /* create_device returns the resmgr id */
        can_resmgr_init_device(&rx, &ri) != EOK || can_resmgr_create_device(&rx) < 0) {
        fprintf(stderr, "can_vloop: cannot create /dev/can%d/tx0, rx0 (%s)\n", unit, strerror(errno)); return 1;
    }
    can_resmgr_start();                                       /* runs the resource manager loop */
    return 0;
}
