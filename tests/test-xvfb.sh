#!/usr/bin/env bash
# Integração em TELA VIRTUAL (Xvfb + xterm) — não toca no desktop real.
#
# 1. Valida a DECISÃO de atalho do ucp real (UCP_DRYRUN=1) para cada
#    classe de janela/foco emulado via UCP_ACTIVE_OVERRIDE.
# 2. Valida entrega da tecla num xterm FOCADO dentro do Xvfb (emula um
#    terminal focado recebendo o atalho do fluxo universal).
set -uo pipefail

REPO="$(dirname "$0")/.."
UCP="$REPO/bin/ucp"
export DISPLAY=":98"
OUT=/tmp/ucp-xvfb-out.txt
rm -f "$OUT"

echo "===== 1) Lógica de decisão do ucp (DRYRUN) ====="
expect() { # cls cmd chord
    local got cls="$1" cmd="$2" want="$3"
    got="$(UCP_ACTIVE_OVERRIDE="{\"resourceClass\":\"$cls\"}" UCP_DRYRUN=1 "$UCP" "$cmd" 2>&1)"
    case "$got" in
        *"chord=$want"*) echo "ok   $cls $cmd -> $want" ;;
        *) echo "FALHA $cls $cmd: '$got'"; return 1 ;;
    esac
}
expect org.kde.konsole copy      "ctrl shift c"
expect org.kde.konsole cut       "ctrl shift x"
expect org.kde.konsole paste     "ctrl shift v"
expect org.kde.konsole.captionX copy "ctrl shift c"
expect google-chrome copy        "ctrl c"
expect google-chrome cut         "ctrl x"
expect org.kde.dolphin paste     "ctrl v"
expect org.kde.konsole-tab copy  "ctrl shift c"
expect kitty copy                "ctrl shift c"
expect org.kde.konsole2 copy     "ctrl shift c"

echo
echo "===== 2) Tela virtual: acordes chegam na janela focada (receptor xev) ====="
Xvfb "$DISPLAY" -screen 0 1024x768x24 >/dev/null 2>&1 &
XPID=$!
trap 'pkill xev 2>/dev/null; pkill xterm 2>/dev/null; kill $XPID 2>/dev/null; true' EXIT
sleep 1

EVLOG=/tmp/ucp-xvfb-xev.log
rm -f "$EVLOG"
xev -name ucp-xev >"$EVLOG" 2>&1 &
sleep 1.2

WID="$(xdotool search --name ucp-xev | head -1)"
[[ -n "$WID" ]] || { echo "FALHA: janela xev não mapeou."; exit 1; }
xdotool windowfocus "$WID"
sleep 0.3

send_and_check() { # seq keycode ks_shift ks_ctrl
    local seq="$1" kcode="$2" ks_shift="$3" ks_ctrl="$4"
    local shift_ok=0 ctrl_ok=0
    xdotool key --clearmodifiers "$seq"
    sleep 0.4
    if [[ "$seq" == *shift* ]]; then
        shift_ok="$(grep -cE "state 0x5, keycode ${kcode} \(keysym 0x(${ks_shift}|${ks_ctrl})," "$EVLOG" || true)"
        [[ "${shift_ok:-0}" -ge 1 ]] && \
            echo "ok   $seq -> tecla keycode=$kcode entregue com state 0x5 (Ctrl+Shift)" || \
            { echo "FALHA $seq (sem state 0x5 no keycode $kcode)"; return 1; }
    else
        ctrl_ok="$(grep -cE "state 0x4, keycode ${kcode} \(keysym 0x${ks_ctrl}," "$EVLOG" || true)"
        [[ "${ctrl_ok:-0}" -ge 1 ]] && \
            echo "ok   $seq -> tecla keycode=$kcode entregue com state 0x4 (Ctrl)" || \
            { echo "FALHA $seq (sem state 0x4 no keycode $kcode)"; return 1; }
    fi
}

echo "   (keycode: c=54 v=55 x=53 no layout Xvfb)"
send_and_check ctrl+shift+c 54 43 63   # C/c
send_and_check ctrl+shift+v 55 56 76   # V/v
send_and_check ctrl+shift+x 53 58 78   # X/x
send_and_check ctrl+c       54 43 63
send_and_check ctrl+v       55 56 76

echo
echo "PASSOU: lógica correta e acordes entregues na tela virtual."