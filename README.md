# 🐉 Skyrim OS

> Um "sistema operacional" didático escrito em **C puro**, inspirado em Linux,
> que roda dentro de um container Docker e implementa um **PID 1 próprio**,
> boot em estágios, gerenciamento de processos e um **shell com pipelines**.

```
   ____  _            _                ___  ____
  / ___|| | ___   _ _ __(_)_ __ ___   / _ \/ ___|
  \___ \| |/ / | | | '__| | '_ ` _ \ | | | \___ \
   ___) |   <| |_| | |  | | | | | | || |_| |___) |
  |____/|_|\_\\__, |_|  |_|_| |_| |_| \___/|____/
              |___/
  Skyrim OS 0.1.0  —  "Fus Ro Dah!"
```

---

## 📖 Índice

- [Visão geral](#-visão-geral)
- [O que este projeto é (e o que não é)](#-o-que-este-projeto-é-e-o-que-não-é)
- [Funcionalidades](#-funcionalidades)
- [Arquitetura](#-arquitetura)
- [Estrutura do projeto](#-estrutura-do-projeto)
- [Fluxo de boot](#-fluxo-de-boot)
- [Como compilar e rodar](#-como-compilar-e-rodar)
- [Guia do shell](#-guia-do-shell)
- [Referência de comandos](#-referência-de-comandos)
- [Detalhes técnicos](#-detalhes-técnicos)
- [Limitações conhecidas](#-limitações-conhecidas)
- [Roadmap](#-roadmap)
- [Referências](#-referências)
- [Licença](#-licença)

---

## 🎯 Visão geral

O **Skyrim OS** é um projeto educacional que demonstra, na prática, como um
sistema operacional Linux inicia e opera do ponto de vista do *userspace*.

Ao invés de usar o `init` do sistema (`systemd`, `sysvinit`, `runit`), este
projeto **substitui o PID 1 dentro de um container Docker** por um binário
próprio escrito em C (`skyrim-init`), que:

1. Monta os pseudo-filesystems essenciais (`/proc`, `/sys`, `/tmp`)
2. Define o hostname, variáveis de ambiente e diretório home
3. Lança um **shell interativo próprio** (`skyrim-shell`)
4. Reaproveita processos órfãos (reaping de zumbis)
5. Reinicia o shell se ele morrer
6. Trata `SIGTERM` para desligamento limpo

O shell, por sua vez, é um **shell POSIX-like minimalista** escrito do zero,
com suporte a **pipelines** (`cmd1 | cmd2 | cmd3`), **comandos builtin**
implementados em C e **execução de binários externos** via `execvp`.

### Por que "Skyrim"?

Porque toda a saída do sistema usa referências ao jogo (Dragonborn, Whiterun,
Fus Ro Dah, Thu'um). É um easter egg — o núcleo técnico é 100% Linux/Unix.

---

## 🧭 O que este projeto é (e o que não é)

| ✅ **É** | ❌ **Não é** |
|---|---|
| Userspace completo com PID 1 próprio | Kernel próprio (usa o kernel Linux do host) |
| Init que monta filesystems e gerencia o shell | Bootloader (o Docker faz isso) |
| Shell com pipelines reais (`pipe`, `fork`, `dup2`) | Shell POSIX completo (sem job control) |
| Comandos builtin em C (`ls`, `ps`, `free`, `df`, `spawn`) | Drivers / syscalls customizados |
| Reaping de zumbis e tratamento de sinais | Sistema de arquivos próprio |
| Roda em container via `docker run -it` | Roda em bare metal sem Linux |

> **Resumo:** é um "OS" no sentido de **camada de userspace completa**,
> não no sentido de kernel. Aprende-se na prática: `fork`, `exec`, `waitpid`,
> `pipe`, `dup2`, `mount`, `sethostname`, `signal`, `/proc`, `/sys`, `statvfs`.

---

## ✨ Funcionalidades

### 🔧 Init (`skyrim-init`)

- [x] Roda como **PID 1** dentro do container
- [x] Banner ASCII estilizado no boot
- [x] Mensagens de boot coloridas (`[  OK  ] ...`)
- [x] Monta `/proc` (procfs), `/sys` (sysfs), `/tmp` (tmpfs)
- [x] Define hostname via `sethostname(2)`
- [x] Configura `PATH` e `HOME`
- [x] Lança o shell como processo filho
- [x] **Reaping de zumbis** com `waitpid(-1, ...)`
- [x] **Auto-restart** do shell se ele morrer
- [x] Tratamento de `SIGTERM` → shutdown limpo com `reboot(RB_POWER_OFF)`

### 🐚 Shell (`skyrim-shell`)

- [x] Prompt colorido com `user@host:cwd$`
- [x] Leitura de linha com `fgets` (sem `readline` — zero dependências)
- [x] **Pipelines** (`cmd1 | cmd2 | ...`) até 8 estágios
- [x] Tokenização de argumentos
- [x] **Comandos builtin** (chamados diretamente em processo)
- [x] **Comandos externos** (via `execvp` — usa busybox do Alpine)
- [x] Ignora `SIGINT` no shell (Ctrl+C não mata o shell)
- [x] Filhos restauram sinais default antes de `exec` (truque clássico)
- [x] `exit` builtin que termina o loop graciosamente

### 📦 Comandos builtin

| Categoria | Comandos |
|---|---|
| **Navegação** | `cd`, `pwd`, `ls` |
| **Arquivos** | `cat`, `mkdir`, `rm`, `echo` |
| **Processos** | `ps`, `kill`, `spawn` |
| **Sistema** | `free`, `df`, `uname`, `hostname`, `whoami`, `date` |
| **Shell** | `help`, `clear`, `exit` |

### 🚀 Daemonização (`spawn`)

O comando `spawn` demonstra **daemonização Unix completa**:

1. `fork()` → filho intermediário
2. `setsid()` → cria nova sessão (desacopla de terminal)
3. `fork()` → **segundo fork** (impede reaquisição de terminal)
4. Redireciona `stdin`/`stdout`/`stderr` para `/dev/null`
5. `execvp()` para o programa alvo
6. Reporta o PID do daemon via pipe

```bash
dragonborn@skyrim:/$ spawn sleep 300
Daemon iniciado: PID 42 (sleep)
```

---

## 🏗️ Arquitetura

```
┌─────────────────────────────────────────────────────────┐
│                    Docker container                     │
│                                                         │
│  ┌──────────────────────────────────────────────────┐   │
│  │              PID 1: skyrim-init                  │   │
│  │  ┌────────────────────────────────────────────┐  │   │
│  │  │  boot sequence                             │  │   │
│  │  │  • banner                                  │  │   │
│  │  │  • mount /proc /sys /tmp                   │  │   │
│  │  │  • sethostname("skyrim")                   │  │   │
│  │  │  • setenv(PATH, HOME)                      │  │   │
│  │  └────────────────────────────────────────────┘  │   │
│  │                     │                            │   │
│  │                     ▼ fork + exec                │   │
│  │  ┌────────────────────────────────────────────┐  │   │
│  │  │           skyrim-shell (PID 2)             │  │   │
│  │  │  • loop: prompt → fgets → parse → exec     │  │   │
│  │  │  • pipelines (pipe + fork + dup2)          │  │   │
│  │  │  • builtins (in-process)                   │  │   │
│  │  │  • externos (execvp → busybox)             │  │   │
│  │  └────────────────────────────────────────────┘  │   │
│  │                     │                            │   │
│  │                     ▼ waitpid(-1)                │   │
│  │  ┌────────────────────────────────────────────┐  │   │
│  │  │  reaping loop (zumbis + auto-restart)      │  │   │
│  │  └────────────────────────────────────────────┘  │   │
│  └──────────────────────────────────────────────────┘   │
│                                                         │
│  Filesystems: /proc (procfs) · /sys (sysfs) · /tmp(tmpfs)│
└─────────────────────────────────────────────────────────┘
```

### Camadas

| Camada | Componente | Responsabilidade |
|---|---|---|
| **L1** | Kernel Linux (host) | Syscalls, escalonamento, memória |
| **L2** | `skyrim-init` (PID 1) | Boot, mount, sinais, reaping |
| **L3** | `skyrim-shell` | Interpretação de comandos, pipelines |
| **L4** | Builtins + externos | Lógica dos comandos |

---

## 📂 Estrutura do projeto

```
skyrim-os/
├── README.md              ← este arquivo
├── Dockerfile             ← build multi-stage
├── Makefile               ← compilação estática
└── src/
    ├── skyrim.h           ← header comum (tipos, cores, protótipos)
    ├── init.c             ← PID 1 (boot + reaping)
    ├── shell.c            ← shell + parser + pipelines
    └── commands.c         ← tabela + implementação dos builtins
