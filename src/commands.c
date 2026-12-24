#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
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

int cmd_cat(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "uso: cat <arquivo...>\n"); return 1; }
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "r");
        if (!f) { fprintf(stderr, C_RED "cat:" C_RESET " %s: %s\n", argv[i], strerror(errno)); continue; }
        char buf[4096]; size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) fwrite(buf, 1, n, stdout);
        fclose(f);
    }
    return 0;
}

int cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) putchar(' ');
        fputs(argv[i], stdout);
    }
    putchar('\n');
    return 0;
}

int cmd_mkdir(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "uso: mkdir <dir...>\n"); return 1; }
    for (int i = 1; i < argc; i++)
        if (mkdir(argv[i], 0755) != 0)
            fprintf(stderr, C_RED "mkdir:" C_RESET " %s: %s\n", argv[i], strerror(errno));
    return 0;
}

int cmd_rm(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "uso: rm <arquivo...>\n"); return 1; }
    for (int i = 1; i < argc; i++)
        if (unlink(argv[i]) != 0 && rmdir(argv[i]) != 0)
            fprintf(stderr, C_RED "rm:" C_RESET " %s: %s\n", argv[i], strerror(errno));
    return 0;
}

int cmd_pwd(int, char **) {
    char buf[SKYRIM_CWD_MAX];
    if (getcwd(buf, sizeof(buf))) printf("%s\n", buf);
    else                          printf("%s\n", skyrim_cwd);
    return 0;
}

int cmd_ps(int, char **) {
    printf(C_BOLD "  PID  COMM" C_RESET "\n");
    DIR *d = opendir("/proc");
    if (!d) { perror("ps"); return 1; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[256], comm[64] = "?";
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        FILE *f = fopen(path, "r");
        if (f) { if (fgets(comm, sizeof(comm), f)) comm[strcspn(comm, "\n")] = 0; fclose(f); }
        printf("%5s  %s\n", e->d_name, comm);
    }
    closedir(d);
    return 0;
}

int cmd_free(int, char **) {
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

int cmd_date(int, char **) {
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char buf[64];
    strftime(buf, sizeof(buf), "%a %b %d %H:%M:%S %Y", tm);
    printf("%s\n", buf);
    return 0;
}

int cmd_whoami(int, char **) {
    struct passwd *pw = getpwuid(getuid());
    printf("%s\n", pw ? pw->pw_name : "desconhecido");
    return 0;
}

int cmd_uname(int, char **) {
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

int cmd_kill(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "uso: kill <pid>\n"); return 1; }
    pid_t pid = atoi(argv[1]);
    if (kill(pid, SIGTERM) != 0) {
        fprintf(stderr, C_RED "kill:" C_RESET " %s: %s\n", argv[1], strerror(errno));
        return 1;
    }
    return 0;
}

int cmd_spawn(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "uso: spawn <programa> [args...]\n"); return 1; }
    int pfd[2]; pipe(pfd);
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        setsid();
        pid_t pid2 = fork();
        if (pid2 == 0) {
            close(pfd[1]);
            int dn = open("/dev/null", O_RDWR);
            if (dn >= 0) {
                dup2(dn, 0); dup2(dn, 1); dup2(dn, 2);
                if (dn > 2) close(dn);
            }
            execvp(argv[1], &argv[1]);
            _exit(127);
        }
        write(pfd[1], &pid2, sizeof(pid2));
        close(pfd[1]);
        _exit(0);
    }
    close(pfd[1]);
    pid_t daemon_pid = 0;
    read(pfd[0], &daemon_pid, sizeof(daemon_pid));
    close(pfd[0]);
    waitpid(pid, NULL, 0);
    printf("Daemon iniciado: PID " C_YELLOW "%d" C_RESET " (%s)\n", daemon_pid, argv[1]);
    return 0;
}

int cmd_clear(int, char **) { printf("\033[2J\033[H"); return 0; }

int cmd_exit(int, char **) { shell_should_exit = 1; return 0; }

int cmd_help(int, char **) {
    printf(C_BOLD "\nSkyrim OS " C_YELLOW SKYRIM_VERSION C_RESET C_BOLD
           " — comandos disponíveis:" C_RESET "\n\n");
    for (int i = 0; i < command_count; i++)
        printf("  " C_GREEN "%-10s" C_RESET " %s\n", commands[i].name, commands[i].help);
    printf("\nPipelines suportados: " C_CYAN "ls | cat" C_RESET
           "  •  " C_CYAN "ps | head" C_RESET "\n\n");
    return 0;
}