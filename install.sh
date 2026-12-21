#!/usr/bin/env bash
# UCP installer — universal copy/cut/paste.
#
# KDE Plasma (Wayland): KWin bridge + khotkeys (the original design).
# GNOME (Wayland/X11):  AT-SPI active-window helper + gsettings shortcuts,
#                        with an optional GNOME Shell extension.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_DIR="$HOME/.local/share/ucp"
BIN_DIR="$HOME/.local/bin"
USER_ID="$(id -u)"
USER_NAME="$(id -un)"
DESKTOP="${XDG_CURRENT_DESKTOP:-}${KDE_FULL_SESSION:-}"

is_gnome() {
    case "$DESKTOP" in
        *GNOME*|*gnome*|*Unity*|*ubuntu*) return 0 ;;
    esac
    return 1
}

is_kde() {
    case "$DESKTOP" in
        *KDE*|*kde*|*Plasma*|*plasma*|true) return 0 ;;
    esac
    return 1
}

SUDO=""
if [[ "$EUID" -ne 0 ]]; then
    if sudo -n true 2>/dev/null; then
        SUDO="sudo -n"
    else
        SUDO="sudo"
    fi
fi

echo "==> UCP installer — instalação para o usuário $USER_NAME."
echo "    Desktop detectado: ${DESKTOP:-desconhecido}"

echo "==> Instalando dependências (sudo pode pedir senha)..."
if command -v apt-get >/dev/null 2>&1; then
    $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y \
        gcc pkg-config libdbus-1-dev \
        python3-dbus python3-gi python3-pyatspi \
        acl evtest wl-clipboard xclip x11-utils xdotool xvfb xterm >/dev/null
else
    echo "   apt-get não encontrado; instale manualmente: gcc, libdbus-1-dev, python3-pyatspi"
fi

echo "==> Compilando ucp-inject e ucp-agent..."
mkdir -p "$INSTALL_DIR/bin"
cc -O2 -Wall -o "$INSTALL_DIR/bin/ucp-inject" "$REPO/src/ucp-inject.c"
cc -O2 -Wall -o "$INSTALL_DIR/bin/ucp-agent" "$REPO/src/ucp-agent.c" $(pkg-config --cflags --libs dbus-1)

echo "==> Instalando scripts..."
cp -f "$REPO/bin/ucp" "$INSTALL_DIR/bin/ucp"
cp -f "$REPO/bin/ucp-active" "$INSTALL_DIR/bin/ucp-active"
cp -f "$REPO/bin/ucp-gnome-setup" "$INSTALL_DIR/bin/ucp-gnome-setup"
if [[ -f "$REPO/bin/ucp-global" ]]; then
    cp -f "$REPO/bin/ucp-global" "$INSTALL_DIR/bin/ucp-global"
fi
chmod +x "$INSTALL_DIR/bin/ucp" "$INSTALL_DIR/bin/ucp-active" \
    "$INSTALL_DIR/bin/ucp-inject" "$INSTALL_DIR/bin/ucp-agent" \
    "$INSTALL_DIR/bin/ucp-gnome-setup"
if [[ -f "$INSTALL_DIR/bin/ucp-global" ]]; then
    chmod +x "$INSTALL_DIR/bin/ucp-global"
fi

echo "==> Configuração do ucp..."
mkdir -p "$HOME/.config/ucp"
CONFIG="$HOME/.config/ucp/config"
if [[ ! -f "$CONFIG" ]]; then
    cat >"$CONFIG" <<'EOF'
# Apps com terminal embutido na mesma janela (ex.: "orca-ide"). O AT-SPI
# reporta o app, não o painel de terminal. Para copiar nesses apps, o ucp
# tenta o acorde de terminal (Ctrl+Shift+C) e só usa o acorde do app
# (Ctrl+C) se a área de transferência não mudar (foco no editor).
# Separar por espaços. Vazio desliga o heurístico.
EMBEDDED_TERMINAL_APPS="orca-ide"
EOF
    echo "   Criado $CONFIG"
else
    echo "   Configuração existente mantida: $CONFIG"
fi

mkdir -p "$BIN_DIR"
ln -sf "$INSTALL_DIR/bin/ucp" "$BIN_DIR/ucp"
ln -sf "$INSTALL_DIR/bin/ucp-active" "$BIN_DIR/ucp-active"
ln -sf "$INSTALL_DIR/bin/ucp-agent" "$BIN_DIR/ucp-agent"
ln -sf "$INSTALL_DIR/bin/ucp-inject" "$BIN_DIR/ucp-inject"

echo "==> Garantindo acesso ao /dev/uinput..."
if ! getent group input >/dev/null; then
    $SUDO groupadd input 2>/dev/null || true
fi
if ! id -nG "$USER_NAME" | tr ' ' '\n' | grep -qx 'input'; then
    $SUDO usermod -aG input "$USER_NAME" || true
    echo "   Usuário adicionado ao grupo 'input'. Vale após re-login."
fi
if [[ ! -e /dev/uinput ]]; then
    $SUDO modprobe uinput 2>/dev/null || true
