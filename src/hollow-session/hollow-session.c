/* hollow-session -- exec target of hollow-greet */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/time.h>

#define XORG_READY_TIMEOUT_SEC 15

static pid_t xorg_pid = -1;

static void cleanup_xorg(void) {
    if (xorg_pid > 0) {
        kill(xorg_pid, SIGTERM);
        waitpid(xorg_pid, NULL, 0);
        xorg_pid = -1;
    }
}

/* uses -displayfd, not a fixed sleep */
static int start_xorg(int *display_num) {
    int pipefd[2];
    if (pipe(pipefd) != 0) { perror("hollow-session: pipe"); return -1; }

    pid_t pid = fork();
    if (pid < 0) { perror("hollow-session: fork (xorg)"); return -1; }

    if (pid == 0) {
        close(pipefd[0]);
        char fdstr[16];
        snprintf(fdstr, sizeof(fdstr), "%d", pipefd[1]);
        char *const argv[] = { "/usr/bin/Xorg", "-displayfd", fdstr, "-nolisten", "tcp", NULL };
        execv(argv[0], argv);
        perror("hollow-session: execv Xorg");
        _exit(1);
    }

    close(pipefd[1]);
    xorg_pid = pid;

    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(pipefd[0], &rfds);
    struct timeval tv = { .tv_sec = XORG_READY_TIMEOUT_SEC, .tv_usec = 0 };

    int sel = select(pipefd[0] + 1, &rfds, NULL, NULL, &tv);
    if (sel <= 0) {
        fprintf(stderr, "hollow-session: Xorg did not become ready in time\n");
        close(pipefd[0]);
        cleanup_xorg();
        return -1;
    }

    char buf[16] = {0};
    ssize_t n = read(pipefd[0], buf, sizeof(buf) - 1);
    close(pipefd[0]);
    if (n <= 0) {
        fprintf(stderr, "hollow-session: failed to read display number from Xorg\n");
        cleanup_xorg();
        return -1;
    }

    *display_num = atoi(buf);
    return 0;
}

/* session choices (argv[1], set by hollow-greet):
 *   "hde"      hollow desktop on wayland (labwc + xfce4-session)  [default]
 *   "hde-x11"  hollow desktop on X11 (compat, not recommended)
 *   "xf"       vanilla xfce on X11 (no hollow extras) */
int main(int argc, char **argv) {
    const char *choice = "hde";
    if (argc > 1) {
        if (strcmp(argv[1], "xf") == 0)           choice = "xf";
        else if (strcmp(argv[1], "hde-x11") == 0) choice = "hde-x11";
    }

    extern char **environ;

    /* hollow-extras PATH for both hde variants, vanilla xfce skips it */
    setenv("PATH", strcmp(choice, "xf") == 0 ? "/usr/bin:/bin" : "/usr/local/bin:/usr/bin:/bin", 1);

    /* hde identifies as hde, not xfce. "XFCE" stays second in the list only so
     * OnlyShowIn=XFCE autostart entries and portal configs still match. */
    if (strcmp(choice, "xf") != 0) {
        setenv("XDG_CURRENT_DESKTOP", "hde:XFCE", 1);
        setenv("XDG_SESSION_DESKTOP", "hde", 1);
    }

    if (strcmp(choice, "hde") == 0) {
        /* wayland: no Xorg. startxfce4 --wayland picks labwc, wraps itself in
         * dbus-run-session and sets the wayland env (GDK_BACKEND etc.) */
        setenv("XDG_SESSION_TYPE", "wayland", 1);

        char *const argvw[] = { "/usr/bin/startxfce4", "--wayland", NULL };
        execve(argvw[0], argvw, environ);
        perror("hollow-session: execve startxfce4 --wayland");
        return 1;
    }

    int display_num;
    if (start_xorg(&display_num) < 0) {
        return 1;
    }

    char display_str[16];
    snprintf(display_str, sizeof(display_str), ":%d", display_num);
    setenv("DISPLAY", display_str, 1);

    pid_t session_pid = fork();
    if (session_pid < 0) {
        perror("hollow-session: fork (session)");
        cleanup_xorg();
        return 1;
    }

    if (session_pid == 0) {
        char *const argv2[] = { "/usr/bin/dbus-run-session", "--", "/usr/bin/xfce4-session", NULL };
        execve(argv2[0], argv2, environ);
        perror("hollow-session: execve dbus-run-session");
        _exit(1);
    }

    waitpid(session_pid, NULL, 0);
    cleanup_xorg();
    return 0;
}
