obj-m += semaforo.o

KDIR ?= /lib/modules/$(shell uname -r)/build
CC ?= gcc
CFLAGS ?= -Wall -O2

all: semaforo_user
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

semaforo_user: semaforo_user.c semaforo.h
	$(CC) $(CFLAGS) -o $@ semaforo_user.c

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
	rm -f semaforo_user

.PHONY: all clean