```

### Descrição dos arquivos

| Arquivo | LOC (aprox.) | O que faz |
|---|---|---|
| `skyrim.h` | 55 | Constantes de versão, cores ANSI, tipo `command_t`, protótipos |
| `init.c` | 130 | `main()` do PID 1, montagens, loop de `waitpid`, shutdown |
| `shell.c` | 200 | Prompt, `tokenize`, `split_pipe`, `exec_pipeline`, loop principal |
| `commands.c` | 320 | 19 builtins + tabela `commands[]` + `find_command` |

---

## 🚀 Fluxo de boot

```
┌─────────────────────────────────────────────────────────┐
│ 1. docker run -it skyrim-os                             │
│    → ENTRYPOINT /sbin/skyrim-init                       │
├─────────────────────────────────────────────────────────┤
│ 2. main() em init.c                                     │
│    → signal(SIGINT, SIG_IGN)      // PID 1 ignora Ctrl+C│
│    → signal(SIGTERM, on_sigterm)  // shutdown gracioso  │
├─────────────────────────────────────────────────────────┤
│ 3. Banner ASCII + versão                                │
├─────────────────────────────────────────────────────────┤
│ 4. mount_filesystems()                                  │
│    → mkdir /proc /sys /dev /tmp                         │
│    → mount("proc",  "/proc", "proc",  0, NULL)          │
│    → mount("sysfs", "/sys",  "sysfs", 0, NULL)          │
│    → mount("tmpfs", "/tmp",  "tmpfs", 0, "size=64m")    │
├─────────────────────────────────────────────────────────┤
│ 5. sethostname("skyrim")                                │
│    setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1)   │
│    setenv("HOME", "/root", 1)                           │
├─────────────────────────────────────────────────────────┤
│ 6. fork() + execl("/bin/skyrim-shell")                  │
├─────────────────────────────────────────────────────────┤
│ 7. Loop de reaping                                      │
│    while (waitpid(-1, &status, 0) > 0)                  │
│      se pid == shell_pid → respawn                      │
│      senão → apenas reapa (zumbi)                       │
├─────────────────────────────────────────────────────────┤
│ 8. SIGTERM recebido → kill(shell) → reboot(RB_POWER_OFF)│
└─────────────────────────────────────────────────────────┘
```

---

## 🛠️ Como compilar e rodar

### Pré-requisitos

- **Docker** (para o modo container — recomendado)
- **gcc** e **make** (opcional, para compilar localmente)

### 🔨 Opção 1: Docker (recomendado)

```bash
# 1. Clonar o repositório
git clone https://github.com/seu-usuario/skyrim-os.git
cd skyrim-os

