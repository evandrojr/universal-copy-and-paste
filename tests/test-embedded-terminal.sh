#!/usr/bin/env bash
# Testa o heurístico de terminal embutido (ex.: Orca) sem injetar teclas reais.
# Um injetor falso simula o clipboard e registra os acordes enviados.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UCP="$ROOT/bin/ucp"

command -v wl-copy >/dev/null && command -v wl-paste >/dev/null || {
    echo "SKIP: wl-clipboard (wl-copy/wl-paste) não está instalado"
    exit 0
}

if [[ -z "${WAYLAND_DISPLAY:-}" ]]; then
    for sock in /run/user/$(id -u)/wayland-*; do
        [[ -S "$sock" ]] || continue
        export WAYLAND_DISPLAY="$(basename "$sock")"
        break
    done
fi
[[ -n "${WAYLAND_DISPLAY:-}" ]] || { echo "SKIP: sem sessão Wayland"; exit 0; }

FAKE_LOG="$(mktemp)"
FAKE_BIN="${FAKE_LOG}.fake"
BACKUP="$(mktemp)"
HAD_CLIP=0
if wl-paste >"$BACKUP" 2>/dev/null; then HAD_CLIP=1; fi
cleanup() {
    if [[ "$HAD_CLIP" == "1" ]]; then wl-copy <"$BACKUP" >/dev/null 2>&1 || true; fi
    rm -f "$FAKE_LOG" "$FAKE_BIN" "$BACKUP"
}
trap cleanup EXIT

cat >"$FAKE_BIN" <<'SH'
#!/usr/bin/env bash
chord="$*"
echo "$chord" >> "$FAKE_LOG"
case "$chord" in
  "ctrl shift c")
    [[ "${FAKE_MODE:-terminal}" == "terminal" ]] && printf 'NEW\n' | wl-copy >/dev/null 2>&1
    ;;
  "ctrl c")
    [[ "${FAKE_MODE:-terminal}" == "editor" ]] && printf 'EDITOR\n' | wl-copy >/dev/null 2>&1
    ;;
esac
exit 0
SH
chmod +x "$FAKE_BIN"

run_case() {
    local name="$1" override="$2" mode="$3" expected_log="$4" expected_clip="$5"
    printf 'OLD\n' | wl-copy >/dev/null 2>&1
    : >"$FAKE_LOG"
    UCP_ACTIVE_OVERRIDE="$override" UCP_INJECT="$FAKE_BIN" FAKE_MODE="$mode" \
        FAKE_LOG="$FAKE_LOG" "$UCP" copy >/dev/null 2>&1
    local log clip
    log="$(cat "$FAKE_LOG")"
    clip="$(wl-paste 2>/dev/null)"
    if [[ "$log" == "$expected_log" && "$clip" == "$expected_clip" ]]; then
        echo "ok   $name"
    else
        echo "FAIL $name" >&2
        echo "  log:  [$log] (esperado [$expected_log])" >&2
        echo "  clip: [$clip] (esperado [$expected_clip])" >&2
        exit 1
    fi
}

ORCA='{"resourceClass":"orca-ide","caption":"● Orca","isTerminal":false}'
PTY='{"resourceClass":"org.gnome.Ptyxis","caption":"bash","isTerminal":true}'
NAUT='{"resourceClass":"org.gnome.Nautilus","caption":"Files","isTerminal":false}'

run_case "orca terminal: Ctrl+Shift+C, sem fallback" "$ORCA" terminal "ctrl shift c" "NEW"
run_case "orca editor: Ctrl+Shift+C + fallback Ctrl+C" "$ORCA" editor "$(printf 'ctrl shift c\nctrl c')" "EDITOR"
run_case "ptyxis: terminal real, sem heurístico" "$PTY" terminal "ctrl shift c" "NEW"
run_case "app normal: Ctrl+C" "$NAUT" editor "ctrl c" "EDITOR"

out="$(UCP_ACTIVE_OVERRIDE="$ORCA" UCP_DRYRUN=1 "$UCP" copy)"
[[ "$out" == *"embedded terminal"* ]] || { echo "FAIL dry-run orca: $out" >&2; exit 1; }
echo "ok   dry-run mostra o heurístico"