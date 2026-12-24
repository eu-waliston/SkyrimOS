#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <time.h>
#include <dirent.h>
#include <signal.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include "skyrim.h"

/* ---------- tabela ---------- */
const command_t commands[] = {
    {"cd",       cmd_cd,       "muda diretório"},
    {"ls",       cmd_ls,       "lista arquivos"},
    {"cat",      cmd_cat,      "mostra conteúdo de arquivo"},
    {"echo",     cmd_echo,     "imprime texto"},
    {"mkdir",    cmd_mkdir,    "cria diretório"},
    {"rm",       cmd_rm,       "remove arquivo/dir vazio"},
    {"pwd",      cmd_pwd,      "diretório atual"},
    {"ps",       cmd_ps,       "lista processos (/proc)"},
    {"free",     cmd_free,     "uso de memória"},
    {"df",       cmd_df,       "uso de disco"},
    {"date",     cmd_date,     "data e hora"},
    {"whoami",   cmd_whoami,   "usuário atual"},
    {"uname",    cmd_uname,    "informações do kernel"},
    {"hostname", cmd_hostname, "mostra/define hostname"},
    {"kill",     cmd_kill,     "envia SIGTERM a um PID"},
    {"spawn",    cmd_spawn,    "inicia daemon em background"},
    {"clear",    cmd_clear,    "limpa tela"},
    {"exit",     cmd_exit,     "sai do shell"},
    {"help",     cmd_help,     "mostra esta ajuda"},
};
const int command_count = sizeof(commands) / sizeof(commands[0]);

const command_t *find_command(const char *name) {
    for (int i = 0; i < command_count; i++)
        if (strcmp(commands[i].name, name) == 0) return &commands[i];
    return NULL;
}

/* ---------- builtins ---------- */
int cmd_cd(int argc, char **argv) {
    const char *p = argc > 1 ? argv[1] : getenv("HOME");
    if (!p) p = "/";
    if (chdir(p) != 0) {
        fprintf(stderr, C_RED "cd:" C_RESET " %s: %s\n", p, strerror(errno));
        return 1;
    }
    return 0;
}

int cmd_ls(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : ".";
    struct stat st;
    if (stat(path, &st) != 0) {
        fprintf(stderr, C_RED "ls:" C_RESET " %s: %s\n", path, strerror(errno));
        return 1;
    }
    if (!S_ISDIR(st.st_mode)) { printf("%s\n", path); return 0; }
    DIR *d = opendir(path);
    if (!d) { perror("ls"); return 1; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        printf("%s%s%s  ",
               (e->d_type == DT_DIR) ? C_BLUE : "",
               e->d_name,
               (e->d_type == DT_DIR) ? C_RESET : "");
    }
    printf("\n");
    closedir(d);
    return 0;
}

int cmd_cat(int argc, char **argv)
{
    int failed = 0;
    char buffer[4096];
    size_t amount;

    if (argc < 2) {
        while ((amount = fread(buffer, 1, sizeof(buffer), stdin)) > 0) {
            if (fwrite(buffer, 1, amount, stdout) != amount) {
                perror("cat: stdout");
                return 1;
            }
        }
        if (ferror(stdin)) {
            perror("cat: stdin");
            return 1;
        }
        return fflush(stdout) == 0 ? 0 : 1;
    }

    for (int i = 1; i < argc; i++) {
        FILE *file = fopen(argv[i], "rb");
        if (!file) {
            fprintf(stderr, C_RED "cat:" C_RESET " %s: %s\n",
                    argv[i], strerror(errno));
            failed = 1;
            continue;
        }

        while ((amount = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            if (fwrite(buffer, 1, amount, stdout) != amount) {
                perror("cat: stdout");
                failed = 1;
                break;
            }
        }
        if (ferror(file)) {
            fprintf(stderr, "cat: %s: %s\n", argv[i], strerror(errno));
            failed = 1;
        }
        if (fclose(file) != 0)
            failed = 1;
    }

    return fflush(stdout) == 0 ? failed : 1;
}

int cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) putchar(' ');
        fputs(argv[i], stdout);
    }
    putchar('\n');
    return 0;
}

int cmd_mkdir(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "uso: mkdir <diretório...>\n");
        return 2;
    }

    int failed = 0;
    for (int i = 1; i < argc; i++) {
        if (mkdir(argv[i], 0755) != 0) {
            fprintf(stderr, C_RED "mkdir:" C_RESET " %s: %s\n",
                    argv[i], strerror(errno));
            failed = 1;
        }
    }
    return failed;
}