# 2. Construir a imagem (multi-stage: build + runtime)
docker build -t skyrim-os .

# 3. Rodar interativo
docker run --rm -it skyrim-os
```

O `Dockerfile` usa **multi-stage build**:

- **Estágio `build`**: imagem `alpine:3.19` com `build-base` (gcc, make)
- **Estágio `runtime`**: `alpine:3.19` limpa, só com os binários finais
  - `/sbin/skyrim-init` (PID 1)
  - `/bin/skyrim-shell` (shell)
  - Busybox completo (utilitários externos como `head`, `grep`, `sort`...)

### 🔧 Opção 2: Compilar localmente (Linux)

```bash
# Compilar com Makefile
make

# Isso gera:
#   ./skyrim-init
#   ./skyrim-shell

# Rodar o shell diretamente (não como PID 1 — só para testar)
./skyrim-shell
```

> ⚠️ Rodar `skyrim-init` fora de um container como PID 1 pode causar
> efeitos colaterais (tenta montar filesystems, chama `reboot`). Use
> `docker` para a experiência completa.

### 🧪 Opção 3: Compilar manualmente

```bash
gcc -Wall -Wextra -O2 -static -I src -o skyrim-init  src/init.c
gcc -Wall -Wextra -O2 -static -I src -o skyrim-shell src/shell.c src/commands.c
```

---

## 💻 Guia do shell

### Prompt

```
dragonborn@skyrim:/$ █
│         │      │  └─ comando
│         │      └─ diretório atual
│         └─ hostname do container
└─ usuário (Dragonborn)
```

### Exemplos de uso

#### Navegação básica

```bash
dragonborn@skyrim:/$ pwd
/
dragonborn@skyrim:/$ ls
bin  dev  etc  proc  root  sys  tmp  usr
dragonborn@skyrim:/$ cd tmp
dragonborn@skyrim:/tmp$ pwd
/tmp
```

#### Criar e manipular arquivos

```bash
dragonborn@skyrim:/$ cd /tmp
dragonborn@skyrim:/tmp$ mkdir rpg
dragonborn@skyrim:/tmp$ cd rpg
dragonborn@skyrim:/tmp/rpg$ echo "Fus Ro Dah" > shout.txt
dragonborn@skyrim:/tmp/rpg$ cat shout.txt
Fus Ro Dah
dragonborn@skyrim:/tmp/rpg$ rm shout.txt
```

#### Pipelines

```bash
# Encadear comandos com |
dragonborn@skyrim:/$ echo "um dois tres quatro" | cat
um dois tres quatro

