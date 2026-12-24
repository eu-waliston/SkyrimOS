#ifndef SKYRIM_H
#define SKYRIM_H

#include <signal.h>

#define SKYRIM_VERSION  "0.2.0"
#define SKYRIM_HOSTNAME "skyrim"
#define SKYRIM_CWD_MAX  4096
#define SKYRIM_LINE_MAX 4096
#define SKYRIM_MAX_ARGS 64
#define SKYRIM_MAX_PIPE 8

/* Cores ANSI */
#define C_RESET  "\033[0m"
#define C_RED    "\033[31m"
#define C_GREEN  "\033[32m"
#define C_YELLOW "\033[33m"
#define C_BLUE   "\033[34m"
#define C_CYAN   "\033[36m"
#define C_BOLD   "\033[1m"

typedef int (*cmd_fn)(int argc, char **argv);

typedef struct {
    const char *name;
    cmd_fn      fn;
    const char *help;
} command_t;

extern const command_t commands[];
extern const int command_count;
extern char skyrim_cwd[SKYRIM_CWD_MAX];
extern volatile sig_atomic_t shell_should_exit;

const command_t *find_command(const char *name);

/* Builtins */
int cmd_cd(int, char **);
int cmd_ls(int, char **);
int cmd_cat(int, char **);
int cmd_echo(int, char **);
int cmd_mkdir(int, char **);
int cmd_rm(int, char **);
int cmd_pwd(int, char **);
int cmd_ps(int, char **);
int cmd_free(int, char **);
int cmd_df(int, char **);
int cmd_date(int, char **);
int cmd_whoami(int, char **);
int cmd_uname(int, char **);
int cmd_hostname(int, char **);
int cmd_kill(int, char **);
int cmd_spawn(int, char **);
int cmd_clear(int, char **);
int cmd_exit(int, char **);
int cmd_help(int, char **);

#endif
