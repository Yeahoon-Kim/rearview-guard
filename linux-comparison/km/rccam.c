// rccam: 합성 후방카메라 드라이버(커널 모듈). /dev/rccam0 문자 장치. QNX rearcam_cam과 같은 프레임(256x192 흑백, 30 fps, 24 B 머리).
// 결함 주입(드라이버 버그 모양): /sys/class/misc/rccam0/fault 에 crash|spin|block|irqoff 를 쓰면 캡처 작업 스레드(프로세스 문맥)가
// 즉시 해당 버그를 실행한다. 이 모듈은 시험용 합성 결함이며 실제 드라이버 버그의 대표성은 시험 대상이 아니다.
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
struct hdr { u32 magic, seq; s64 t_cap; u32 w, h; };   /* 24 B, 사용자 영역 frame_hdr_t와 동일 */
#define TOTAL (sizeof(struct hdr) + FRAME_BYTES)
enum { F_NONE, F_CRASH, F_SPIN, F_BLOCK, F_IRQOFF };

static DEFINE_MUTEX(dev_lock);          /* 프레임 버퍼 보호. read()와 캡처 스레드가 공유 */
static u8 cur[TOTAL];
static struct task_struct *worker;
static int fault_req;
static volatile int *nullp;              /* 컴파일러가 널 참조를 최적화로 없애지 못하게 */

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
	case F_CRASH:                          /* 널 참조 oops. 잠금은 쥐지 않음 */
		pr_info("rccam: injecting CRASH\n");
		*nullp = 1;
		break;
	case F_SPIN:                           /* 프로세스 문맥, 선점 불가 무한 루프(인터럽트는 켜져 있음) */
		pr_info("rccam: injecting SPIN\n");
		preempt_disable();
		for (;;) cpu_relax();
	case F_BLOCK:                          /* 장치 잠금을 쥔 채 영구 대기(D 상태) */
		pr_info("rccam: injecting BLOCK\n");
		mutex_lock(&dev_lock);
		for (;;) { set_current_state(TASK_UNINTERRUPTIBLE); schedule(); }
	case F_IRQOFF:                         /* 인터럽트 끄고 무한 루프 */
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
	mutex_lock(&dev_lock);                 /* 일반 mutex_lock: 잠금이 영구히 쥐어지면 D 상태로 막힘 */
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
	get_task_struct(worker);               /* 스레드가 oops로 죽어도 task_struct는 남겨 두어 exit에서 상태를 볼 수 있게 */
	return 0;
}
static void __exit rc_exit(void)
{
	device_remove_file(mdev.this_device, &dev_attr_fault);
	misc_deregister(&mdev);
	if (worker) {
		if (!READ_ONCE(worker->exit_state)) kthread_stop(worker);   /* 스핀/블록 중이면 여기서 영원히 기다린다(실제 Linux 동작) */
		put_task_struct(worker);
	}
}
module_init(rc_init);
module_exit(rc_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("synthetic rear camera driver with injectable bugs (test only)");