int cmd_rm(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "uso: rm <caminho...>\n");
        return 2;
    }

    int failed = 0;
    for (int i = 1; i < argc; i++) {
        if (unlink(argv[i]) != 0 && rmdir(argv[i]) != 0) {
            fprintf(stderr, C_RED "rm:" C_RESET " %s: %s\n",
                    argv[i], strerror(errno));
            failed = 1;
        }
    }
    return failed;
}

int cmd_pwd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    char buf[SKYRIM_CWD_MAX];
    if (getcwd(buf, sizeof(buf))) printf("%s\n", buf);
    else                          printf("%s\n", skyrim_cwd);
    return 0;
}

int cmd_ps(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf(C_BOLD "  PID  COMM" C_RESET "\n");
    DIR *d = opendir("/proc");
    if (!d) { perror("ps"); return 1; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[512], comm[64] = "?";
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        FILE *f = fopen(path, "r");
        if (f) { if (fgets(comm, sizeof(comm), f)) comm[strcspn(comm, "\n")] = 0; fclose(f); }
        printf("%5s  %s\n", e->d_name, comm);
    }
    closedir(d);
    return 0;
}

int cmd_free(int argc, char **argv) {
    (void)argc;
    (void)argv;
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) { perror("free"); return 1; }
    char line[256];
    long total = 0, freeb = 0, avail = 0;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %ld kB", &total) == 1) continue;
        if (sscanf(line, "MemFree: %ld kB", &freeb) == 1) continue;
        if (sscanf(line, "MemAvailable: %ld kB", &avail) == 1) continue;
    }
    fclose(f);
    long used = total - avail;
    printf(C_BOLD "              total        used        free" C_RESET "\n");
    printf("Mem:     %10ld  %10ld  %10ld  (kB)\n", total, used, freeb);
    return 0;
}

int cmd_df(int argc, char **argv) {
    const char *p = argc > 1 ? argv[1] : "/";
    struct statvfs st;
    if (statvfs(p, &st) != 0) { perror("df"); return 1; }
    unsigned long total = (unsigned long)st.f_blocks * st.f_frsize / 1024;
    unsigned long freeb = (unsigned long)st.f_bfree  * st.f_frsize / 1024;
    unsigned long avail = (unsigned long)st.f_bavail * st.f_frsize / 1024;
    unsigned long used  = total - freeb;
    printf(C_BOLD "Filesystem     1K-blocks     Used  Available  Use%%" C_RESET "\n");
    printf("%-12s  %10lu  %6lu  %9lu  %3lu%%\n",
           p, total, used, avail, total ? used * 100 / total : 0);
    return 0;
}

int cmd_date(int argc, char **argv) {
    (void)argc;
    (void)argv;
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char buf[64];
    strftime(buf, sizeof(buf), "%a %b %d %H:%M:%S %Y", tm);
    printf("%s\n", buf);
    return 0;
}

int cmd_whoami(int argc, char **argv) {
    (void)argc;
    (void)argv;
    struct passwd *pw = getpwuid(getuid());
    printf("%s\n", pw ? pw->pw_name : "desconhecido");
    return 0;
}

int cmd_uname(int argc, char **argv) {
    (void)argc;
    (void)argv;
    struct utsname u;
    if (uname(&u) == 0)
        printf("%s %s %s %s %s\n",
               u.sysname, u.nodename, u.release, u.version, u.machine);
    return 0;
}

int cmd_hostname(int argc, char **argv) {
    char buf[256];
    if (argc > 1) {
        if (sethostname(argv[1], strlen(argv[1])) != 0) { perror("hostname"); return 1; }
        printf("Hostname definido: %s\n", argv[1]);
    } else {
        gethostname(buf, sizeof(buf));
        printf("%s\n", buf);
    }
    return 0;
}

int cmd_kill(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "uso: kill <pid>\n");
        return 2;
    }

    char *end = NULL;
    errno = 0;
    long value = strtol(argv[1], &end, 10);
    if (errno == ERANGE || end == argv[1] || *end != '\0' ||
        value <= 1 || value > INT_MAX) {
        fprintf(stderr, "kill: PID inválido: %s\n", argv[1]);
        return 2;
    }

    if (kill((pid_t)value, SIGTERM) != 0) {
        fprintf(stderr, C_RED "kill:" C_RESET " %s: %s\n",
                argv[1], strerror(errno));
        return 1;
    }
    return 0;
}

static void report_spawn_error(int fd, int error_number)
{
    ssize_t written = write(fd, &error_number, sizeof(error_number));
    (void)written;
}

