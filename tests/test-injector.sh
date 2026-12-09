#!/usr/bin/env bash
# Valida o injetor uinput SEM digitar texto e sem depender do display.
# Usa ScrollLock (tecla inofensiva) e verifica os eventos no evtest.
# Requer: evtest e acesso a /dev/uinput (grupo input ou sudo).
set -uo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
INJECT="$HOME/.local/share/ucp/bin/ucp-inject"
if [[ ! -x "$INJECT" ]]; then INJECT="$REPO/bin/ucp-inject"; fi
SUDO=""
if [[ ! -w /dev/uinput ]]; then SUDO="sudo"; fi

echo "==> Compilando..."
cc -O2 -Wall -o "$INJECT" "$REPO/src/ucp-inject.c" 2>/dev/null

if ! command -v evtest >/dev/null 2>&1; then
    echo "FALHA: evtest não instalado (sudo apt-get install evtest)."
    exit 1
fi

echo "==> Garantindo módulo uinput..."
$SUDO modprobe uinput 2>/dev/null || true

echo "==> Injetando ScrollLock (sem digitar texto) e aguardando o evtest..."
($SUDO "$INJECT" scrolllock --wait-ms 2000 --hold-ms 10000 &) 2>/dev/null
sleep 1.2

DEV="$($SUDO awk '/ucp-inject virtual keyboard/{f=1} f&&/Handlers=/{print; f=0}' /proc/bus/input/devices | grep -o 'event[0-9]*' | head -1)"
if [[ -z "$DEV" ]]; then
    echo "FALHA: device virtual não apareceu."
    exit 1
fi

# Reading /dev/input/event* needs root or the 'input' group, which only
# takes effect after a re-login.
EVSUDO="$SUDO"
if [[ -z "$EVSUDO" && ! -r "/dev/input/$DEV" ]]; then EVSUDO="sudo"; fi

echo "==> Device: $DEV — capturando eventos (evtest)..."
OUT="$($EVSUDO timeout 5 evtest /dev/input/$DEV 2>&1)"
echo "$OUT" | grep -E 'Event: time' | head -8

if echo "$OUT" | grep -qE 'code 70 \(KEY_SCROLLLOCK\)'; then
    echo "PASSOU: KEY_SCROLLLOCK (press/release) emitido pelo kernel."
    exit 0
fi

echo "FALHA: eventos de tecla não vistos no evtest."
exit 1
