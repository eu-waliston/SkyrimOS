#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>
#include "skyrim.h"

#define SHELL_RESTART_LIMIT 5
#define SHUTDOWN_TIMEOUT_SECONDS 3

#ifndef PROC_SUPER_MAGIC
#define PROC_SUPER_MAGIC 0x9fa0
#endif
#ifndef SYSFS_MAGIC
#define SYSFS_MAGIC 0x62656572
#endif

static volatile sig_atomic_t got_sigterm = 0;

static void on_sigterm(int signal_number)
{
    (void)signal_number;
    got_sigterm = 1;
}

static void boot_msg(const char *message)
{
    printf(C_GREEN "[  OK  ]" C_RESET " %s\n", message);
    fflush(stdout);
}

static void boot_warn(const char *message)
{
    fprintf(stderr, C_YELLOW "[ WARN ]" C_RESET " %s\n", message);
    fflush(stderr);
}

static void ensure_dir(const char *path, mode_t mode)
{
    struct stat st;
    if (mkdir(path, mode) == 0)
        return;
    if (errno == EEXIST && stat(path, &st) == 0 && S_ISDIR(st.st_mode))
        return;
    char message[256];
    snprintf(message, sizeof(message), "não foi possível preparar %s: %s",
             path, strerror(errno));
    boot_warn(message);
}

static int filesystem_matches(const char *target, long expected_type)
{
    struct statfs info;
    return statfs(target, &info) == 0 &&
           (unsigned long)info.f_type == (unsigned long)expected_type;
}

static void mount_one(const char *source, const char *target,
                      const char *filesystem, const char *data,
                      long expected_type)
{
    if (filesystem_matches(target, expected_type)) {
        char message[160];
        snprintf(message, sizeof(message),
                 "%s já está preparado pelo runtime Docker", target);
        boot_msg(message);
        return;
    }

    if (mount(source, target, filesystem, 0, data) == 0) {
        char message[128];
        snprintf(message, sizeof(message), "%s montado", target);
        boot_msg(message);
        return;
    }

    /* Uma corrida entre statfs() e mount() pode terminar em EBUSY. */
    if (errno == EBUSY && filesystem_matches(target, expected_type)) {
        char message[160];
        snprintf(message, sizeof(message),
                 "%s já está preparado pelo runtime Docker", target);
        boot_msg(message);
        return;
    }

    char message[256];
    snprintf(message, sizeof(message), "mount %s falhou: %s",
             target, strerror(errno));
    boot_warn(message);
}

static void mount_filesystems(void)
{
    ensure_dir("/proc", 0555);
    ensure_dir("/sys", 0555);
    ensure_dir("/dev", 0755);
    ensure_dir("/tmp", 01777);
    ensure_dir("/root", 0700);

    mount_one("proc", "/proc", "proc", NULL, PROC_SUPER_MAGIC);
    mount_one("sysfs", "/sys", "sysfs", NULL, SYSFS_MAGIC);

    if (access("/tmp", W_OK | X_OK) == 0)
        boot_msg("Bolsa de Whiterun: /tmp disponível no container");
    else
        boot_warn("o diretório /tmp não está acessível para escrita");
}

static pid_t spawn_shell(void)
{
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "skyrim-init: fork do shell falhou: %s\n", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        execl("/bin/skyrim-shell", "skyrim-shell", (char *)NULL);
        fprintf(stderr, "skyrim-init: não foi possível iniciar o shell: %s\n",
                strerror(errno));
        _exit(127);
    }
    return pid;
}

static void signal_namespace_processes(int signal_number)
{
    DIR *proc = opendir("/proc");
    if (!proc) {
        boot_warn("não foi possível enumerar /proc durante o shutdown");
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(proc)) != NULL) {
        if (!entry->d_name[0] || entry->d_name[0] < '0' ||
            entry->d_name[0] > '9')
            continue;

        char *end = NULL;
        errno = 0;
        long value = strtol(entry->d_name, &end, 10);
        if (errno == ERANGE || end == entry->d_name || *end != '\0' ||
            value <= 1 || value > INT_MAX)
            continue;
        (void)kill((pid_t)value, signal_number);
    }
    closedir(proc);
}

