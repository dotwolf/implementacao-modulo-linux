#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>

#include "semaforo.h"

static int devfd = -1;

// Abre, lê e fecha dispositivo
static void consultar_estado(void)
{
	char buf[256];
	ssize_t n;
	int fd;

	fd = open(SEMAFORO_DEV, O_RDONLY);
	if (fd < 0) {
		perror("open " SEMAFORO_DEV);
		return;
	}
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n < 0) {
		perror("read");
		return;
	}
	buf[n] = '\0';
	printf("%s", buf);
}

// Envia um comando com write
static void enviar(const char *cmd, const char *ok)
{
	if (write(devfd, cmd, strlen(cmd)) < 0) {
		perror("write");
		return;
	}
	printf("%s\n", ok);
}

// Lê uma duração digitada
static int ler_tempo(const char *rotulo, unsigned int *valor)
{
	char linha[64];

	printf("%s", rotulo);
	fflush(stdout);
	if (!fgets(linha, sizeof(linha), stdin))
		return -1;
	return sscanf(linha, "%u", valor) == 1 ? 0 : -1;
}

// Configura as durações via ioctl
static void configurar(void)
{
	struct sem_durations d;

	if (ler_tempo("verde (s): ", &d.verde) ||
	    ler_tempo("amarelo (s): ", &d.amarelo) ||
	    ler_tempo("vermelho (s): ", &d.vermelho)) {
		puts("valores inválidos");
		return;
	}
	if (ioctl(devfd, SEM_SET_DURATIONS, &d) < 0) {
		if (errno == EBUSY)
			puts("pause o semáforo antes de configurar");
		else
			perror("SEM_SET_DURATIONS");
		return;
	}
	printf("tempos: verde=%u amarelo=%u vermelho=%u\n",
	       d.verde, d.amarelo, d.vermelho);
}

// Consulta contadores via ioctl
static void estatisticas(void)
{
	struct sem_stats s;

	if (ioctl(devfd, SEM_GET_STATS, &s) < 0) {
		perror("SEM_GET_STATS");
		return;
	}
	printf("opens=%llu reads=%llu writes=%llu ioctls=%llu changes=%llu\n",
	       (unsigned long long)s.opens,
	       (unsigned long long)s.reads,
	       (unsigned long long)s.writes,
	       (unsigned long long)s.ioctls,
	       (unsigned long long)s.changes);
}

int main(void)
{
	char linha[32];
	int opcao;

	// Mantém o dispositivo aberto
	devfd = open(SEMAFORO_DEV, O_RDWR);
	if (devfd < 0) {
		perror("open " SEMAFORO_DEV);
		return EXIT_FAILURE;
	}

	for (;;) {
		printf("\n===== SEMÁFORO VIRTUAL =====\n\n"
		       "1 - Iniciar semáforo\n"
		       "2 - Pausar semáforo\n"
		       "3 - Reiniciar semáforo\n"
		       "4 - Consultar estado atual\n"
		       "5 - Configurar tempos\n"
		       "6 - Consultar estatísticas\n"
		       "0 - Sair\n\n"
		       "Escolha uma opção: ");
		fflush(stdout);

		if (!fgets(linha, sizeof(linha), stdin))
			break;
		if (sscanf(linha, "%d", &opcao) != 1)
			opcao = -1;

		switch (opcao) {
		case 0:
			close(devfd);
			return 0;
		case 1:
			enviar("start\n", "semáforo iniciado");
			break;
		case 2:
			enviar("pause\n", "semáforo pausado");
			break;
		case 3:
			enviar("reset\n", "semáforo reiniciado");
			break;
		case 4:
			consultar_estado();
			break;
		case 5:
			configurar();
			break;
		case 6:
			estatisticas();
			break;
		default:
			puts("opção inválida");
		}
	}

	close(devfd);
	return 0;
}