# Contar linhas do /proc/meminfo com busybox
dragonborn@skyrim:/$ cat /proc/meminfo | head -3
MemTotal:        2048000 kB
MemFree:         1536000 kB
MemAvailable:    1792000 kB

# Pipeline de 3 estágios
dragonborn@skyrim:/$ cat /proc/meminfo | head -5 | cat
```

#### Processos e daemons

```bash
# Listar processos (lê /proc)
dragonborn@skyrim:/$ ps
  PID  COMM
    1  skyrim-init
    2  skyrim-shell
   23  ps

# Iniciar um daemon em background
dragonborn@skyrim:/$ spawn sleep 300
Daemon iniciado: PID 24 (sleep)

# Verificar que está rodando
dragonborn@skyrim:/$ ps
  PID  COMM
    1  skyrim-init
    2  skyrim-shell
   24  sleep
   25  ps

# Matar o daemon
dragonborn@skyrim:/$ kill 24
```

#### Informações do sistema

```bash
dragonborn@skyrim:/$ uname
Linux skyrim 6.8.0-45-generic #45-Ubuntu SMP ... x86_64

dragonborn@skyrim:/$ hostname
skyrim

dragonborn@skyrim:/$ whoami
root

dragonborn@skyrim:/$ date
Tue Dec 24 10:30:00 2026

dragonborn@skyrim:/$ free
              total        used        free
Mem:        2048000      512000     1536000  (kB)

dragonborn@skyrim:/$ df /
Filesystem     1K-blocks     Used  Available  Use%
/                   65536     1024      64512    1%
```

#### Ajuda e saída

```bash
dragonborn@skyrim:/$ help
Skyrim OS 0.1.0 — comandos disponíveis:
  cd         muda diretório
  ls         lista arquivos
  cat        mostra conteúdo de arquivo
  echo       imprime texto
  mkdir      cria diretório
  rm         remove arquivo/dir vazio
  pwd        diretório atual
  ps         lista processos (/proc)
  free       uso de memória
  df         uso de disco
  date       data e hora
  whoami     usuário atual
  uname      informações do kernel
  hostname   mostra/define hostname
  kill       envia SIGTERM a um PID
  spawn      inicia daemon em background
  clear      limpa tela
  exit       sai do shell
  help       mostra esta ajuda

Pipelines suportados: ls | cat  •  ps | head