static void shutdown_namespace(void)
{
    boot_msg("Enviando SIGTERM aos processos do namespace...");
    signal_namespace_processes(SIGTERM);

    time_t started = time(NULL);
    int timed_out = 0;
    for (;;) {
        int status;
        pid_t waited;
        do {
            waited = waitpid(-1, &status, WNOHANG);
        } while (waited > 0);
        if (waited < 0 && errno == ECHILD)
            break;
        if (time(NULL) - started >= SHUTDOWN_TIMEOUT_SECONDS) {
            timed_out = 1;
            break;
        }
        usleep(100000);
    }

    if (timed_out) {
        boot_warn("prazo de shutdown atingido; enviando SIGKILL aos processos restantes");
        signal_namespace_processes(SIGKILL);
    } else {
        boot_msg("Processos encerrados graciosamente.");
    }

    /* Coleta filhos que já terminaram sem bloquear indefinidamente. */
    int status;
    while (waitpid(-1, &status, WNOHANG) > 0)
        ;
}

int main(void)
{
    if (getpid() != 1) {
        fprintf(stderr,
                "skyrim-init: deve ser executado como PID 1 em um container/namespace.\n");
        return EXIT_FAILURE;
    }

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_sigterm;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    if (sigaction(SIGTERM, &action, NULL) != 0) {
        fprintf(stderr, "skyrim-init: sigaction(SIGTERM): %s\n", strerror(errno));
        return EXIT_FAILURE;
    }
    signal(SIGINT, SIG_IGN);

    printf("\n" C_CYAN C_BOLD
           "   ____  _            _                ___  ____  \n"
           "  / ___|| | ___   _ _ __(_)_ __ ___   / _ \\/ ___| \n"
           "  \\___ \\| |/ / | | | '__| | '_ ` _ \\ | | | \\___ \\ \n"
           "   ___) |   <| |_| | |  | | | | | | || |_| |___) |\n"
           "  |____/|_|\\_\\\\__, |_|  |_|_| |_| |_| \\___/|____/ \n"
           "              |___/                              \n"
           C_RESET
           "  Skyrim OS " C_YELLOW SKYRIM_VERSION C_RESET
           "  —  \"Fus Ro Dah!\"\n\n");

    boot_msg("Acordando o Dragonborn...");
    mount_filesystems();

    char runtime_hostname[256];
    if (gethostname(runtime_hostname, sizeof(runtime_hostname) - 1) == 0) {
        runtime_hostname[sizeof(runtime_hostname) - 1] = '\0';
        char message[320];
        snprintf(message, sizeof(message),
                 "Hostname fornecido pelo runtime: %s", runtime_hostname);
        boot_msg(message);
    } else {
        boot_warn("não foi possível consultar o hostname fornecido pelo runtime");
    }

    if (setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1) != 0)
        boot_warn("não foi possível configurar PATH");
    if (setenv("HOME", "/root", 1) != 0)
        boot_warn("não foi possível configurar HOME");

    boot_msg("Iniciando skyrim-shell...");
    pid_t shell_pid = spawn_shell();
    if (shell_pid < 0)
        return EXIT_FAILURE;

    unsigned int restart_count = 0;
    int exit_status = EXIT_SUCCESS;

    while (!got_sigterm) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, 0);
        if (pid < 0) {
            if (errno == EINTR && got_sigterm)
                break;
            if (errno == EINTR)
                continue;
            if (errno == ECHILD)
                break;
            fprintf(stderr, "skyrim-init: waitpid: %s\n", strerror(errno));
            exit_status = EXIT_FAILURE;
            break;
        }

        if (pid != shell_pid)
            continue;

        shell_pid = -1;
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            boot_msg("Shell encerrou normalmente.");
            break;
        }

        if (++restart_count > SHELL_RESTART_LIMIT) {
            boot_warn("limite de reinicializações do shell atingido");
            exit_status = EXIT_FAILURE;
            break;
        }

        unsigned int delay = 1U << (restart_count - 1U);
        if (delay > 16U)
            delay = 16U;
        fprintf(stderr,
                "skyrim-init: shell terminou inesperadamente; nova tentativa em %u s (%u/%u).\n",
                delay, restart_count, SHELL_RESTART_LIMIT);
        while (!got_sigterm && sleep(delay) != 0)
            ;
        if (got_sigterm)
            break;

        shell_pid = spawn_shell();
        if (shell_pid < 0) {
            exit_status = EXIT_FAILURE;
            break;
        }
    }

    (void)shell_pid;
    printf("\n[init] Desligando Skyrim OS...\n");
    shutdown_namespace();
    sync();
    /* A saída do PID 1 encerra o PID namespace; o kernel finaliza os demais processos. */
    return exit_status;
}