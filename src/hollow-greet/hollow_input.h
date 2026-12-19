#ifndef HOLLOW_INPUT_H
#define HOLLOW_INPUT_H

#include <stddef.h>

typedef enum {
    HOLLOW_KEY_CHAR,
    HOLLOW_KEY_BACKSPACE,
    HOLLOW_KEY_ENTER,
    HOLLOW_KEY_TAB,
    HOLLOW_KEY_OTHER
} hollow_key_type;

typedef struct {
    hollow_key_type type;
    char ch; /* valid when type == HOLLOW_KEY_CHAR */
} hollow_key_event;

typedef struct {
    int fd;
    int shift_down;
} hollow_input;

/* Opens the first evdev device that looks like a keyboard under
 * /dev/input/event*. Requires root or membership in the "input" group. */
int hollow_input_init(hollow_input *in);

/* Blocks until a key is pressed, fills ev. Returns 0 on success, -1 on
 * error (caller should just loop and retry). */
int hollow_input_wait_key(hollow_input *in, hollow_key_event *ev);

void hollow_input_destroy(hollow_input *in);

#endif
