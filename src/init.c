#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <sys/reboot.h>
#include "skyrim.h"

static volatile sig_atomic_t got_sigterm = 0;

static void on_sigterm(int s) { (void)s; got_sigterm = 1; }

static void boot_msg(const char *msg) {
    printf(C_GREEN "[  OK  ]" C_RESET " %s\n", msg);
    fflush(stdout);
    usleep(120000);
}

static void ensure_dir(const char *path, mode_t mode) {
    if (mkdir(path, mode) != 0 && errno != EEXIST) { /* ignorar */ }
}

static void mount_filesystems(void) {
    ensure_dir("/proc", 0555);
    ensure_dir("/sys",  0555);
    ensure_dir("/dev",  0755);
    ensure_dir("/tmp",  1777);

    if (mount("proc",  "/proc", "proc",  0, NULL) == 0)
        boot_msg("Thu'um ativado: /proc montado");
    if (mount("sysfs", "/sys",  "sysfs", 0, NULL) == 0)
        boot_msg("Sabedoria antiga: /sys montado");
    if (mount("tmpfs", "/tmp",  "tmpfs", 0, "size=64m") == 0)
        boot_msg("Bolsa de Whiterun: /tmp (tmpfs) montado");
}

static pid_t spawn_shell(void) {
    pid_t pid = fork();
    if (pid == 0) {
        execl("/bin/skyrim-shell", "skyrim-shell", NULL);
        fprintf(stderr, "skyrim-init: falha ao iniciar shell: %s\n", strerror(errno));
        _exit(127);
    }
    return pid;
}

int main(void) {
    signal(SIGINT,  SIG_IGN);        /* PID 1 ignora SIGINT */
    signal(SIGTERM, on_sigterm);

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
    boot_msg("Definindo hostname -> " SKYRIM_HOSTNAME);
    sethostname(SKYRIM_HOSTNAME, strlen(SKYRIM_HOSTNAME));
    ensure_dir("/root", 0700);
    setenv("PATH", "/sbin:/usr/sbin:/bin:/usr/bin", 1);
    setenv("HOME", "/root", 1);
    boot_msg("Entrando em Whiterun (iniciando shell)...");

    pid_t shell_pid = spawn_shell();

    /* Loop de reaping (PID 1 recebe todos os órfãos) */
    for (;;) {
        int status;
        pid_t pid = waitpid(-1, &status, 0);
        if (pid < 0) {
            if (errno == EINTR) {
                if (got_sigterm) break;
                continue;
            }
            break;
        }
        if (pid == shell_pid) {
            if (got_sigterm) break;
            printf("\n[init] shell finalizado — reiniciando...\n");
            shell_pid = spawn_shell();
        }
    }

    printf("\n[init] Desligando Skyrim OS...\n");
    if (shell_pid > 0) {
        kill(shell_pid, SIGTERM);
        waitpid(shell_pid, NULL, 0);
    }
    sync();
    reboot(RB_POWER_OFF);
    return 0;
}