int cmd_spawn(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "uso: spawn <programa> [argumentos...]\n");
        return 2;
    }

    int pid_pipe[2];
    int exec_pipe[2];
    if (pipe2(pid_pipe, O_CLOEXEC) != 0) {
        perror("spawn: pipe");
        return 1;
    }
    if (pipe2(exec_pipe, O_CLOEXEC) != 0) {
        int saved = errno;
        close(pid_pipe[0]);
        close(pid_pipe[1]);
        errno = saved;
        perror("spawn: pipe");
        return 1;
    }

    pid_t intermediate = fork();
    if (intermediate < 0) {
        int saved = errno;
        close(pid_pipe[0]); close(pid_pipe[1]);
        close(exec_pipe[0]); close(exec_pipe[1]);
        errno = saved;
        perror("spawn: fork");
        return 1;
    }

    if (intermediate == 0) {
        close(pid_pipe[0]);
        close(exec_pipe[0]);

        if (setsid() < 0) {
            int saved = errno;
            report_spawn_error(exec_pipe[1], saved);
            _exit(1);
        }

        pid_t daemon_pid = fork();
        if (daemon_pid < 0) {
            int saved = errno;
            report_spawn_error(exec_pipe[1], saved);
            _exit(1);
        }
        if (daemon_pid > 0) {
            ssize_t pid_written = write(pid_pipe[1], &daemon_pid, sizeof(daemon_pid));
            (void)pid_written;
            close(pid_pipe[1]);
            close(exec_pipe[1]);
            _exit(0);
        }

        close(pid_pipe[1]);

        struct sigaction action;
        memset(&action, 0, sizeof(action));
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE, SIGCHLD};
        for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
            (void)sigaction(signals[i], &action, NULL);

        sigset_t empty;
        sigemptyset(&empty);
        (void)sigprocmask(SIG_SETMASK, &empty, NULL);
        (void)umask(0);

        if (chdir("/") != 0) {
            int saved = errno;
            report_spawn_error(exec_pipe[1], saved);
            _exit(1);
        }

        int nullfd = open("/dev/null", O_RDWR);
        if (nullfd < 0) {
            int saved = errno;
            report_spawn_error(exec_pipe[1], saved);
            _exit(1);
        }

        for (int fd = STDIN_FILENO; fd <= STDERR_FILENO; fd++) {
            if (dup2(nullfd, fd) < 0) {
                int saved = errno;
                report_spawn_error(exec_pipe[1], saved);
                _exit(1);
            }
        }
        if (nullfd > STDERR_FILENO)
            close(nullfd);

        execvp(argv[1], &argv[1]);
        int saved = errno;
        report_spawn_error(exec_pipe[1], saved);
        _exit(127);
    }

    close(pid_pipe[1]);
    close(exec_pipe[1]);

    pid_t daemon_pid = -1;
    ssize_t pid_bytes;
    do {
        pid_bytes = read(pid_pipe[0], &daemon_pid, sizeof(daemon_pid));
    } while (pid_bytes < 0 && errno == EINTR);
    close(pid_pipe[0]);

    while (waitpid(intermediate, NULL, 0) < 0 && errno == EINTR)
        ;

    int exec_error = 0;
    ssize_t error_bytes;
    do {
        error_bytes = read(exec_pipe[0], &exec_error, sizeof(exec_error));
    } while (error_bytes < 0 && errno == EINTR);
    close(exec_pipe[0]);

    if (pid_bytes != (ssize_t)sizeof(daemon_pid) || daemon_pid <= 1) {
        if (error_bytes == (ssize_t)sizeof(exec_error))
            errno = exec_error;
        fprintf(stderr, "spawn: não foi possível iniciar %s: %s\n",
                argv[1], strerror(errno ? errno : ECHILD));
        return 1;
    }

    if (error_bytes == (ssize_t)sizeof(exec_error)) {
        (void)kill(daemon_pid, SIGTERM);
        fprintf(stderr, "spawn: não foi possível executar %s: %s\n",
                argv[1], strerror(exec_error));
        return 1;
    }

    printf("Daemon iniciado: PID " C_YELLOW "%ld" C_RESET " (%s)\n",
           (long)daemon_pid, argv[1]);
    return 0;
}

int cmd_clear(int argc, char **argv) {
    (void)argc;
    (void)argv; printf("\033[2J\033[H"); return 0; }

int cmd_exit(int argc, char **argv) {
    (void)argc;
    (void)argv; shell_should_exit = 1; return 0; }

int cmd_help(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf(C_BOLD "\nSkyrim OS " C_YELLOW SKYRIM_VERSION C_RESET C_BOLD
           " — comandos disponíveis:" C_RESET "\n\n");
    for (int i = 0; i < command_count; i++)
        printf("  " C_GREEN "%-10s" C_RESET " %s\n", commands[i].name, commands[i].help);
    printf("\nPipelines suportados: " C_CYAN "ls | cat" C_RESET
           "  •  " C_CYAN "ps | head" C_RESET "\n\n");
    return 0;
}