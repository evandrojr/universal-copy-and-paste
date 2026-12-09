/*
 * ucp-active-window — KWin bridge for universal copy/cut/paste.
 *
 * Keeps the KWin compositor's active window in sync with the ucp-agent
 * D-Bus object (org.kde.kwin.Scripted /Bridge). Runs persistently once
 * loaded via org.kde.kwin.Scripting.loadScript.
 */

var BRIDGE_SERVICE = "org.kde.kwin.Scripted";
var BRIDGE_PATH = "/Bridge";
var BRIDGE_IFACE = "org.kde.kwin.Scripted.Bridge";

var TERMINAL_TOKENS = ["konsole", "xterm", "uxterm", "rxvt", "alacritty",
    "kitty", "wezterm", "foot", "tilix", "terminator", "st-",
    "gnome-terminal", "xfce4-terminal", "cool-retro-term", "termite"];

function isTerminal(cls) {
    if (!cls) return false;
    var c = cls.toLowerCase();
    for (var i = 0; i < TERMINAL_TOKENS.length; i++) {
        if (c.indexOf(TERMINAL_TOKENS[i]) >= 0) return true;
    }
    return false;
}

function payload(w) {
    if (!w) return "{}";
    return JSON.stringify({
        resourceClass: w.resourceClass || "",
        caption: w.caption || "",
        isTerminal: isTerminal(w.resourceClass)
    });
}

function push(w) {
    callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "UpdateActiveWindow", payload(w));
}

workspace.windowActivated.connect(function (w) {
    push(w);
});

push(workspace.activeWindow);

try {
    var r1 = registerShortcut("ucp-copy", "UCP: copiar universal (Super+C)", "Meta+C",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "copy");
        });
    var r2 = registerShortcut("ucp-cut", "UCP: recortar universal (Super+X)", "Meta+X",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "cut");
        });
    var r3 = registerShortcut("ucp-paste", "UCP: colar universal (Super+V)", "Meta+V",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "paste");
        });
    print("UCP-REGISTERED copy=" + r1 + " cut=" + r2 + " paste=" + r3);
} catch (e) {
    print("UCP-ERROR " + e);
}

try {
    var r1 = registerShortcut("ucp-copy", "UCP: copiar universal (Super+C)", "Meta+C",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "copy");
        });
    var r2 = registerShortcut("ucp-cut", "UCP: recortar universal (Super+X)", "Meta+X",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "cut");
        });
    var r3 = registerShortcut("ucp-paste", "UCP: colar universal (Super+V)", "Meta+V",
        function () {
            callDBus(BRIDGE_SERVICE, BRIDGE_PATH, BRIDGE_IFACE, "Trigger", "paste");
        });
    print("UCP-REGISTERED copy=" + r1 + " cut=" + r2 + " paste=" + r3);
} catch (e) {
    print("UCP-ERROR " + e);
}