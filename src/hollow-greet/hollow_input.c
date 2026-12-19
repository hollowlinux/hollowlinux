/*
 * hollow_input — minimal evdev keyboard reader. No libinput: the greeter
 * only needs raw keypresses for a password prompt, not pointer/gesture
 * handling, so we talk to the kernel evdev interface directly.
 */

#include "hollow_input.h"
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <linux/input.h>

/* Very small US-qwerty keymap, unshifted + shifted rows. Extend as needed;
 * this is deliberately not a full layout engine. */
static const char keymap_lower[] = {
    [KEY_A]=97,[KEY_B]=98,[KEY_C]=99,[KEY_D]=100,[KEY_E]=101,[KEY_F]=102,
    [KEY_G]=103,[KEY_H]=104,[KEY_I]=105,[KEY_J]=106,[KEY_K]=107,[KEY_L]=108,
    [KEY_M]=109,[KEY_N]=110,[KEY_O]=111,[KEY_P]=112,[KEY_Q]=113,[KEY_R]=114,
    [KEY_S]=115,[KEY_T]=116,[KEY_U]=117,[KEY_V]=118,[KEY_W]=119,[KEY_X]=120,
    [KEY_Y]=121,[KEY_Z]=122,
    [KEY_0]='0',[KEY_1]='1',[KEY_2]='2',[KEY_3]='3',[KEY_4]='4',
    [KEY_5]='5',[KEY_6]='6',[KEY_7]='7',[KEY_8]='8',[KEY_9]='9',
    [KEY_SPACE]=' ',[KEY_MINUS]='-',[KEY_EQUAL]='=',[KEY_DOT]='.',
};

static int looks_like_keyboard(int fd) {
    unsigned long evbits[EV_MAX / (sizeof(unsigned long) * 8) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) < 0) return 0;
    if (!(evbits[EV_KEY / (sizeof(unsigned long)*8)] &
          (1UL << (EV_KEY % (sizeof(unsigned long)*8)))))
        return 0;

    unsigned long keybits[KEY_MAX / (sizeof(unsigned long)*8) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) < 0) return 0;
    /* require KEY_A to be present -- filters out mice/other devices */
    return !!(keybits[KEY_A / (sizeof(unsigned long)*8)] &
              (1UL << (KEY_A % (sizeof(unsigned long)*8))));
}

int hollow_input_init(hollow_input *in) {
    memset(in, 0, sizeof(*in));
    in->fd = -1;

    DIR *d = opendir("/dev/input");
    if (!d) { perror("opendir /dev/input"); return -1; }

    struct dirent *ent;
    char path[280];
    while ((ent = readdir(d))) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        if (looks_like_keyboard(fd)) {
            in->fd = fd;
            break;
        }
        close(fd);
    }
    closedir(d);

    if (in->fd < 0) {
        fprintf(stderr, "hollow_input: no keyboard device found\n");
        return -1;
    }

    /* switch back to blocking now that we've picked the device */
    int flags = fcntl(in->fd, F_GETFL);
    fcntl(in->fd, F_SETFL, flags & ~O_NONBLOCK);

    return 0;
}

int hollow_input_wait_key(hollow_input *in, hollow_key_event *ev) {
    struct input_event ie;
    ssize_t n = read(in->fd, &ie, sizeof(ie));
    if (n != sizeof(ie)) return -1;

    if (ie.type != EV_KEY) return -1;
    if (ie.value == 2) return -1; /* ignore autorepeat for password field */

    if (ie.code == KEY_LEFTSHIFT || ie.code == KEY_RIGHTSHIFT) {
        in->shift_down = ie.value;
        return -1;
    }

    if (ie.value != 1) return -1; /* only handle keydown */

    if (ie.code == KEY_ENTER || ie.code == KEY_KPENTER) {
        ev->type = HOLLOW_KEY_ENTER;
        return 0;
    }
    if (ie.code == KEY_BACKSPACE) {
        ev->type = HOLLOW_KEY_BACKSPACE;
        return 0;
    }
    if (ie.code == KEY_TAB) {
        ev->type = HOLLOW_KEY_TAB;
        return 0;
    }
    if (ie.code < sizeof(keymap_lower) && keymap_lower[ie.code]) {
        char c = keymap_lower[ie.code];
        if (in->shift_down && c >= 'a' && c <= 'z') c -= 32;
        ev->type = HOLLOW_KEY_CHAR;
        ev->ch = c;
        return 0;
    }

    return -1;
}

void hollow_input_destroy(hollow_input *in) {
    if (in->fd >= 0) close(in->fd);
}