fi
SETFACL="$(command -v setfacl || true)"
if [[ -n "$SETFACL" ]]; then
    printf 'KERNEL=="uinput", SUBSYSTEM=="misc", MODE="0660", GROUP="input", RUN+="%s -m u:%s:rw /dev/uinput"\n' \
        "$SETFACL" "$USER_ID" | $SUDO tee /etc/udev/rules.d/99-ucp-uinput.rules >/dev/null
    $SUDO udevadm control --reload-rules 2>/dev/null || true
    $SUDO udevadm trigger --sysname-match=uinput 2>/dev/null || true
    if [[ -e /dev/uinput ]]; then
        $SUDO "$SETFACL" -m "u:$USER_ID:rw" /dev/uinput 2>/dev/null || true
    fi
fi
if [[ -w /dev/uinput ]]; then
    echo "   /dev/uinput acessível agora."
else
    echo "   AVISO: /dev/uinput ainda não acessível; faça re-login para o grupo 'input'."
fi

echo "==> Autostart do ucp-agent..."
mkdir -p "$HOME/.config/autostart"
cat > "$HOME/.config/autostart/ucp-agent.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=ucp-agent
Comment=Universal Copy/Paste agent
Exec=$INSTALL_DIR/bin/ucp-agent
X-GNOME-Autostart-enabled=true
NoDisplay=true
Terminal=false
EOF
chmod +x "$HOME/.config/autostart/ucp-agent.desktop"

if is_gnome; then
    echo "==> Configurando GNOME (atalhos + ponte opcional)..."
    mkdir -p "$HOME/.local/share/gnome-shell/extensions"
    rm -rf "$HOME/.local/share/gnome-shell/extensions/ucp-active-window@ucp.local"
    cp -r "$REPO/gnome/ucp-active-window@ucp.local" \
        "$HOME/.local/share/gnome-shell/extensions/"
    "$INSTALL_DIR/bin/ucp-gnome-setup"
else
    echo "==> Configurando KDE (KWin bridge + khotkeys)..."
    mkdir -p "$INSTALL_DIR/kwin"
    cp -r "$REPO/kwin/ucp-active-window" "$INSTALL_DIR/kwin/"
    mkdir -p "$HOME/.local/share/kwin/scripts"
    cp -r "$REPO/kwin/ucp-active-window" "$HOME/.local/share/kwin/scripts/"

    if command -v kwriteconfig6 >/dev/null 2>&1; then
        kwriteconfig6 --file kwinrc --group Plugins --key ucp-active-windowEnabled true 2>/dev/null || true
    elif command -v kwriteconfig5 >/dev/null 2>&1; then
        kwriteconfig5 --file kwinrc --group Plugins --key ucp-active-windowEnabled true 2>/dev/null || true
    fi
    if command -v qdbus6 >/dev/null 2>&1; then
        qdbus6 org.kde.KWin /KWin reconfigure 2>/dev/null || true
    elif command -v qdbus >/dev/null 2>&1; then
        qdbus org.kde.KWin /KWin reconfigure 2>/dev/null || true
    else
        dbus-send --session --print-reply --dest=org.kde.KWin /KWin \
            org.kde.KWin.reconfigure >/dev/null 2>&1 || true
    fi

    mkdir -p "$HOME/.config"
    KH="$HOME/.config/khotkeysrc"
    cp -n "$KH" "$KH.ucp.bak.pre-ucp" 2>/dev/null || true
    gen_entry() {
        local n="$1" action="$2" seq="$3"
        cat >> "$KH" <<EOF
[Data_$n]
Comment=UCP $action
Enabled=true
CurrentTrigger1=$seq
Type=COMMAND_ACTION

[Data_${n}Actions]
[Data_${n}Actions0]
CommandURL=$BIN_DIR/ucp $action
Type=COMMAND
EOF
    }
    gen_entry 1 copy 'Super+C'
    gen_entry 2 cut 'Super+X'
    gen_entry 3 paste 'Super+V'
    if command -v qdbus6 >/dev/null 2>&1; then
        qdbus6 org.kde.kglobalaccel /khotkeys reread_configuration 2>/dev/null || true
    elif command -v qdbus >/dev/null 2>&1; then
        qdbus org.kde.kglobalaccel /khotkeys reread_configuration 2>/dev/null || true
    fi
fi

echo "==> Iniciando ucp-agent..."
if ! pgrep -f "$INSTALL_DIR/bin/ucp-agent" >/dev/null 2>&1; then
    "$INSTALL_DIR/bin/ucp-agent" -d >/dev/null 2>&1 || true
fi

echo
echo "==> CONCLUÍDO."
if is_gnome; then
    echo "   · Teste agora: Super+C / Super+X / Super+V."
    echo "   · O teste de decisão (sem injetar):"
    echo "       UCP_DRYRUN=1 ucp copy"
    echo "   · Diagnóstico: tests/test-live-session.sh"
    echo "   · Teste do injetor (kernel): tests/test-injector.sh"
    echo "   · Faça logout/login para ativar a extensão GNOME e o grupo 'input'."
else
    echo "   · Faça logout/login para carregar o script KWin e o grupo 'input'."
    echo "   · Confira os atalhos em System Settings > Shortcuts > Custom Shortcuts."
fi
