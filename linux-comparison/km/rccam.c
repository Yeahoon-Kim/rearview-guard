// SPDX-License-Identifier: GPL-2.0-only
// rccam: synthetic rear-camera driver (kernel module), character device /dev/rccam0. Same frames as the QNX camera (256x192 gray, 30 fps, 24-byte header).
// Fault injection (shaped like driver bugs): writing crash|spin|block|irqoff to /sys/class/misc/rccam0/fault makes the capture worker thread (process context)
// run that bug immediately. These are synthetic test faults; how representative they are of real driver bugs is not what is being tested.
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/kthread.h>
#include <linux/mutex.h>
#include <linux/ktime.h>
#include <linux/hrtimer.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/preempt.h>
#include <linux/string.h>

#define W 256
#define H 192
#define FRAME_BYTES (W * H)
#define FMAGIC 0x46524d45u
#define PERIOD_NS 33333333LL
struct hdr { u32 magic, seq; s64 t_cap; u32 w, h; };   /* 24 B, same as the user-space frame_hdr_t */
#define TOTAL (sizeof(struct hdr) + FRAME_BYTES)
enum { F_NONE, F_CRASH, F_SPIN, F_BLOCK, F_IRQOFF };

static DEFINE_MUTEX(dev_lock);          /* protects the frame buffer; shared by read() and the capture thread */
static u8 cur[TOTAL];
static struct task_struct *worker;
static int fault_req;
static volatile int *nullp;              /* keeps the compiler from optimizing the NULL dereference away */

static void fill(u8 *img, u32 seq)
{
	int bx = (int)((seq * 4) % (W - 40)), by = 76 + (int)((seq / 3) % 40), x, y;
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++) {
			u8 p = (u8)(40 + (x * 60) / W + (y * 40) / H);
			if (x >= bx && x < bx + 40 && y >= by && y < by + 40) p = 240;
			if (y > H - 20 && ((x / 16) & 1)) p = 120;
			img[y * W + x] = p;
		}
}

static void run_fault(int mode)
{
	switch (mode) {
	case F_CRASH:                          /* NULL dereference oops; no lock held */
		pr_info("rccam: injecting CRASH\n");
		*nullp = 1;
		break;
	case F_SPIN:                           /* process context, non-preemptible endless loop (interrupts stay on) */
		pr_info("rccam: injecting SPIN\n");
		preempt_disable();
		for (;;) cpu_relax();
	case F_BLOCK:                          /* wait forever holding the device lock (D state) */
		pr_info("rccam: injecting BLOCK\n");
		mutex_lock(&dev_lock);
		for (;;) { set_current_state(TASK_UNINTERRUPTIBLE); schedule(); }
	case F_IRQOFF:                         /* endless loop with interrupts off */
		pr_info("rccam: injecting IRQOFF\n");
		local_irq_disable();
		for (;;) cpu_relax();
	}
}

static int worker_fn(void *arg)
{
	u8 *img = kmalloc(FRAME_BYTES, GFP_KERNEL);
	s64 next = ktime_get_ns();
	u32 seq = 0;
	struct hdr h;
	if (!img) return -ENOMEM;
	while (!kthread_should_stop()) {
		int fr;
		set_current_state(TASK_INTERRUPTIBLE);
		if (!kthread_should_stop() && !READ_ONCE(fault_req) && ktime_get_ns() < next) {
			ktime_t e = ns_to_ktime(next);
			schedule_hrtimeout(&e, HRTIMER_MODE_ABS);
		}
		__set_current_state(TASK_RUNNING);
		fr = READ_ONCE(fault_req);
		if (fr) { WRITE_ONCE(fault_req, 0); run_fault(fr); continue; }
		if (ktime_get_ns() < next) continue;
		next += PERIOD_NS;
		seq++;
		fill(img, seq);
		h.magic = FMAGIC; h.seq = seq; h.t_cap = ktime_get_ns(); h.w = W; h.h = H;
		mutex_lock(&dev_lock);
		memcpy(cur, &h, sizeof(h)); memcpy(cur + sizeof(h), img, FRAME_BYTES);
		mutex_unlock(&dev_lock);
	}
	kfree(img);
	return 0;
}

static ssize_t rc_read(struct file *f, char __user *ub, size_t n, loff_t *off)
{
	if (n < TOTAL) return -EINVAL;
	mutex_lock(&dev_lock);                 /* plain mutex_lock: blocks in D state if the lock is held forever */
	if (copy_to_user(ub, cur, TOTAL)) { mutex_unlock(&dev_lock); return -EFAULT; }
	mutex_unlock(&dev_lock);
	return TOTAL;
}

static const struct file_operations fops = { .owner = THIS_MODULE, .read = rc_read, .llseek = noop_llseek };
static struct miscdevice mdev = { .minor = MISC_DYNAMIC_MINOR, .name = "rccam0", .fops = &fops, .mode = 0666 };

static ssize_t fault_store(struct device *d, struct device_attribute *a, const char *buf, size_t n)
{
	int m = F_NONE;
	if (!strncmp(buf, "crash", 5)) m = F_CRASH;
	else if (!strncmp(buf, "spin", 4)) m = F_SPIN;
	else if (!strncmp(buf, "block", 5)) m = F_BLOCK;
	else if (!strncmp(buf, "irqoff", 6)) m = F_IRQOFF;
	else return -EINVAL;
	WRITE_ONCE(fault_req, m);
	if (worker) wake_up_process(worker);
	return n;
}
static DEVICE_ATTR_WO(fault);

static int __init rc_init(void)
{
	int r = misc_register(&mdev);
	if (r) return r;
	r = device_create_file(mdev.this_device, &dev_attr_fault);
	if (r) { misc_deregister(&mdev); return r; }
	worker = kthread_run(worker_fn, NULL, "rccam_cap");
	if (IS_ERR(worker)) { r = PTR_ERR(worker); worker = NULL; device_remove_file(mdev.this_device, &dev_attr_fault); misc_deregister(&mdev); return r; }
	get_task_struct(worker);               /* keep task_struct even if the thread dies from the oops, so exit can inspect its state */
	return 0;
}
static void __exit rc_exit(void)
{
	device_remove_file(mdev.this_device, &dev_attr_fault);
	misc_deregister(&mdev);
	if (worker) {
		if (!READ_ONCE(worker->exit_state)) kthread_stop(worker);   /* if it is spinning/blocked this waits forever (real Linux behaviour) */
		put_task_struct(worker);
	}
}
module_init(rc_init);
module_exit(rc_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("synthetic rear camera driver with injectable bugs (test only)");
