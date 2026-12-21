/*
 * ucp-inject — inject keystrokes through a virtual uinput keyboard.
 * Works on any Linux compositor (Wayland/X11) regardless of protocol support.
 *
 * Usage:
 *   ucp-inject [--chord <key>...] [--text <string>] [--delay-ms <n>]
 *              [--wait-ms <n>] [--hold-ms <n>]
 *   ucp-inject ctrl shift c        # press ctrl+shift+c together
 *   ucp-inject -t "hello world"
 *
 * Keys are Linux input names (ctrl, shift, alt, super, a..z, 0..9, enter,
 * backspace, tab, insert, space, comma, period, left/right/up/down, f1..f12).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <dirent.h>
#include <ctype.h>
#include <limits.h>
#include <linux/uinput.h>
#include <linux/input.h>

static struct uinput_setup usetup;
static int delay_ms_arg = 20;

static void msleep(int ms) { usleep(ms * 1000); }

/*
 * True if any other input device still has a key held. UCP is fired by a
 * Super+<key> shortcut on key press, so Super and C/X/V are usually still
 * physically down when we inject. Two things break then: apps see
 * Super+Ctrl+C and ignore it, and libinput/mutter count key presses
 * seat-wide, so our "c" press is swallowed while the physical "c" is down.
 * Query the kernel key state of every /dev/input/event* (EVIOCGKEY).
 */
static long elapsed_ms(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0->tv_sec) * 1000 + (t.tv_nsec - t0->tv_nsec) / 1000000;
}

static int contains_ci(const char *haystack, const char *needle)
{
    size_t nlen = strlen(needle);
    if (!nlen) return 1;
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen) return 1;
    }
    return 0;
}

static int read_text_file(const char *path, char *buf, size_t size)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return 1;
}

/*
 * Only inspect real keyboards. Opening and closing every evdev device
 * (buttons, touchpad, audio, virtual keyboards) is expensive: each close
 * can cost milliseconds, adding >100 ms per shortcut. The sysfs name and
 * capability bitmap identify keyboards cheaply without opening them.
 */
static int is_candidate_keyboard(const char *evname)
{
    char path[PATH_MAX], namebuf[256], cap[4096];
    static const char *skip[] = {
        "ucp-inject", "virtual", "uinput", "ydotoold", "rustdesk", "fake", NULL
    };

    snprintf(path, sizeof(path), "/sys/class/input/%s/device/name", evname);
    if (!read_text_file(path, namebuf, sizeof(namebuf))) return 0;
    for (int i = 0; skip[i]; i++)
        if (contains_ci(namebuf, skip[i])) return 0;

    snprintf(path, sizeof(path), "/sys/class/input/%s/device/capabilities/key", evname);
    if (!read_text_file(path, cap, sizeof(cap))) return 0;
    /* The bitmap is printed highest word first; the last token is the word
       for key codes 0..63, where KEY_C (46) identifies a keyboard. */
    char *last = NULL, *tok = strtok(cap, " \t\r\n");
    while (tok) { last = tok; tok = strtok(NULL, " \t\r\n"); }
    if (!last) return 0;
    unsigned long long word0 = strtoull(last, NULL, 16);
    return (word0 & (1ULL << (KEY_C % 64))) != 0;
}

static int keys_held(void)
{
    int held = 0;
    DIR *dir = opendir("/dev/input");
    if (!dir) return 0;

    struct dirent *de;
    while (!held && (de = readdir(dir))) {
        const char *name = de->d_name;
        if (strncmp(name, "event", 5) || !isdigit((unsigned char)name[5]))
            continue;
        if (!is_candidate_keyboard(name)) continue;

        char path[PATH_MAX];
        snprintf(path, sizeof(path), "/dev/input/%s", name);
        int efd = open(path, O_RDONLY | O_NONBLOCK);
        if (efd < 0) continue;
        unsigned char bits[KEY_MAX / 8 + 1];
        memset(bits, 0, sizeof(bits));
        if (ioctl(efd, EVIOCGKEY(sizeof(bits)), bits) >= 0) {
            /* keyboard keys only; ignore mouse buttons (BTN_MISC+) */
            for (int k = 1; k < BTN_MISC && !held; k++)
                if ((bits[k / 8] >> (k % 8)) & 1) held = 1;
        }
        close(efd);
    }
    closedir(dir);
    return held;
}