dragonborn@skyrim:/$ exit
Adeus, Dragonborn!
```

---

## 📚 Referência de comandos

### Navegação

| Comando | Sintaxe | Descrição |
|---|---|---|
| `pwd` | `pwd` | Mostra diretório atual (via `getcwd`) |
| `cd` | `cd [dir]` | Muda diretório; sem args vai para `$HOME` |
| `ls` | `ls [dir]` | Lista conteúdo; diretórios em azul |

### Arquivos

| Comando | Sintaxe | Descrição |
|---|---|---|
| `cat` | `cat <file>...` | Concatena e imprime arquivos |
| `echo` | `echo <texto...>` | Imprime com espaço entre args |
| `mkdir` | `mkdir <dir>...` | Cria diretórios com mode `0755` |
| `rm` | `rm <path>...` | Remove arquivo (`unlink`) ou dir vazio (`rmdir`) |

> 💡 **Dica:** use redirecionamento com o shell do host? Não — este shell
> **não** implementa `>`, `<`, `>>`. Para criar arquivos, use `spawn` ou
> `echo` com pipe para um utilitário externo (ex.: `tee` do busybox).

### Processos

| Comando | Sintaxe | Descrição |
|---|---|---|
| `ps` | `ps` | Lista PIDs e `comm` lidos de `/proc/<pid>/comm` |
| `kill` | `kill <pid>` | Envia `SIGTERM` ao PID |
| `spawn` | `spawn <prog> [args]` | Daemoniza `<prog>` (duplo-fork + `setsid`) |

### Sistema

| Comando | Sintaxe | Descrição |
|---|---|---|
| `free` | `free` | Lê `/proc/meminfo` e mostra total/used/free em kB |
| `df` | `df [path]` | `statvfs()` no path (default `/`) |
| `uname` | `uname` | `uname(2)` — sysname/nodename/release/version/machine |
| `hostname` | `hostname [novo]` | Lê ou define hostname via `sethostname(2)` |
| `whoami` | `whoami` | `getpwuid(getuid())->pw_name` |
| `date` | `date` | Formata `time()` com `strftime` |

### Shell

| Comando | Sintaxe | Descrição |
|---|---|---|
| `help` | `help` | Lista todos os builtins com descrição |
| `clear` | `clear` | Envia `\033[2J\033[H` (ANSI clear) |
| `exit` | `exit` | Seta `shell_should_exit = 1` e sai do loop |

### Comandos externos (via busybox)

Como o shell usa `execvp`, qualquer binário em `PATH` funciona:

```bash
dragonborn@skyrim:/$ ls /bin | head
dragonborn@skyrim:/$ cat /etc/os-release | grep NAME
dragonborn@skyrim:/$ ps | sort
```

---

## 🔬 Detalhes técnicos

### 1. Por que o `init` ignora `SIGINT`?

Em sistemas Unix, o **PID 1 não pode ser morto por sinais que não tenha
handler** (proteção do kernel contra shutdown acidental). Mas é boa prática
explícita:

```c
signal(SIGINT,  SIG_IGN);
signal(SIGTERM, on_sigterm);
```

O `SIGTERM` é capturado para permitir `docker stop` (que envia `SIGTERM`
primeiro) desligar graciosamente.

### 2. Reaping de zumbis

Quando um processo filho morre, ele vira **zumbi** até que o pai chame
`wait()`/`waitpid()`. Se o pai é o PID 1, ele herda **todos os órfãos**
(processos cujo pai morreu). O loop:

```c
for (;;) {
    int status;
    pid_t pid = waitpid(-1, &status, 0);  // -1 = qualquer filho
    if (pid == shell_pid) {
        shell_pid = spawn_shell();        // auto-restart
    }
}
```

- `-1` significa "qualquer filho"
- Se o filho era o shell, respawna
- Se era outro processo (ex.: daemon do `spawn`), apenas reapa

### 3. Pipelines com `pipe` + `fork` + `dup2`

Para `cmd1 | cmd2 | cmd3`:

```
        ┌─────────┐   pfd[0]   ┌─────────┐   pfd[1]   ┌─────────┐
        │  cmd1   │───────────▶│  cmd2   │───────────▶│  cmd3   │
        │ fork#1  │  (stdout)  │ fork#2  │  (stdout)  │ fork#3  │
        └─────────┘            └─────────┘            └─────────┘
             │                       │                       │
        stdin=herdado           stdin=pfd[0]            stdin=pfd[1]
        stdout=pfd[0]           stdout=pfd[1]           stdout=herdado
```

Cada estágio:

```c
if (prev_fd != -1) { dup2(prev_fd, 0); close(prev_fd); }  // stdin
if (i < nseg-1)    { dup2(pfd[1], 1); close(pfd[1]); }    // stdout
```

### 4. Sinais em filhos após `fork`

O shell ignora `SIGINT` (para Ctrl+C não matá-lo). Mas os filhos **devem**
receber `SIGINT` normalmente — senão `Ctrl+C` não interrompe `sleep`, por
exemplo. Por isso:

```c
static void reset_signals_for_child(void) {
    signal(SIGINT,  SIG_DFL);
    signal(SIGTERM, SIG_DFL);
}
```

Chamado em **todo** `fork()`. É um clássico do design de shells (`bash`,
`zsh` fazem o mesmo).

### 5. Daemonização (`spawn`) — por que duplo `fork`?

```
Pai (shell) ──fork()──▶ Filho 1 ──setsid()──▶ nova sessão
                            │
                            └──fork()──▶ Filho 2 (daemon real)
                                            │
                                            ├─ chdir? (não feito aqui)
                                            ├─ umask? (não feito aqui)
                                            ├─ fecha/redireciona fds → /dev/null
                                            └─ execvp(prog, args)
                        (Filho 1 morre imediatamente)
```

- **`setsid()`** desacopla do terminal controlador (evita `SIGHUP` quando
  o terminal fecha)
- **Segundo `fork`** garante que o daemon **não é líder de sessão**, então
  nunca poderá readquirir um terminal
- O shell lê o PID do daemon via um **pipe** entre pai e filho 1

### 6. Leitura de `/proc/meminfo`

Sem libs externas, `free` faz parsing linha por linha:

```c
while (fgets(line, sizeof(line), f)) {
    if (sscanf(line, "MemTotal: %ld kB", &total) == 1) continue;
    if (sscanf(line, "MemFree: %ld kB", &freeb) == 1) continue;
    if (sscanf(line, "MemAvailable: %ld kB", &avail) == 1) continue;
}
```

### 7. `df` com `statvfs`

```c
struct statvfs st;
statvfs("/", &st);
unsigned long total = st.f_blocks * st.f_frsize / 1024;
unsigned long freeb = st.f_bfree  * st.f_frsize / 1024;
```

`f_frsize` é o tamanho do bloco em bytes; multiplicando por `f_blocks`
temos bytes totais.

### 8. Compilação estática

O `Makefile` usa `-static`:

```makefile
LDFLAGS = -static
```

Isso permite rodar os binários em imagens **`FROM scratch`** (sem libc).
Se quiser reduzir ainda mais o tamanho final, compile com `musl-gcc` ou
use `gcc -static -s` (strip símbolos).

### 9. Cores ANSI

Definidas em `skyrim.h`:

```c
#define C_RESET  "\033[0m"
#define C_RED    "\033[31m"
#define C_GREEN  "\033[32m"
#define C_YELLOW "\033[33m"
#define C_BLUE   "\033[34m"
#define C_CYAN   "\033[36m"
#define C_BOLD   "\033[1m"
```

Funcionam em qualquer terminal moderno com suporte ANSI.

### 10. Tabela de comandos

Registro central em `commands.c`:

```c
const command_t commands[] = {
    {"cd",    cmd_cd,    "muda diretório"},
    {"ls",    cmd_ls,    "lista arquivos"},
    ...
};
const int command_count = sizeof(commands) / sizeof(commands[0]);
```

Lookup O(n) com `find_command()`. Para um número maior de comandos,
poderia ser trocado por hash table ou árvore — mas para 19 comandos
é perfeitamente adequado.

---

## ⚠️ Limitações conhecidas

| Limitação | Impacto | Solução futura |
|---|---|---|
| **Sem redirecionamento** (`>`, `<`, `>>`) | Não dá para salvar saída em arquivo | Adicionar parser de `>` no `shell.c` |
| **Sem job control** (`&`, `fg`, `bg`, `Ctrl+Z`) | Só o `spawn` faz background | Implementar `setpgid` + `tcsetpgrp` |
| **Sem variáveis de ambiente no shell** | `$HOME` funciona só em `cd` | Parser de `VAR=val` e `$VAR` |
| **Sem `export`, `alias`, `history`** | Sessão mais limitada | Adicionar builtins |
| **Sem globbing** (`*.c`) | `rm *.txt` não expande | Implementar `glob(3)` |
| **Sem expansão de `~`** | `cd ~` falha | Expandir para `$HOME` |
| **Sem aspas** | `echo "a b"` imprime `"a` e `b"` | Parser de aspas no `tokenize` |
| **Sem `chdir` no daemon** | `spawn` herda cwd | Adicionar `chdir("/")` |
| **Sem `umask` no daemon** | Herda umask | Adicionar `umask(0)` |
| **Tamanho máximo de linha 1024** | Linhas longas truncam | Aumentar ou usar buffer dinâmico |
| **Máximo 8 estágios de pipe** | Pipelines longos falham | Aumentar `MAX_PIPE` |
| **Sem `waitpid` por PID específico no pipeline** | Espera todos os filhos | Rastrear PIDs individuais |
| **Init não trata `SIGCHLD` explicitamente** | Usa `waitpid` bloqueante | Usar `SIGCHLD` handler + `waitpid(-1, ..., WNOHANG)` |
| **Sem `setsid` no shell** | Não cria nova sessão | Chamar `setsid()` antes de entrar no loop |
| **Sem PTY** | Sem recursos de terminal avançados | Abrir PTY + `tcsetattr` |

---

## 🗺️ Roadmap

### v0.2 — Redirecionamento e expansão

- [ ] Redirecionamento: `>`, `>>`, `<`, `2>`
- [ ] Expansão de variáveis: `$VAR`, `${VAR}`
- [ ] Expansão de `~` para `$HOME`
- [ ] Globbing com `glob(3)`
- [ ] Parsing de aspas simples e duplas

### v0.3 — Job control

- [ ] Background `&`
- [ ] `jobs`, `fg`, `bg`
- [ ] `Ctrl+Z` (SIGTSTP)
- [ ] `setpgid` + `tcsetpgrp` (controle de terminal)
- [ ] PTY real no `init`

### v0.4 — Sistema

- [ ] `mount`/`umount` como builtins
- [ ] `chroot` builtin
- [ ] `top` interativo (refresh com ANSI)
- [ ] `env` / `export` / `unset`
- [ ] `alias` e `history`
- [ ] `ifconfig`/`ip` via `/proc/net`

### v0.5 — Init mais completo

- [ ] Tabela de "serviços" configurável (`/etc/skyrim/init.conf`)
- [ ] `SIGCHLD` handler não-bloqueante
- [ ] Log de boot para `/var/log/boot.log`
- [ ] Modo runlevel (single-user vs multi-user)
- [ ] Rotação de logs

### v1.0 — Como imagem de sistema real

- [ ] Trocar `alpine` por `FROM scratch`
- [ ] Empacotar busybox junto
- [ ] Suporte a `docker exec` (precisa de shell em foreground)
- [ ] Builds para `arm64` e `amd64`
- [ ] Testes automatizados (shell script + `expect`)

---

## 📚 Referências

### Unix/POSIX

- **W. Richard Stevens** — *Advanced Programming in the UNIX Environment*
  (APUE) — a bíblia de `fork`/`exec`/`wait`/`signals`
- **Michael Kerrisk** — *The Linux Programming Interface* (TLPI) — ainda
  mais detalhado que o APUE
- **POSIX.1-2017** — especificação oficial de `fork(2)`, `execve(2)`,
  `pipe(2)`, `dup2(2)`, `waitpid(2)`, `signal(2)`

### Linux específico

- **`man 7 pid_namespaces`** — o que muda quando você é PID 1 num container
- **`man 2 mount`** — montagem de filesystems
- **`man 5 proc`** — layout do `/proc`
- **`man 2 reboot`** — `RB_POWER_OFF`, `RB_HALT_SYSTEM`

### Shell design

- **`dash`** (https://git.kernel.org/pub/scm/utils/dash/dash.git) —
  shell minimalista POSIX, ótima fonte de estudo
- **`sbase`** (https://core.suckless.org/) — suíte de utilitários Unix
  do suckless; inspiração para "fazer do zero"

### Container / PID 1

- **`man 7 pid_namespaces`** — seção *The PID 1 process*
- Docker docs: [Container init process](https://docs.docker.com/engine/reference/run/#specify-an-init-process)
- **`tini`** (https://github.com/krallin/tini) — init minimalista real;
  excelente para comparar

### Kernel boot (para ir além)

- **0xAX — *linux-insides*** — https://0xax.gitbooks.io/linux-insides/
- **Kernel documentation** — https://docs.kernel.org/

---

## 📄 Licença

```
MIT License

Copyright (c) 2026 Skyrim OS contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 🙏 Agradecimentos

- Ao jogo **The Elder Scrolls V: Skyrim** pelos nomes e easter eggs
- À comunidade **Linux/POSIX** pela documentação aberta
- Aos projetos **dash**, **busybox** e **tini** pela inspiração

---

> *"Fus Ro Dah!"* — Dragonborn, provavelmente lançando um pipeline de 8 estágios