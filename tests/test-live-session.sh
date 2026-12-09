#!/usr/bin/env bash
# LIVE-SESSION test — verifica a cadeia na sua sessão.
# NÃO injeta teclas por padrão. Use UCP_LIVE_TYPE=1 para o teste de digitação.
set -uo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
UCP="$REPO/bin/ucp"
UCP_ACTIVE="$REPO/bin/ucp-active"
RED='\033[0;31m'; GREEN='\033[0;32m'; NC='\033[0m'
ok(){ echo -e "${GREEN}PASSOU${NC} $*"; }
bad(){ echo -e "${RED}FALHA${NC} $*"; }

[[ -n "${WAYLAND_DISPLAY:-}" || -n "${DISPLAY:-}" ]] || { bad "sem sessão gráfica."; exit 1; }

DESKTOP="${XDG_CURRENT_DESKTOP:-}${KDE_FULL_SESSION:-}"
case "$DESKTOP" in
    *KDE*|*kde*|*Plasma*|*plasma*|true)
        echo "==> 1. D-Bus do KWin acessível?"
        if dbus-send --session --print-reply --dest=org.kde.KWin /KWin \
            org.freedesktop.DBus.Introspectable.Introspect >/dev/null 2>&1; then
            ok "KWin D-Bus"
        else
            bad "sem org.kde.KWin"; exit 1
        fi
        ;;
    *)
        echo "==> 1. Sessão GNOME/outra (sem KWin)"
        ok "sessão gráfica: ${XDG_CURRENT_DESKTOP:-desconhecida}"
        ;;
esac

echo "==> 2. Detecção da janela ativa"
if [[ -x "$UCP_ACTIVE" ]]; then
    ACTIVE="$("$UCP_ACTIVE" 2>/dev/null || true)"
    if [[ -n "$ACTIVE" ]]; then
        ok "janela ativa: $ACTIVE"
    else
        bad "não foi possível detectar a janela ativa (AT-SPI)."
    fi
else
    bad "ucp-active não encontrado."
fi

echo "==> 3. DRYRUN (não injeta nada)"
for c in copy cut paste; do
    UCP_DRYRUN=1 "$UCP" "$c" || bad "DRYRUN falhou para $c"
done

if [[ "$DESKTOP" == *GNOME* || "$DESKTOP" == *gnome* || "$DESKTOP" == *ubuntu* ]]; then
    echo "==> 4. Atalhos GNOME (gsettings)"
    BINDINGS="$(gsettings get org.gnome.settings-daemon.plugins.media-keys custom-keybindings 2>/dev/null || true)"
    for id in ucp-copy ucp-cut ucp-paste; do
        if [[ "$BINDINGS" == *"$id"* ]]; then
            ok "atalho $id registrado"
        else
            bad "atalho $id NÃO registrado"
        fi
    done
fi

echo "==> 5. Acesso ao /dev/uinput"
if [[ -w /dev/uinput ]]; then
    ok "/dev/uinput gravável"
else
    bad "/dev/uinput não gravável (re-login ou grupo input)"
fi

if [[ "${UCP_LIVE_TYPE:-0}" == "1" ]]; then
    echo "==> 6. INJEÇÃO REAL (opcional). Abra um bloco de notas e pressione Enter..."
    read -r _
    echo "   Digitando 'ucp-live-test' na janela focada em 2s..."
    sleep 2
    "$REPO/bin/ucp-inject" -t "ucp-live-test"
    echo "   Conferiu? SE sim, funcionou."
else
    echo "==> 6. pulado (UCP_LIVE_TYPE=1 para injetar 'ucp-live-test')."
fi
echo
echo "Testes ao vivo concluídos."
