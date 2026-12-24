#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/types.h>
#include "skyrim.h"

#define MAX_LINE    1024
#define MAX_ARGS    64
#define MAX_PIPE    8

char skyrim_cwd[SKYRIM_CWD_MAX] = "/";
volatile int shell_should_exit = 0;

static void refresh_cwd(void) {
    if (getcwd(skyrim_cwd, sizeof(skyrim_cwd)) == NULL)
        strcpy(skyrim_cwd, "?");
}

static void print_prompt(void) {
    char host[128] = "skyrim";
    gethostname(host, sizeof(host));
    printf(C_GREEN "dragonborn" C_RESET "@" C_CYAN "%s" C_RESET ":" C_BLUE "%s" C_RESET "$ ",
           host, skyrim_cwd);
    fflush(stdout);
}

static int tokenize(char *line, char **argv, int max) {
    int argc = 0;
    char *p = line;
    while (*p && argc < max - 1) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = '\0';
    }
    argv[argc] = NULL;
    return argc;
}

static int split_pipe(char *line, char **seg, int max) {
    int n = 0;
    char *p = line;
    seg[n++] = p;
    while (*p && n < max) {
        if (*p == '|') { *p = '\0'; seg[n++] = p + 1; }
        p++;
    }
    return n;
}

static void reset_signals_for_child(void) {
    signal(SIGINT,  SIG_DFL);
    signal(SIGTERM, SIG_DFL);
}

static int exec_external(char **argv) {
    pid_t pid = fork();
    if (pid == 0) {
        reset_signals_for_child();
        execvp(argv[0], argv);
        fprintf(stderr, C_RED "skyrim:" C_RESET " %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int st;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

static int run_single(char *seg) {
    char *argv[MAX_ARGS];
    int argc = tokenize(seg, argv, MAX_ARGS);
    if (argc == 0) return 0;

    const command_t *c = find_command(argv[0]);
    if (c) return c->fn(argc, argv);
    return exec_external(argv);
}

static int exec_pipeline(char *line) {
    char *segs[MAX_PIPE];
    int nseg = split_pipe(line, segs, MAX_PIPE);

    if (nseg == 1) return run_single(segs[0]);

    int prev_fd = -1;
    for (int i = 0; i < nseg; i++) {
        int pfd[2] = {-1, -1};
        if (i < nseg - 1) {
            if (pipe(pfd) != 0) { perror("pipe"); return 1; }
        }
        pid_t pid = fork();
        if (pid == 0) {
            reset_signals_for_child();
            if (prev_fd != -1) { dup2(prev_fd, 0); close(prev_fd); }
            if (i < nseg - 1) {
                close(pfd[0]);
                dup2(pfd[1], 1);
                close(pfd[1]);
            }
            char *argv[MAX_ARGS];
            int argc = tokenize(segs[i], argv, MAX_ARGS);
            if (argc == 0) _exit(0);

            const command_t *c = find_command(argv[0]);
            if (c) _exit(c->fn(argc, argv));

            execvp(argv[0], argv);
            fprintf(stderr, C_RED "skyrim:" C_RESET " %s: %s\n", argv[0], strerror(errno));
            _exit(127);
        }
        if (prev_fd != -1) close(prev_fd);
        if (i < nseg - 1) { close(pfd[1]); prev_fd = pfd[0]; }
        else               { prev_fd = -1; }
    }
    while (wait(NULL) > 0) ;
    return 0;
}

int main(void) {
    signal(SIGINT, SIG_IGN);      /* shell não morre com Ctrl+C */
    signal(SIGTERM, SIG_IGN);
    refresh_cwd();

    char line[MAX_LINE];
    for (;;) {
        if (shell_should_exit) break;
        print_prompt();
        if (!fgets(line, sizeof(line), stdin)) {
            if (feof(stdin)) { printf("\n"); break; }
            continue;
        }
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;

        exec_pipeline(line);
        refresh_cwd();
    }
    printf("Adeus, Dragonborn!\n");
    return 0;
}