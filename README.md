# Driver de semáforo virtual (Linux)

Módulo de kernel com interface em `/dev/semaforo` e `/proc/semaforo`.

## Arquivos

- `semaforo.c` - módulo do kernel
- `semaforo.h` - estruturas e ioctls
- `semaforo_user.c` - programa interativo
- `Makefile` - compila o módulo e o programa

## Compilar

```sh
make
```

## Carregar

```sh
sudo insmod semaforo.ko
```

## Usar

```sh
sudo ./semaforo_user
```

Menu:

```text
1 - Iniciar semáforo
2 - Pausar semáforo
3 - Reiniciar semáforo
4 - Consultar estado atual
5 - Configurar tempos
6 - Consultar estatísticas
0 - Sair
```

Ou por comandos:

```sh
echo "config 10 2 8" | sudo tee /dev/semaforo
echo "start" | sudo tee /dev/semaforo
echo "pause" | sudo tee /dev/semaforo
echo "reset" | sudo tee /dev/semaforo
cat /dev/semaforo
cat /proc/semaforo
```

`config` só funciona com o semáforo parado.

## Remover

```sh
sudo rmmod semaforo
```
