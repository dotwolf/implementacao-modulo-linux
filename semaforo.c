#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/jiffies.h>

#include "semaforo.h"

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Modulo Semaforo Transito");
MODULE_AUTHOR("JGW");

#define SEM_MAX_DURATION 300

enum { CMD_CONFIG, CMD_START, CMD_PAUSE, CMD_RESET };

static const char *const sem_names[] = { "VERDE", "AMARELO", "VERMELHO" };

// Estado global compartilhado
static struct sem_device {
	spinlock_t lock;
	struct timer_list timer;
	unsigned int duration[3];
	int state;
	unsigned int remaining;
	bool running;
	u64 changes, opens, reads, writes, ioctls;

	struct cdev cdev;
	dev_t dev;
	struct class *cls;
	struct proc_dir_entry *proc;
} sem;

// Configuração e controle
static int sem_configure(unsigned int verde, unsigned int amarelo,
			 unsigned int vermelho)
{
	unsigned int old;

	if (sem.running)
		return -EBUSY;
	if (!verde || !amarelo || !vermelho ||
	    verde > SEM_MAX_DURATION || amarelo > SEM_MAX_DURATION ||
	    vermelho > SEM_MAX_DURATION)
		return -EINVAL;

	old = sem.duration[sem.state];
	sem.duration[SEM_VERDE] = verde;
	sem.duration[SEM_AMARELO] = amarelo;
	sem.duration[SEM_VERMELHO] = vermelho;
	if (sem.duration[sem.state] != old)
		sem.remaining = sem.duration[sem.state];
	return 0;
}

// Iniciar, pausar e reiniciar
static void sem_control(int cmd)
{
	switch (cmd) {
	case CMD_START:
		sem.running = true;
		sem.remaining = sem.duration[sem.state];
		mod_timer(&sem.timer, jiffies + HZ);
		break;
	case CMD_PAUSE:
		if (sem.running) {
			sem.running = false;
			timer_delete(&sem.timer);
		}
		break;
	case CMD_RESET:
		sem.state = SEM_VERDE;
		sem.remaining = sem.duration[SEM_VERDE];
		if (sem.running)
			mod_timer(&sem.timer, jiffies + HZ);
		break;
	}
}

// Decrementa o tempo e troca de estado
static void sem_tick(struct timer_list *unused)
{
	unsigned long flags;

	spin_lock_irqsave(&sem.lock, flags);
	if (sem.running) {
		if (sem.remaining > 0 && --sem.remaining == 0) {
			sem.state = (sem.state + 1) % 3;
			sem.remaining = sem.duration[sem.state];
			sem.changes++;
		}
		mod_timer(&sem.timer, jiffies + HZ);
	}
	spin_unlock_irqrestore(&sem.lock, flags);
}

// Verifica se o buffer contém o comando isolado
static bool sem_match(const char *buf, const char *cmd)
{
	size_t n = strlen(cmd);

	if (strncmp(buf, cmd, n))
		return false;
	return !buf[n] || buf[n] == '\n' || buf[n] == '\r' ||
	       buf[n] == ' ' || buf[n] == '\t';
}

// Leitura de estado e estatísticas
static ssize_t sem_read(struct file *file, char __user *ubuf, size_t len,
			loff_t *ppos)
{
	char buf[320];
	unsigned long flags;
	int n;

	spin_lock_irqsave(&sem.lock, flags);
	sem.reads++;
	n = scnprintf(buf, sizeof(buf),
		      "state=%s remaining=%u verde=%u amarelo=%u vermelho=%u running=%u changes=%llu opens=%llu reads=%llu writes=%llu ioctls=%llu\n",
		      sem_names[sem.state], sem.remaining,
		      sem.duration[SEM_VERDE], sem.duration[SEM_AMARELO],
		      sem.duration[SEM_VERMELHO], sem.running ? 1 : 0,
		      (unsigned long long)sem.changes,
		      (unsigned long long)sem.opens,
		      (unsigned long long)sem.reads,
		      (unsigned long long)sem.writes,
		      (unsigned long long)sem.ioctls);
	spin_unlock_irqrestore(&sem.lock, flags);

	return simple_read_from_buffer(ubuf, len, ppos, buf, n);
}

// Escrita de comandos
static ssize_t sem_write(struct file *file, const char __user *ubuf,
			 size_t len, loff_t *ppos)
{
	char buf[64], extra;
	unsigned int verde, amarelo, vermelho;
	unsigned long flags;
	int cmd = -1, ret;

	if (len == 0 || len >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, len))
		return -EFAULT;
	buf[len] = '\0';

	if (sscanf(buf, "config %u %u %u %c", &verde, &amarelo, &vermelho,
		   &extra) == 3)
		cmd = CMD_CONFIG;
	else if (sem_match(buf, "start"))
		cmd = CMD_START;
	else if (sem_match(buf, "pause"))
		cmd = CMD_PAUSE;
	else if (sem_match(buf, "reset"))
		cmd = CMD_RESET;

	spin_lock_irqsave(&sem.lock, flags);
	sem.writes++;
	switch (cmd) {
	case CMD_CONFIG:
		ret = sem_configure(verde, amarelo, vermelho);
		break;
	case CMD_START:
	case CMD_PAUSE:
	case CMD_RESET:
		sem_control(cmd);
		ret = 0;
		break;
	default:
		ret = -EINVAL;
	}
	spin_unlock_irqrestore(&sem.lock, flags);

	return ret ? ret : len;
}

