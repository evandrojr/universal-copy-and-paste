/*
 * ucp-agent — owns the D-Bus object that receives the active-window push
 * from the KWin bridge script and serves it back to `ucp`.
 *
 * Service : org.kde.kwin.Scripted
 * Path    : /Bridge
 * Iface   : org.kde.kwin.Scripted.Bridge
 *   void  UpdateActiveWindow(string json)   (called by the KWin JS bridge)
 *   string GetActive()                      (called by the ucp CLI)
 *   string GetClass()                       (convenience: resourceClass only)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <fcntl.h>
#include <dbus/dbus.h>

#define SERVICE "org.kde.kwin.Scripted"
#define PATH     "/Bridge"
#define IFACE    "org.kde.kwin.Scripted.Bridge"

static volatile sig_atomic_t running = 1;
static void on_sig(int s) { (void)s; running = 0; }

typedef struct {
    char *json;
    char *cls;
    long ts; /* seconds since epoch of last update */
} State;

static void state_set(State *st, const char *json) {
    /* extract resourceClass best-effort */
    static char cls[256];
    cls[0] = 0;
    if (json) {
        const char *p = strstr(json, "\"resourceClass\":\"");
        if (p) {
            p += strlen("\"resourceClass\":\"");
            size_t i = 0;
            while (p[i] && p[i] != '"' && i < sizeof(cls) - 1) { cls[i] = p[i]; i++; }
            cls[i] = 0;
        }
    }
    free(st->json);
    st->json = json ? strdup(json) : NULL;
    free(st->cls);
    st->cls = strdup(cls);
    st->ts = time(NULL);
}

