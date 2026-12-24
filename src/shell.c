#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "skyrim.h"

#define MAX_LINE SKYRIM_LINE_MAX
#define MAX_ARGS SKYRIM_MAX_ARGS
#define MAX_PIPE SKYRIM_MAX_PIPE

char skyrim_cwd[SKYRIM_CWD_MAX] = "/";
volatile sig_atomic_t shell_should_exit = 0;

static void refresh_cwd(void)
{
    if (getcwd(skyrim_cwd, sizeof(skyrim_cwd)) == NULL)
        (void)snprintf(skyrim_cwd, sizeof(skyrim_cwd), "?");
}

static void print_prompt(void)
{
    char host[128] = "skyrim";
    if (gethostname(host, sizeof(host) - 1) != 0)
        (void)snprintf(host, sizeof(host), "skyrim");
    host[sizeof(host) - 1] = '\0';

    printf(C_GREEN "dragonborn" C_RESET "@" C_CYAN "%s" C_RESET ":"
           C_BLUE "%s" C_RESET "$ ", host, skyrim_cwd);
    fflush(stdout);
}

static int tokenize(char *line, char **argv, int max)
{
    int argc = 0;
    char *readp = line;
    char *writep = line;
    char quote = '\0';
    int active = 0;

    while (*readp) {
        if (!quote && isspace((unsigned char)*readp)) {
            if (active) {
                *writep++ = '\0';
                active = 0;
            }
            readp++;
            continue;
        }

        if (!quote && (*readp == '\'' || *readp == '"')) {
            if (!active) {
                if (argc >= max - 1)
                    return -1;
                argv[argc++] = writep;
                active = 1;
            }
            quote = *readp++;
            continue;
        }

        if (quote && *readp == quote) {
            quote = '\0';
            readp++;
            continue;
        }

        if (*readp == '\\' && quote != '\'') {
            readp++;
            if (!*readp)
                return -1;
            if (!active) {
                if (argc >= max - 1)
                    return -1;
                argv[argc++] = writep;
                active = 1;
            }
            *writep++ = *readp++;
            continue;
        }

        if (!active) {
            if (argc >= max - 1)
                return -1;
            argv[argc++] = writep;
            active = 1;
        }
        *writep++ = *readp++;
    }

    if (quote)
        return -1;
    if (active)
        *writep++ = '\0';
    argv[argc] = NULL;
    return argc;
}

static int split_pipe(char *line, char **segments, int max)
{
    int count = 1;
    char quote = '\0';
    int escaped = 0;
    segments[0] = line;

    for (char *p = line; *p; p++) {
        if (escaped) {
            escaped = 0;
            continue;
        }
        if (*p == '\\' && quote != '\'') {
            escaped = 1;
            continue;
        }
        if (quote) {
            if (*p == quote)
                quote = '\0';
            continue;
        }
        if (*p == '\'' || *p == '"') {
            quote = *p;
            continue;
        }
        if (*p == '|') {
            if (count >= max)
                return -1;
            *p = '\0';
            segments[count++] = p + 1;
        }
    }

    if (quote || escaped)
        return -1;

    for (int i = 0; i < count; i++) {
        char *p = segments[i];
        while (isspace((unsigned char)*p))
            p++;
        if (*p == '\0')
            return -1;
    }
    return count;
}

static void reset_signals_for_child(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);

    const int signals[] = {
        SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE, SIGCHLD
    };
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
        (void)sigaction(signals[i], &action, NULL);

    sigset_t empty;
    sigemptyset(&empty);
    (void)sigprocmask(SIG_SETMASK, &empty, NULL);
}

static int wait_for_pid(pid_t pid, int *status)
{
    pid_t result;
    do {
        result = waitpid(pid, status, 0);
    } while (result < 0 && errno == EINTR);
    return result == pid ? 0 : -1;
}