static void syn(int fd) {
    struct input_event ev = {0};
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    ev.value = 0;
    write(fd, &ev, sizeof(ev));
}

static void ev_key(int fd, unsigned int code, int value) {
    struct input_event ev = {0};
    ev.type = EV_KEY;
    ev.code = code;
    ev.value = value;
    write(fd, &ev, sizeof(ev));
    syn(fd);
}

static unsigned int alpha_code(char c) {
    /*
     * evdev letter keycodes follow the physical QWERTY rows, so they are
     * not contiguous: a=30, b=48, c=46, ...  A lookup table is required;
     * arithmetic such as KEY_A + (c - 'a') produces the wrong key.
     */
    static const unsigned int codes[26] = {
        KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G,
        KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N,
        KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U,
        KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    };
    if (c >= 'a' && c <= 'z')
        return codes[c - 'a'];
    if (c >= 'A' && c <= 'Z')
        return codes[c - 'A'];
    return 0;
}

static unsigned int digit_code(char c) {
    if (c == '0')
        return KEY_0;
    if (c >= '1' && c <= '9')
        return KEY_1 + (c - '1');
    return 0;
}

static int keycode(const char *name) {
    struct { const char *n; unsigned int c; } map[] = {
        {"ctrl", KEY_LEFTCTRL}, {"shift", KEY_LEFTSHIFT},
        {"alt", KEY_LEFTALT}, {"altgr", KEY_RIGHTALT},
        {"super", KEY_LEFTMETA}, {"meta", KEY_LEFTMETA},
        {"enter", KEY_ENTER}, {"return", KEY_ENTER},
        {"backspace", KEY_BACKSPACE}, {"tab", KEY_TAB},
        {"insert", KEY_INSERT}, {"space", KEY_SPACE},
        {"esc", KEY_ESC}, {"escape", KEY_ESC},
        {"left", KEY_LEFT}, {"right", KEY_RIGHT},
        {"up", KEY_UP}, {"down", KEY_DOWN},
        {"home", KEY_HOME}, {"end", KEY_END},
        {"pgup", KEY_PAGEUP}, {"pgdown", KEY_PAGEDOWN},
        {"delete", KEY_DELETE}, {"minus", KEY_MINUS},
        {"equal", KEY_EQUAL}, {"comma", KEY_COMMA},
        {"period", KEY_DOT}, {"slash", KEY_SLASH},
        {"semicolon", KEY_SEMICOLON}, {"quote", KEY_APOSTROPHE},
        {"backslash", KEY_BACKSLASH}, {"backtick", KEY_GRAVE},
        {"bracketleft", KEY_LEFTBRACE}, {"bracketright", KEY_RIGHTBRACE},
        {"capslock", KEY_CAPSLOCK}, {"print", KEY_SYSRQ},
        {"scrolllock", KEY_SCROLLLOCK}, {"pause", KEY_PAUSE},
        {NULL, 0}
    };
    if (name[1] == '\0') {
        unsigned int code = alpha_code(name[0]);
        if (code)
            return code;
        code = digit_code(name[0]);
        if (code)
            return code;
    }
    if (name[0] == 'f' && strlen(name) > 1) {
        static const unsigned int fkeys[24] = {
            KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
            KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
            KEY_F13, KEY_F14, KEY_F15, KEY_F16, KEY_F17, KEY_F18,
            KEY_F19, KEY_F20, KEY_F21, KEY_F22, KEY_F23, KEY_F24,
        };
        long n = strtol(name + 1, NULL, 10);
        if (n >= 1 && n <= 24)
            return fkeys[n - 1];
    }
    for (int i = 0; map[i].n; i++)
        if (!strcmp(name, map[i].n))
            return map[i].c;
    return 0;
}

