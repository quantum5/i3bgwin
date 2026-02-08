#define _DEFAULT_SOURCE

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <getopt.h>

char *str_replace(char *orig, char *rep, char *with) {
    char *result, *ins, *tmp;
    int len_rep, len_with, len_front, count;

    if (!orig || !rep) return NULL;
    len_rep = strlen(rep);
    if (len_rep == 0) return NULL;
    if (!with) with = "";
    len_with = strlen(with);

    ins = orig;
    for (count = 0; (tmp = strstr(ins, rep)); ++count) {
        ins = tmp + len_rep;
    }

    tmp = result = malloc(strlen(orig) + (len_with - len_rep) * count + 1);
    if (!result) return NULL;

    while (count--) {
        ins = strstr(orig, rep);
        len_front = ins - orig;
        tmp = strncpy(tmp, orig, len_front) + len_front;
        tmp = strcpy(tmp, with) + len_with;
        orig += len_front + len_rep;
    }
    strcpy(tmp, orig);
    return result;
}

int main(int argc, char *argv[]) {
    Display *display = XOpenDisplay(NULL);
    if (display == NULL) {
        fprintf(stderr, "Cannot open display\n");
        exit(1);
    }

    int screen = DefaultScreen(display);
    int x = 0, y = 0;
    int width = DisplayWidth(display, screen);
    int height = DisplayHeight(display, screen);
    char *cmd_str = NULL;

    // Define long options
    static struct option long_options[] = {
        {"x",       required_argument, 0, 'x'},
        {"y",       required_argument, 0, 'y'},
        {"width",   required_argument, 0, 'w'},
        {"height",  required_argument, 0, 'h'},
        {"command", required_argument, 0, 'c'},
        {0, 0, 0, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "x:y:w:h:c:", long_options, NULL)) != -1) {
        switch (opt) {
            case 'x': x = atoi(optarg); break;
            case 'y': y = atoi(optarg); break;
            case 'w': width = atoi(optarg); break;
            case 'h': height = atoi(optarg); break;
            case 'c': cmd_str = strdup(optarg); break;
            default: exit(EXIT_FAILURE);
        }
    }

    int ignored;
    if (!XShapeQueryExtension(display, &ignored, &ignored)) {
        fprintf(stderr, "No SHAPE extension\n");
        exit(1);
    }

    XVisualInfo vinfo;
    XMatchVisualInfo(display, screen, 32, TrueColor, &vinfo);

    XSetWindowAttributes attrs = {};
    attrs.event_mask = SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask | ExposureMask;
    attrs.colormap = XCreateColormap(display, RootWindow(display, screen), vinfo.visual, AllocNone);
    attrs.border_pixel = 0;
    attrs.background_pixel = 0;
    attrs.override_redirect = True;

    Window window = XCreateWindow(
        display, RootWindow(display, screen), x, y, width, height, 0, vinfo.depth, 
        InputOutput, vinfo.visual,
        CWEventMask | CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect,
        &attrs);

    Atom netWmWindowType = XInternAtom(display, "_NET_WM_WINDOW_TYPE", False);
    Atom netWmWindowTypeDesktop = XInternAtom(display, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    XChangeProperty(display, window, netWmWindowType, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&netWmWindowTypeDesktop, 1);

    XLowerWindow(display, window);

    Region region = XCreateRegion();
    XShapeCombineRegion(display, window, ShapeInput, 0, 0, region, ShapeSet);
    XDestroyRegion(region);

    XMapWindow(display, window);
    XSync(display, False);

    pid_t pid = fork();
    if (pid == 0) {
        char window_id[64];
        sprintf(window_id, "%lu", window);

        if (cmd_str) {
            char *final_cmd = str_replace(cmd_str, "{windowid}", window_id);
            execlp("sh", "sh", "-c", final_cmd, NULL);
            free(final_cmd);
        } else if (optind < argc) {
            int child_argc = argc - optind;
            char **child_argv = calloc(child_argc + 1, sizeof(char *));
            for (int i = 0; i < child_argc; ++i) {
                child_argv[i] = (strcmp(argv[optind + i], "{windowid}") == 0) ? window_id : argv[optind + i];
            }
            execvp(child_argv[0], child_argv);
        } else {
            fprintf(stderr, "No command provided.\n");
            _exit(1);
        }
        perror("Exec failed");
        _exit(1);
    }

    Display *child_display = NULL;
    Window child_window = 0;

    while (1) {
        XEvent event;
        XNextEvent(display, &event);

        if (event.type == MapRequest) {
            XMapWindow(event.xmaprequest.display, event.xmaprequest.window);
            child_display = event.xmaprequest.display;
            child_window = event.xmaprequest.window;
            XMoveResizeWindow(child_display, child_window, 0, 0, width, height);
        } else if (event.type == ConfigureNotify && child_window) {
            XMoveResizeWindow(child_display, child_window, 0, 0, width, height);
        } else if (event.type == Expose) {
            XClearWindow(display, window);
        } else if (event.type == DestroyNotify) {
            break;
        }
    }

    kill(pid, SIGTERM);
    wait(NULL);
    XCloseDisplay(display);
    if (cmd_str) free(cmd_str);
    return 0;
}