static int exec_external(char **argv)
{
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    if (pid == 0) {
        reset_signals_for_child();
        execvp(argv[0], argv);
        fprintf(stderr, C_RED "skyrim:" C_RESET " %s: %s\n",
                argv[0], strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }

    int status = 0;
    if (wait_for_pid(pid, &status) != 0) {
        perror("waitpid");
        return 1;
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return 1;
}

static int run_single(char *segment)
{
    char *argv[MAX_ARGS];
    int argc = tokenize(segment, argv, MAX_ARGS);
    if (argc < 0) {
        fprintf(stderr, "skyrim: sintaxe inválida ou argumentos demais\n");
        return 2;
    }
    if (argc == 0)
        return 0;

    const command_t *command = find_command(argv[0]);
    if (command)
        return command->fn(argc, argv);
    return exec_external(argv);
}

static int exec_pipeline(char *line)
{
    char *segments[MAX_PIPE];
    int count = split_pipe(line, segments, MAX_PIPE);
    if (count < 0) {
        fprintf(stderr,
                "skyrim: pipeline inválido (aspas, estágio vazio ou limite de %d etapas)\n",
                MAX_PIPE);
        return 2;
    }
    if (count == 1)
        return run_single(segments[0]);

    pid_t pids[MAX_PIPE] = {0};
    int launched = 0;
    int previous_read = -1;
    int result = 1;

    for (int i = 0; i < count; i++) {
        int pipefd[2] = {-1, -1};
        if (i < count - 1 && pipe(pipefd) != 0) {
            perror("pipe");
            goto cleanup;
        }

        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            if (pipefd[0] >= 0) close(pipefd[0]);
            if (pipefd[1] >= 0) close(pipefd[1]);
            goto cleanup;
        }

        if (pid == 0) {
            reset_signals_for_child();

            if (previous_read >= 0 &&
                dup2(previous_read, STDIN_FILENO) < 0) {
                perror("dup2 stdin");
                _exit(126);
            }
            if (i < count - 1 &&
                dup2(pipefd[1], STDOUT_FILENO) < 0) {
                perror("dup2 stdout");
                _exit(126);
            }

            if (previous_read >= 0) close(previous_read);
            if (pipefd[0] >= 0) close(pipefd[0]);
            if (pipefd[1] >= 0) close(pipefd[1]);

            char *argv[MAX_ARGS];
            int argc = tokenize(segments[i], argv, MAX_ARGS);
            if (argc < 0) {
                fprintf(stderr, "skyrim: argumentos demais ou aspas inválidas\n");
                _exit(2);
            }
            if (argc == 0)
                _exit(0);

            const command_t *command = find_command(argv[0]);
            if (command) {
                int code = command->fn(argc, argv);
                if (fflush(NULL) != 0)
                    code = 1;
                _exit(code);
            }

            execvp(argv[0], argv);
            fprintf(stderr, C_RED "skyrim:" C_RESET " %s: %s\n",
                    argv[0], strerror(errno));
            _exit(errno == ENOENT ? 127 : 126);
        }

        pids[launched++] = pid;
        if (previous_read >= 0)
            close(previous_read);
        if (i < count - 1) {
            close(pipefd[1]);
            previous_read = pipefd[0];
        } else {
            previous_read = -1;
        }
    }

    for (int i = 0; i < launched; i++) {
        int status = 0;
        if (wait_for_pid(pids[i], &status) != 0) {
            perror("waitpid");
            result = 1;
        } else if (i == launched - 1) {
            result = WIFEXITED(status) ? WEXITSTATUS(status) :
                     (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1);
        }
    }
    return result;

cleanup:
    if (previous_read >= 0)
        close(previous_read);
    for (int i = 0; i < launched; i++)
        (void)kill(pids[i], SIGTERM);
    for (int i = 0; i < launched; i++) {
        int status;
        (void)wait_for_pid(pids[i], &status);
    }
    return 1;
}

int main(void)
{
    (void)signal(SIGINT, SIG_IGN);
    /* SIGTERM permanece com a ação padrão para permitir shutdown do PID 1. */
    refresh_cwd();

    char line[MAX_LINE];
    for (;;) {
        if (shell_should_exit)
            break;

        print_prompt();
        errno = 0;
        if (!fgets(line, sizeof(line), stdin)) {
            if (feof(stdin)) {
                printf("\n");
                break;
            }
            if (errno == EINTR) {
                clearerr(stdin);
                continue;
            }
            perror("fgets");
            return 1;
        }

        if (!strchr(line, '\n') && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF)
                ;
            fprintf(stderr, "skyrim: linha excede o limite de %d caracteres\n",
                    MAX_LINE - 1);
            continue;
        }

        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0')
            continue;

        (void)exec_pipeline(line);
        refresh_cwd();
    }

    printf("Adeus, Dragonborn!\n");
    return 0;
}