// Contador de aberturas
static int sem_open(struct inode *inode, struct file *file)
{
	unsigned long flags;

	spin_lock_irqsave(&sem.lock, flags);
	sem.opens++;
	spin_unlock_irqrestore(&sem.lock, flags);
	return 0;
}

static int sem_release(struct inode *inode, struct file *file)
{
	return 0;
}

// Controle e consulta binária
static long sem_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	union {
		int state;
		struct sem_status status;
		struct sem_stats stats;
	} out = { };
	struct sem_durations d;
	unsigned long flags;
	size_t size = 0;
	int ret = 0;

	if (_IOC_TYPE(cmd) != SEMAFORO_IOC_MAGIC)
		return -ENOTTY;

	// Configuração
	if (cmd == SEM_SET_DURATIONS) {
		if (copy_from_user(&d, (void __user *)arg, sizeof(d)))
			return -EFAULT;
		spin_lock_irqsave(&sem.lock, flags);
		sem.ioctls++;
		ret = sem_configure(d.verde, d.amarelo, d.vermelho);
		spin_unlock_irqrestore(&sem.lock, flags);
		return ret;
	}

	spin_lock_irqsave(&sem.lock, flags);
	sem.ioctls++;
	switch (cmd) {
	// Controle
	case SEM_START:
		sem_control(CMD_START);
		break;
	case SEM_PAUSE:
		sem_control(CMD_PAUSE);
		break;
	case SEM_RESET:
		sem_control(CMD_RESET);
		break;
	// Consulta
	case SEM_GET_STATE:
		out.state = sem.state;
		size = sizeof(out.state);
		break;
	case SEM_GET_STATUS:
		out.status = (struct sem_status) {
			.state = sem.state,
			.remaining = sem.remaining,
			.verde = sem.duration[SEM_VERDE],
			.amarelo = sem.duration[SEM_AMARELO],
			.vermelho = sem.duration[SEM_VERMELHO],
			.running = sem.running,
			.changes = sem.changes,
		};
		size = sizeof(out.status);
		break;
	case SEM_GET_STATS:
		out.stats = (struct sem_stats) {
			.opens = sem.opens,
			.reads = sem.reads,
			.writes = sem.writes,
			.ioctls = sem.ioctls,
			.changes = sem.changes,
		};
		size = sizeof(out.stats);
		break;
	default:
		ret = -ENOTTY;
	}
	spin_unlock_irqrestore(&sem.lock, flags);

	if (!ret && size && copy_to_user((void __user *)arg, &out, size))
		ret = -EFAULT;
	return ret;
}

// Operações do dispositivo /dev/semaforo
static const struct file_operations sem_fops = {
	.owner = THIS_MODULE,
	.open = sem_open,
	.release = sem_release,
	.read = sem_read,
	.write = sem_write,
	.unlocked_ioctl = sem_ioctl,
	.llseek = noop_llseek,
};

// Módulo carregado enquanto /proc aberto
static int sem_proc_open(struct inode *inode, struct file *file)
{
	return try_module_get(THIS_MODULE) ? 0 : -ENODEV;
}

static int sem_proc_release(struct inode *inode, struct file *file)
{
	module_put(THIS_MODULE);
	return 0;
}

// Operações da entrada /proc/semaforo
static const struct proc_ops sem_proc_ops = {
	.proc_open = sem_proc_open,
	.proc_release = sem_proc_release,
	.proc_read = sem_read,
	.proc_write = sem_write,
};

// Inicializa o state e registra as interfaces
static int __init sem_init(void)
{
	int ret;

	spin_lock_init(&sem.lock);
	timer_setup(&sem.timer, sem_tick, 0);
	sem.duration[SEM_VERDE] = 30;
	sem.duration[SEM_AMARELO] = 5;
	sem.duration[SEM_VERMELHO] = 25;
	sem.state = SEM_VERDE;
	sem.remaining = sem.duration[SEM_VERDE];

	ret = alloc_chrdev_region(&sem.dev, 0, 1, "semaforo");
	if (ret)
		return ret;

	cdev_init(&sem.cdev, &sem_fops);
	sem.cdev.owner = THIS_MODULE;
	ret = cdev_add(&sem.cdev, sem.dev, 1);
	if (ret)
		goto err_region;

	sem.cls = class_create("semaforo");
	if (IS_ERR(sem.cls)) {
		ret = PTR_ERR(sem.cls);
		goto err_cdev;
	}

	if (IS_ERR(device_create(sem.cls, NULL, sem.dev, NULL, "semaforo"))) {
		ret = -ENODEV;
		goto err_class;
	}

	sem.proc = proc_create("semaforo", 0640, NULL, &sem_proc_ops);
	if (!sem.proc) {
		device_destroy(sem.cls, sem.dev);
		ret = -ENOMEM;
		goto err_class;
	}

	pr_info("semaforo: carregado, major=%d\n", MAJOR(sem.dev));
	return 0;

err_class:
	class_destroy(sem.cls);
err_cdev:
	cdev_del(&sem.cdev);
err_region:
	unregister_chrdev_region(sem.dev, 1);
	return ret;
}

// Para o timer e libera recursos
static void __exit sem_exit(void)
{
	unsigned long flags;

	spin_lock_irqsave(&sem.lock, flags);
	sem.running = false;
	spin_unlock_irqrestore(&sem.lock, flags);
	timer_delete_sync(&sem.timer);

	proc_remove(sem.proc);
	device_destroy(sem.cls, sem.dev);
	class_destroy(sem.cls);
	cdev_del(&sem.cdev);
	unregister_chrdev_region(sem.dev, 1);

	pr_info("semaforo: removido\n");
}

module_init(sem_init);
module_exit(sem_exit);