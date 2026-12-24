#!/bin/sh
set -eux

SHELL_BIN="./skyrim-shell"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

if [ ! -x "$SHELL_BIN" ]; then
    echo "missing $SHELL_BIN; run make first" >&2
    exit 1
fi

OUTPUT="$TMP_DIR/output.txt"
ERRORS="$TMP_DIR/errors.txt"

printf '%s\n' \
    'echo "quoted words stay together"' \
    'echo "pipe | inside quotes"' \
    'echo "pipeline works" | cat' \
    'echo escaped\|pipe' \
    'echo "stdin reaches cat" | cat' \
    'kill invalid' \
    'kill 0' \
    'exit' | "$SHELL_BIN" >"$OUTPUT" 2>"$ERRORS"

grep -Fq 'quoted words stay together' "$OUTPUT"
grep -Fq 'pipe | inside quotes' "$OUTPUT"
grep -Fq 'pipeline works' "$OUTPUT"
grep -Fq 'escaped|pipe' "$OUTPUT"
grep -Fq 'stdin reaches cat' "$OUTPUT"
grep -Fq 'kill: PID inválido: invalid' "$ERRORS"
grep -Fq 'kill: PID inválido: 0' "$ERRORS"

# Aspas não fechadas e estágios vazios precisam ser rejeitados.
printf '%s\n' \
    'echo "unterminated' \
    'echo invalid || cat' \
    'exit' | "$SHELL_BIN" >"$OUTPUT" 2>"$ERRORS"
grep -Fq 'pipeline inválido' "$ERRORS"

# spawn só confirma sucesso depois que execvp() realmente funciona.
SPAWN_OUTPUT=$(printf '%s\n' 'spawn sleep 30' 'exit' | "$SHELL_BIN" | sed -E 's/\\x1B\\[[0-9;]*m//g')
DAEMON_PID=$(printf '%s\n' "$SPAWN_OUTPUT" |
    sed -n 's/.*Daemon iniciado: PID \([0-9][0-9]*\).*/\1/p')
[ -n "$DAEMON_PID" ]
kill -0 "$DAEMON_PID"
kill "$DAEMON_PID"

# O init deve se recusar a operar fora de um PID namespace próprio.
set +e
./skyrim-init >"$OUTPUT" 2>"$ERRORS"
INIT_STATUS=$?
set -e
[ "$INIT_STATUS" -ne 0 ]
grep -Fq 'deve ser executado como PID 1' "$ERRORS"

echo "PASS: integration tests"
