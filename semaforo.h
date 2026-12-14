#ifndef SEMAFORO_H
#define SEMAFORO_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define SEMAFORO_DEV  "/dev/semaforo"
#define SEMAFORO_PROC "/proc/semaforo"

// Estados do semáforo
enum sem_state {
	SEM_VERDE = 0,
	SEM_AMARELO = 1,
	SEM_VERMELHO = 2,
};

// Durações de cada estado em segundos
struct sem_durations {
	__u32 verde;
	__u32 amarelo;
	__u32 vermelho;
};

// Estado atual e dados resumidos
struct sem_status {
	__s32 state;
	__u32 remaining;
	__u32 verde;
	__u32 amarelo;
	__u32 vermelho;
	__u32 running;
	__u64 changes;
};

// Contadores de uso
struct sem_stats {
	__u64 opens;
	__u64 reads;
	__u64 writes;
	__u64 ioctls;
	__u64 changes;
};

// Códigos dos comandos ioctl
#define SEMAFORO_IOC_MAGIC 'S'

#define SEM_GET_STATE     _IOR(SEMAFORO_IOC_MAGIC, 1, int)
#define SEM_GET_STATUS    _IOR(SEMAFORO_IOC_MAGIC, 2, struct sem_status)
#define SEM_SET_DURATIONS _IOW(SEMAFORO_IOC_MAGIC, 3, struct sem_durations)
#define SEM_START         _IO(SEMAFORO_IOC_MAGIC, 4)
#define SEM_PAUSE         _IO(SEMAFORO_IOC_MAGIC, 5)
#define SEM_RESET         _IO(SEMAFORO_IOC_MAGIC, 6)
#define SEM_GET_STATS     _IOR(SEMAFORO_IOC_MAGIC, 7, struct sem_stats)

#endif
