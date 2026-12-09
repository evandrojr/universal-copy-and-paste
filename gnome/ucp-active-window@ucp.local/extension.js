/*
 * ucp-active-window — GNOME Shell bridge for universal copy/paste.
 *
 * Keeps ucp-agent's D-Bus object (org.kde.kwin.Scripted /Bridge) updated
 * with the focused window's WM class. ucp uses this when available and
 * falls back to AT-SPI otherwise.
 *
 * This extension is optional on GNOME: the CLI has an AT-SPI fallback.
 * After a fresh install it starts working after the next login, when
 * GNOME Shell scans the extensions directory.
 */

import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';

const SERVICE = 'org.kde.kwin.Scripted';
const PATH = '/Bridge';
const IFACE = 'org.kde.kwin.Scripted.Bridge';

const TERMINAL_TOKENS = [
    'ptyxis', 'org.gnome.ptyxis', 'gnome-terminal', 'gnome-console',
    'org.gnome.console', 'kgx', 'konsole', 'xterm', 'uxterm', 'rxvt',
    'urxvt', 'alacritty', 'kitty', 'wezterm', 'foot', 'tilix',
    'terminator', 'termite', 'xfce4-terminal', 'cool-retro-term',
    'qterminal', 'lxterminal', 'deepin-terminal', 'sakura',
    'terminology', 'tabby', 'warp', 'ghostty', 'blackbox', 'eterm',
    'st-', 'stterm',
];

function isTerminal(...names) {
    for (const name of names) {
        if (!name)
            continue;
        const text = name.toLowerCase();
        if (TERMINAL_TOKENS.some(token => text.includes(token)))
            return true;
    }
    return false;
}

export default class UcpActiveWindowExtension extends Extension {
    enable() {
        this._focusHandler = global.display.connect(
            'notify::focus-window', () => this._push());
        this._push();
    }

    disable() {
        if (this._focusHandler) {
            global.display.disconnect(this._focusHandler);
            this._focusHandler = 0;
        }
    }

    _push() {
        const window = global.display.focus_window;
        const resourceClass = window?.get_wm_class?.() ?? '';
        const caption = window?.get_title?.() ?? '';
        const payload = JSON.stringify({
            resourceClass,
            caption,
            isTerminal: isTerminal(resourceClass, caption),
        });

        try {
            Gio.DBus.session.call(
                SERVICE,
                PATH,
                IFACE,
                'UpdateActiveWindow',
                new GLib.Variant('(s)', [payload]),
                null,
                Gio.DBusCallFlags.NONE,
                -1,
                null,
                (connection, result) => {
                    try {
                        connection.call_finish(result);
                    } catch (_e) {
                        // ucp-agent may not be running yet; harmless.
                    }
                });
        } catch (e) {
            console.log(`ucp-active-window: ${e}`);
        }
    }
}
