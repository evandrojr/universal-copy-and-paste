/*
 * ucp-refresh — transient KWin script used by `ucp` to force a fresh
 * active-window push when the agent data is missing or stale.
 * Loaded via org.kde.kwin.Scripting.loadScript, run, then unloaded.
 */

var BRIDGE_SERVICE = "org.kde.kwin.Scripted";
var BRIDGE_PATH = "/Bridge";
var BRIDGE_IFACE = "org.kde.kwin.Scripted.Bridge";

function isTerminal(cls) {
    if (!cls) return false;
    var c = cls.toLowerCase();
    var tokens = ["konsole", "xterm", "uxterm", "rxvt", "alacritty", "kitty",
        "wezterm", "foot", "tilix", "terminator", "st-", "gnome-terminal",
        "xfce4-terminal", "cool-retro-term", "termite"];
    for (var i = 0; i < tokens.length; i++) {
        if (c.indexOf(tokens[i]) >= 0) return true;
    }
    return false;
}

var w = workspace.activeWindow;
var json = w ? JSON.stringify({
    resourceClass: w.resourceClass || "",
    caption: w.caption || "",
    isTerminal: isTerminal(w.resourceClass)
}) : "{}";

callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "UpdateActiveWindow", json);