int main(int argc, char **argv) {
    int chord_mode = 0;
    int text_mode = 0;
    const char *text = NULL;
    int keys[16];
    int nkeys = 0;
    int hold_ms = 0;
    int wait_ms = 80;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--hold-ms") && i + 1 < argc) {
            hold_ms = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--wait-ms") && i + 1 < argc) {
            wait_ms = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--delay-ms") && i + 1 < argc) {
            delay_ms_arg = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--text") && i + 1 < argc) {
            text_mode = 1;
            text = argv[++i];
        } else if (!strcmp(argv[i], "-t") && i + 1 < argc) {
            text_mode = 1;
            text = argv[++i];
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "unknown option: %s\n", argv[i]);
            return 2;
        } else {
            chord_mode = 1;
            int c = keycode(argv[i]);
            if (!c) {
                fprintf(stderr, "unknown key: %s\n", argv[i]);
                return 2;
            }
            if (nkeys < 16)
                keys[nkeys++] = c;
        }
    }

    if (!chord_mode && !text_mode) {
        fprintf(stderr, "usage: ucp-inject [key...] | -t <text> [--delay-ms <ms>]\n");
        return 2;
    }

    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "cannot open /dev/uinput: %s (need root or 'input' group)\n",
                strerror(errno));
        return 1;
    }

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    ioctl(fd, UI_SET_EVBIT, EV_MSC);
    ioctl(fd, UI_SET_EVBIT, EV_REP);

    /*
     * udev/libinput classify a uinput device as a keyboard (and therefore
     * let the compositor route its events to the focused window) only when
     * it advertises a realistic keyboard key set. Announcing just the keys
     * of the current chord yields ID_INPUT_KEY instead of
     * ID_INPUT_KEYBOARD, and GNOME silently drops the events.
     */
    for (int code = 1; code < 256; code++)
        ioctl(fd, UI_SET_KEYBIT, code);

    unsigned int to_enable[48];
    int nto = 0;
    if (chord_mode) {
        for (int i = 0; i < nkeys; i++) to_enable[nto++] = keys[i];
    } else {
        for (size_t i = 0; i < strlen(text); i++) {
            unsigned char ch = text[i];
            unsigned int code = 0;
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))
                code = alpha_code(ch);
            else if (ch >= '0' && ch <= '9')
                code = digit_code(ch);
            else switch (ch) {
                case ' ': code = KEY_SPACE; break;
                case '\n': code = KEY_ENTER; break;
                case '\t': code = KEY_TAB; break;
                case '-': case '_': code = KEY_MINUS; break;
                case '=' : case '+': code = KEY_EQUAL; break;
                case ',' : case '<': code = KEY_COMMA; break;
                case '.' : case '>': code = KEY_DOT; break;
                case '/' : case '?': code = KEY_SLASH; break;
                case ';' : case ':': code = KEY_SEMICOLON; break;
                case '\'': case '"': code = KEY_APOSTROPHE; break;
                case '[' : case '{': code = KEY_LEFTBRACE; break;
                case ']' : case '}': code = KEY_RIGHTBRACE; break;
                case '\\': case '|': code = KEY_BACKSLASH; break;
                case '`' : case '~': code = KEY_GRAVE; break;
                case '!' : code = KEY_1; break;
                case '@' : code = KEY_2; break;
                case '#' : code = KEY_3; break;
                case '$' : code = KEY_4; break;
                case '%' : code = KEY_5; break;
                case '^' : code = KEY_6; break;
                case '&' : code = KEY_7; break;
                case '*' : code = KEY_8; break;
                case '(' : code = KEY_9; break;
                case ')' : code = KEY_0; break;
                default: continue;
            }
            int dup = 0;
            for (int j = 0; j < nto; j++) if (to_enable[j] == code) { dup = 1; break; }
            if (!dup) to_enable[nto++] = code;
        }
    }

    for (int i = 0; i < nto; i++)
        ioctl(fd, UI_SET_KEYBIT, to_enable[i]);

    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x5555;
    usetup.id.product = 0x5555;
    strcpy(usetup.name, "ucp-inject virtual keyboard");

    ioctl(fd, UI_DEV_SETUP, &usetup);
    ioctl(fd, UI_DEV_CREATE);
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    if (chord_mode) {
        /* Wait (max 1.5 s) for the user to release the shortcut keys. This
         * overlaps with the compositor picking up the new virtual device. */
        for (int waited = 0; waited < 1500 && keys_held(); waited += 10)
            msleep(10);
        /* Ensure the compositor had wait_ms to enumerate the device. */
        long left = wait_ms - elapsed_ms(&t0);
        if (left > 0) msleep((int)left);
        for (int i = 0; i < nkeys; i++) ev_key(fd, keys[i], 1);
        msleep(delay_ms_arg);
        for (int i = nkeys - 1; i >= 0; i--) ev_key(fd, keys[i], 0);
    } else {
        long left = wait_ms - elapsed_ms(&t0);
        if (left > 0) msleep((int)left);
        for (size_t i = 0; i < strlen(text); i++) {
            unsigned char ch = text[i];
            unsigned int code;
            int shift = 0;
            if (ch >= 'a' && ch <= 'z') code = alpha_code(ch);
            else if (ch >= 'A' && ch <= 'Z') { code = alpha_code(ch); shift = 1; }
            else if (ch >= '0' && ch <= '9') code = digit_code(ch);
            else switch (ch) {
                case ' ': code = KEY_SPACE; break;
                case '\n': code = KEY_ENTER; break;
                case '\t': code = KEY_TAB; break;
                case '-': code = KEY_MINUS; break;
                case '_': code = KEY_MINUS; shift = 1; break;
                case '=': code = KEY_EQUAL; break;
                case '+': code = KEY_EQUAL; shift = 1; break;
                case ',': code = KEY_COMMA; break;
                case '<': code = KEY_COMMA; shift = 1; break;
                case '.': code = KEY_DOT; break;
                case '>': code = KEY_DOT; shift = 1; break;
                case '/': code = KEY_SLASH; break;
                case '?': code = KEY_SLASH; shift = 1; break;
                case ';': code = KEY_SEMICOLON; break;
                case ':': code = KEY_SEMICOLON; shift = 1; break;
                case '\'': code = KEY_APOSTROPHE; break;
                case '"': code = KEY_APOSTROPHE; shift = 1; break;
                case '[': code = KEY_LEFTBRACE; break;
                case '{': code = KEY_LEFTBRACE; shift = 1; break;
                case ']': code = KEY_RIGHTBRACE; break;
                case '}': code = KEY_RIGHTBRACE; shift = 1; break;
                case '\\': code = KEY_BACKSLASH; break;
                case '|': code = KEY_BACKSLASH; shift = 1; break;
                case '`': code = KEY_GRAVE; break;
                case '~': code = KEY_GRAVE; shift = 1; break;
                case '!': code = KEY_1; shift = 1; break;
                case '@': code = KEY_2; shift = 1; break;
                case '#': code = KEY_3; shift = 1; break;
                case '$': code = KEY_4; shift = 1; break;
                case '%': code = KEY_5; shift = 1; break;
                case '^': code = KEY_6; shift = 1; break;
                case '&': code = KEY_7; shift = 1; break;
                case '*': code = KEY_8; shift = 1; break;
                case '(': code = KEY_9; shift = 1; break;
                case ')': code = KEY_0; shift = 1; break;
                default: continue;
            }
            if (shift) ev_key(fd, KEY_LEFTSHIFT, 1);
            ev_key(fd, code, 1);
            ev_key(fd, code, 0);
            if (shift) ev_key(fd, KEY_LEFTSHIFT, 0);
            msleep(delay_ms_arg);
        }
    }

    if (hold_ms > 0) sleep(hold_ms / 1000 + (hold_ms % 1000 ? 1 : 0));

    /* Give the compositor a moment to deliver the last events. */
    msleep(20);
    ioctl(fd, UI_DEV_DESTROY);
    close(fd);
    return 0;
}