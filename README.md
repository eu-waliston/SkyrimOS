# 🐉 SkyrimOS

> Ambiente educacional de Linux userspace escrito em C, com init próprio (PID 1), shell minimalista, pipelines e gerenciamento explícito de processos. Executado dentro de um container Docker.

![Version](https://img.shields.io/badge/version-0.2.0-7c3aed) ![Language](https://img.shields.io/badge/language-C-00599C) ![Runtime](https://img.shields.io/badge/runtime-Docker-2496ED)

## O que é

O SkyrimOS é um laboratório para estudar mecanismos reais de sistemas Unix/Linux no espaço de usuário. Ele não possui kernel, bootloader, drivers ou sistema de arquivos próprios: o kernel e o namespace de processos são fornecidos pelo host/Docker. Dentro do container, o processo `skyrim-init` assume o PID 1 e inicia o shell `skyrim-shell`.

O código demonstra `fork()`, `execvp()`, `waitpid()`, `pipe()`, `dup2()`, `mount()`, sinais, `/proc`, `statvfs()` e gerenciamento do ciclo de vida dos processos.

## Funcionalidades

### Init (PID 1)
- Confere que está executando como PID 1 antes de operar sobre processos do namespace.
- Verifica o tipo real de filesystem em `/proc` e `/sys` antes de tentar montar; reutiliza as montagens fornecidas pelo Docker.
- Usa `/tmp` disponibilizado pelo container, sem exigir `tmpfs` ou `--privileged`.
- Lê e preserva o hostname configurado pelo Docker, sem tentar alterá-lo dentro do container.
- Inicia o shell, coleta processos órfãos e limita reinicializações com backoff progressivo.
- Ao receber SIGTERM, sinaliza os processos do namespace, aguarda um período limitado, escala para SIGKILL e sai para o runtime concluir o encerramento.
- Um encerramento normal do shell (exit ou EOF) encerra o container em vez de reiniciar o shell indefinidamente.

### Shell
- Comandos builtin executados no próprio shell quando usados isoladamente.
- Execução de programas externos pelo `execvp()`.
- Pipelines reais com `pipe()`, `fork()` e `dup2()`, limitados a oito estágios.
- Aspas simples e duplas, espaços preservados e escapes básicos com barra invertida.
- Um pipe dentro de uma string entre aspas é tratado como argumento, não como separador.
- Restauração de disposições e máscara de sinais nos processos filhos.
- Espera dos PIDs criados pelo pipeline e propagação do status da última etapa.
- Limites explícitos para tamanho de linha e quantidade de argumentos.

### Comandos internos

| Categoria | Comandos |
|---|---|
| Navegação | `cd`, `pwd`, `ls` |
| Arquivos | `cat`, `echo`, `mkdir`, `rm` |
| Processos | `ps`, `kill`, `spawn` |
| Sistema | `free`, `df`, `date`, `uname`, `hostname`, `whoami` |
| Shell | `help`, `clear`, `exit` |

`cat` lê arquivos ou stdin quando usado sem argumentos. `kill` valida o PID e protege o PID 1. `spawn` executa um processo daemonizado com duplo fork, restaura sinais, configura `umask`, muda para `/`, redireciona os descritores padrão para `/dev/null` e só informa sucesso quando o `exec` foi realizado.

## Arquitetura

```text
Docker container / PID namespace
└── PID 1: skyrim-init
    ├── prepara o ambiente e pseudo-filesystems
    ├── supervisiona skyrim-shell
    │   ├── parser de comandos e pipelines
    │   ├── builtins em C
    │   └── programas externos via execvp() / BusyBox
    ├── coleta filhos órfãos
    └── shutdown limitado: SIGTERM -> timeout -> SIGKILL
        
Kernel Linux do host: syscalls, scheduler, memória e namespaces
```

## Estrutura

```text
SkyrimOS/
├── .github/workflows/ci.yml
├── src/
│   ├── skyrim.h
│   ├── init.c
│   ├── shell.c
│   └── commands.c
├── tests/integration.sh
├── Dockerfile
├── Makefile
├── .dockerignore
├── .gitignore
├── LICENSE
└── README.md
```

## Requisitos

- Docker Engine em Linux para executar o container completo.
- GCC ou Clang e GNU Make para compilar localmente.
- Shell POSIX para executar a suíte de integração.

## Executar com Docker

```bash
git clone https://github.com/eu-waliston/SkyrimOS.git
cd SkyrimOS
docker build -t skyrim-os .
docker run --rm -it --hostname skyrim skyrim-os
```

A imagem usa Alpine Linux 3.25 nos estágios de build e runtime. O runtime inclui BusyBox, que fornece utilitários externos. O container não precisa de `--privileged`: o init trata montagens negadas como avisos e continua com os recursos que o runtime disponibilizou.

Para testar sem terminal interativo:

```bash
printf 'echo "SkyrimOS online"\nexit\n' | docker run --rm -i skyrim-os
```

Para testar o encerramento:

```bash
docker run -d --name skyrim-os-test skyrim-os
docker stop --time 5 skyrim-os-test
docker rm skyrim-os-test
```

## Compilar e testar localmente

```bash
make clean all
make test
./skyrim-shell
```

`skyrim-init` deve ser executado como PID 1 dentro de um namespace/container. Ele recusa execução fora desse contexto para evitar que sua rotina de shutdown opere sobre processos do host.

Builds locais com sanitizers:

```bash
make clean all CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined'
make test CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined'
```

## Exemplos do shell

```bash
dragonborn@skyrim:/$ pwd
/
dragonborn@skyrim:/$ echo "Fus Ro Dah, Dragonborn!"
Fus Ro Dah, Dragonborn!
dragonborn@skyrim:/$ echo 'A voz do dragão' | cat
A voz do dragão
dragonborn@skyrim:/$ echo "texto | ainda é um argumento"
texto | ainda é um argumento
dragonborn@skyrim:/$ cat /proc/meminfo | head -3
dragonborn@skyrim:/$ spawn sleep 60
Daemon iniciado: PID 42 (sleep)
dragonborn@skyrim:/$ kill 42
dragonborn@skyrim:/$ exit
```

Os PIDs acima são ilustrativos. Use o PID informado pelo próprio comando `spawn`.

## Limitações conhecidas

O SkyrimOS é intencionalmente minimalista e ainda não implementa compatibilidade POSIX completa. Não há redirecionamento (`>`, `<`, `>>`, `2>`), expansão de variáveis, globbing, expansão de `~`, execução em background com `&`, job control (`jobs`, `fg`, `bg`, Ctrl+Z), histórico persistente, aliases, funções ou um supervisor configurável de múltiplos serviços.

O parser implementa apenas aspas e escapes básicos; não interpreta substituição de comandos, operadores lógicos ou sintaxe avançada de shell. O limite atual é de oito estágios de pipeline.

O projeto é educacional e experimental. Não é recomendado como init para workloads de produção.

## CI

O GitHub Actions compila com warnings tratados como erros, executa testes de integração e constrói a imagem Docker. Também executa smoke test e verifica se `docker stop` consegue concluir o shutdown dentro do timeout configurado.

## Roadmap

- Redirecionamento de stdin/stdout/stderr.
- Expansão de variáveis e de `~`.
- Histórico de comandos.
- Execução em background e job control.
- Configuração e supervisão de múltiplos serviços.
- Builds multi-arquitetura (`amd64` e `arm64`).

## Referências

- W. Richard Stevens, *Advanced Programming in the UNIX Environment*.
- Michael Kerrisk, *The Linux Programming Interface*.
- `man 2 fork`, `execve`, `waitpid`, `pipe`, `dup2`, `mount` e `sethostname`.
- `man 7 pid_namespaces`.
- [BusyBox](https://busybox.net/), [Tini](https://github.com/krallin/tini) e [s6](https://skarnet.org/software/s6/).
- [Alpine Linux](https://alpinelinux.org/).

## Licença

Distribuído sob a licença MIT. Consulte [LICENSE](LICENSE).

> “Fus Ro Dah!” — desta vez, sem derrubar o pipeline. 🐉
