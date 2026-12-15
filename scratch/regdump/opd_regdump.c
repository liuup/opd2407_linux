// SPDX-License-Identifier: GPL-2.0
/* debug helper: dump MMIO words. echo "0x1400c000 0x400" > /proc/opd_regdump; cat /proc/opd_regdump
 * write one word: echo "w 0x11e50008 0x44441380" > /proc/opd_regdump
 * Only for blocks that are powered and clocked (else: bus hang -> watchdog reset). */
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/io.h>
#include <linux/uaccess.h>

static unsigned long base, len;

static int show(struct seq_file *m, void *v)
{
	void __iomem *p;
	unsigned long i;

	if (!base || !len || len > 0x10000)
		return 0;
	p = ioremap(base, len);
	if (!p)
		return -ENOMEM;
	for (i = 0; i < len; i += 16)
		seq_printf(m, "%08lx: %08x %08x %08x %08x\n", base + i, readl(p + i), readl(p + i + 4),
			   readl(p + i + 8), readl(p + i + 12));
	iounmap(p);
	return 0;
}

static int op(struct inode *inode, struct file *file) { return single_open(file, show, NULL); }

static ssize_t wr(struct file *f, const char __user *ubuf, size_t n, loff_t *pos)
{
	char buf[64];

	if (n >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, n))
		return -EFAULT;
	buf[n] = 0;
	if (buf[0] == 'w') {	/* "w ADDR VAL": write one 32-bit word */
		unsigned long a, v;
		void __iomem *p;

		if (sscanf(buf + 1, "%lx %lx", &a, &v) != 2 || (a & 3))
			return -EINVAL;
		p = ioremap(a & ~0xfffUL, 0x1000);
		if (!p)
			return -ENOMEM;
		writel(v, p + (a & 0xfff));
		pr_info("opd_regdump: w %08lx = %08lx (now %08x)\n", a, v, readl(p + (a & 0xfff)));
		iounmap(p);
		return n;
	}
	if (sscanf(buf, "%lx %lx", &base, &len) != 2)
		return -EINVAL;
	base &= ~0xfUL;
	len = ALIGN(len, 16);
	return n;
}

static const struct proc_ops ops = {
	.proc_open = op, .proc_read = seq_read, .proc_lseek = seq_lseek,
	.proc_release = single_release, .proc_write = wr,
};

static int __init init(void) { return proc_create("opd_regdump", 0600, NULL, &ops) ? 0 : -ENOMEM; }
static void __exit fini(void) { remove_proc_entry("opd_regdump", NULL); }
module_init(init);
module_exit(fini);
MODULE_LICENSE("GPL");