static DBusHandlerResult handle_msg(DBusConnection *conn, DBusMessage *msg, void *data) {
    State *st = (State *)data;
    if (dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char *iface = dbus_message_get_interface(msg);
    const char *member = dbus_message_get_member(msg);
    DBusMessage *reply = NULL;

    if (iface && !strcmp(iface, IFACE) && !strcmp(member, "UpdateActiveWindow")) {
        DBusError err; dbus_error_init(&err);
        const char *json = NULL;
        if (!dbus_message_get_args(msg, &err, DBUS_TYPE_STRING, &json, DBUS_TYPE_INVALID)) {
            reply = dbus_message_new_error(msg, "org.kde.kwin.Scripted.Error", err.message);
            dbus_error_free(&err);
        } else {
            state_set(st, json);
            reply = dbus_message_new_method_return(msg);
        }
    } else if (iface && !strcmp(iface, IFACE) &&
               (!strcmp(member, "GetActive") || !strcmp(member, "Get") || !strcmp(member, "GetJson"))) {
        reply = dbus_message_new_method_return(msg);
        const char *v = st->json ? st->json : "{}";
        dbus_message_append_args(reply, DBUS_TYPE_STRING, &v, DBUS_TYPE_INVALID);
    } else if (iface && !strcmp(iface, IFACE) && !strcmp(member, "Trigger")) {
        const char *cmd = NULL;
        DBusError err; dbus_error_init(&err);
        if (dbus_message_get_args(msg, &err, DBUS_TYPE_STRING, &cmd, DBUS_TYPE_INVALID)) {
            pid_t pid = fork();
            if (pid == 0) {
                setsid();
                const char *ucp = getenv("UCP_BIN");
                if (!ucp || !*ucp) {
                    const char *home = getenv("HOME");
                    static char buf[512];
                    snprintf(buf, sizeof(buf), "%s/.local/share/ucp/bin/ucp", home ? home : "");
                    ucp = buf;
                }
                execl(ucp, ucp, cmd, (char *)NULL);
                _exit(127);
            }
            char ok[] = "ok";
            const char *v = ok;
            reply = dbus_message_new_method_return(msg);
            dbus_message_append_args(reply, DBUS_TYPE_STRING, &v, DBUS_TYPE_INVALID);
        } else {
            reply = dbus_message_new_error(msg, "org.kde.kwin.Scripted.Error", err.message);
            dbus_error_free(&err);
        }
    } else if (iface && !strcmp(iface, IFACE) && !strcmp(member, "GetClass")) {
        reply = dbus_message_new_method_return(msg);
        const char *v = st->cls ? st->cls : "";
        dbus_message_append_args(reply, DBUS_TYPE_STRING, &v, DBUS_TYPE_INVALID);
    } else if (iface && !strcmp(iface, IFACE) && !strcmp(member, "GetSince")) {
        reply = dbus_message_new_method_return(msg);
        double v = (double)st->ts;
        dbus_message_append_args(reply, DBUS_TYPE_DOUBLE, &v, DBUS_TYPE_INVALID);
    } else if (iface && !strcmp(iface, "org.freedesktop.DBus.Introspectable") &&
               !strcmp(member, "Introspect")) {
        static const char xml[] =
            "<node><interface name=\"org.kde.kwin.Scripted.Bridge\">"
            "<method name=\"UpdateActiveWindow\"><arg type=\"s\" name=\"json\" direction=\"in\"/></method>"
            "<method name=\"GetActive\"><arg type=\"s\" direction=\"out\"/></method>"
            "<method name=\"GetClass\"><arg type=\"s\" direction=\"out\"/></method>"
            "<method name=\"GetSince\"><arg type=\"d\" direction=\"out\"/></method>"
            "<method name=\"Trigger\"><arg type=\"s\" name=\"cmd\" direction=\"in\"/></method>"
            "</interface></node>";
        reply = dbus_message_new_method_return(msg);
        const char *v = xml;
        dbus_message_append_args(reply, DBUS_TYPE_STRING, &v, DBUS_TYPE_INVALID);
    } else {
        reply = dbus_message_new_error(msg, DBUS_ERROR_UNKNOWN_METHOD, "unsupported method");
    }

    if (reply) {
        dbus_connection_send(conn, reply, NULL);
        dbus_message_unref(reply);
        dbus_connection_flush(conn);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void daemonize(void) {
    pid_t pid = fork();
    if (pid < 0) exit(1);
    if (pid > 0) _exit(0);
    setsid();
    pid = fork();
    if (pid < 0) exit(1);
    if (pid > 0) _exit(0);
    umask(0);
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); if (fd > 2) close(fd); }
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "-d")) daemonize();
    else if (argc > 1 && !strcmp(argv[1], "exit")) {
        /* best-effort exit request: handled by owner trigger; ignore */
        return 0;
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGCHLD, SIG_IGN);

    DBusError err; dbus_error_init(&err);
    DBusConnection *conn = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (!conn) {
        fprintf(stderr, "ucp-agent: cannot connect to session bus: %s\n", err.message);
        dbus_error_free(&err);
        return 1;
    }

    int req = dbus_bus_request_name(conn, SERVICE, DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
    if (req != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
        fprintf(stderr, "ucp-agent: cannot own %s (%s) — another agent running?\n",
                SERVICE, err.message ? err.message : "unknown error");
        dbus_error_free(&err);
        return 1;
    }

    State st = {0};
    const DBusObjectPathVTable vtable = { .message_function = handle_msg };
    if (!dbus_connection_try_register_object_path(conn, PATH, &vtable, &st, &err)) {
        fprintf(stderr, "ucp-agent: register path failed: %s\n", err.message);
        dbus_error_free(&err);
        return 1;
    }

    while (running) {
        if (!dbus_connection_read_write(conn, 250)) break;
        while (dbus_connection_dispatch(conn) == DBUS_DISPATCH_DATA_REMAINS) {}
        if (dbus_connection_get_dispatch_status(conn) == DBUS_DISPATCH_COMPLETE)
            usleep(50000);
    }

    free(st.json);
    free(st.cls);
    dbus_connection_unref(conn);
    return 0;
}