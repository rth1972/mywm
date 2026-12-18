#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/cursorfont.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <poll.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <vector>
#include "config.h"
#include "font.h"
#include "launcher.h"
#include "blocks.h"
#include "menu_ipc.h"

struct Client {
    Window win;
    int tag;
    bool is_floating = false;
    bool is_scratchpad = false;
    bool mapped = false;
    int pending_unmaps = 0;
};

// Global WM State
Display* dpy;
Window root, bar_win;
int screen, sw, sh;
bool bar_visible = true;
volatile std::sig_atomic_t running = 1;
int current_tag = 0;
std::vector<float> tag_mfacts(num_tags, master_fact);
Window scratchpad_win = None;
bool scratchpad_visible = false;
bool scratchpad_pending = false;
std::vector<pid_t> spawned_pids;

int cur_gappx_inner = gappx_inner;
int cur_gappx_outer = gappx_outer;
bool gaps_enabled   = true;

std::vector<Client> clients;
Window focused_win = None;

// Xft, Colors, Cursors & Atoms
XftDraw* xft_draw;
XftColor xft_fg, xft_bg, xft_accent;
unsigned long px_bg, px_accent, px_inact;
Cursor cursor_normal, cursor_move, cursor_resize;
Atom atom_wm_type, atom_wm_type_dialog;
Atom atom_wm_protocols, atom_wm_delete;

#define CLEANMASK(mask) (mask & ~(LockMask | Mod2Mask))

unsigned long allocHexColor(const char* hex) {
    XColor color;
    Colormap cmap = DefaultColormap(dpy, screen);
    XParseColor(dpy, cmap, hex, &color);
    XAllocColor(dpy, cmap, &color);
    return color.pixel;
}

int xerror(Display* dpy, XErrorEvent* ee) {
    if (ee->error_code == BadAccess && ee->request_code == 2) {
        std::cerr << "Error: Another window manager is already running!\n";
        std::exit(1);
    }
    return 0;
}

void stopWM(int) {
    running = 0;
}

Client* findClient(Window w) {
    for (auto& c : clients) {
        if (c.win == w) return &c;
    }
    return nullptr;
}

bool sendEvent(Window w, Atom proto) {
    int n = 0;
    Atom* protocols = nullptr;
    bool exists = false;
    XEvent ev;

    if (XGetWMProtocols(dpy, w, &protocols, &n)) {
        while (!exists && n--) {
            exists = (protocols[n] == proto);
        }
        XFree(protocols);
    }

    if (exists) {
        ev.type = ClientMessage;
        ev.xclient.window = w;
        ev.xclient.message_type = atom_wm_protocols;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = proto;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(dpy, w, False, NoEventMask, &ev);
    }
    return exists;
}

bool shouldFloat(Window w) {
    Window trans = None;
    if (XGetTransientForHint(dpy, w, &trans) && trans != None) return true;

    Atom actual_type;
    int actual_format;
    unsigned long nitems, bytes_after;
    unsigned char* prop = nullptr;
    if (XGetWindowProperty(dpy, w, atom_wm_type, 0, sizeof(Atom), False, XA_ATOM,
                           &actual_type, &actual_format, &nitems, &bytes_after, &prop) == Success && prop) {
        Atom type = *(Atom*)prop;
        XFree(prop);
        if (type == atom_wm_type_dialog) return true;
    }

    XSizeHints hints;
    long supplied;
    if (XGetWMNormalHints(dpy, w, &hints, &supplied)) {
        if ((hints.flags & PMinSize) && (hints.flags & PMaxSize) &&
            hints.min_width == hints.max_width && hints.min_height == hints.max_height) {
            return true;
        }
    }
    return false;
}

void applyRules(Window w, int& target_tag, bool& floating, bool& switch_view, bool& is_scratchpad) {
    XClassHint ch = { nullptr, nullptr };
    XGetClassHint(dpy, w, &ch);

    char* wm_name = nullptr;
    XFetchName(dpy, w, &wm_name);

    is_scratchpad =
        (ch.res_class && std::strcmp(ch.res_class, scratchpad_class) == 0) ||
        (ch.res_name && std::strcmp(ch.res_name, scratchpad_class) == 0);

    for (int i = 0; i < num_rules; ++i) {
        bool class_ok = !rules[i].class_name ||
                        (ch.res_class && std::strstr(ch.res_class, rules[i].class_name)) ||
                        (ch.res_name  && std::strstr(ch.res_name,  rules[i].class_name));
        bool title_ok = !rules[i].title ||
                        (wm_name && std::strstr(wm_name, rules[i].title));

        if (class_ok && title_ok) {
            if (rules[i].tag >= 0 && rules[i].tag < num_tags) target_tag = rules[i].tag;
            if (rules[i].is_floating) floating = true;
            if (rules[i].switch_to_tag) switch_view = true;
            break;
        }
    }

    if (ch.res_class) XFree(ch.res_class);
    if (ch.res_name)  XFree(ch.res_name);
    if (wm_name)      XFree(wm_name);
}

void focusClient(Window w) {
    focused_win = w;
    for (auto& c : clients) {
        if ((c.is_scratchpad && scratchpad_visible) || c.tag == current_tag) {
            XSetWindowBorder(dpy, c.win, (c.win == focused_win) ? px_accent : px_inact);
        }
    }
    if (w != None) {
        XSetInputFocus(dpy, w, RevertToPointerRoot, CurrentTime);
        XRaiseWindow(dpy, w);
    } else {
        XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
    }
}

void tile() {
    std::vector<Client*> tiled;
    std::vector<Client*> visible;

    for (auto& c : clients) {
        bool is_visible = c.is_scratchpad ? scratchpad_visible : c.tag == current_tag;
        if (is_visible) {
            if (!c.mapped) {
                XMapWindow(dpy, c.win);
                c.mapped = true;
            }
            visible.push_back(&c);
            if (!c.is_floating) tiled.push_back(&c);
        } else {
            if (c.mapped) {
                XUnmapWindow(dpy, c.win);
                c.mapped = false;
                ++c.pending_unmaps;
            }
        }
    }

    int n = tiled.size();
    int ig = gaps_enabled ? cur_gappx_inner : 0;
    int og = gaps_enabled ? cur_gappx_outer : 0;
    if (smart_gaps && n == 1) og = 0;

    int top_offset = bar_visible ? (bar_height + bar_pad_y) : 0;
    int usable_w = sw - 2 * og;
    int usable_h = sh - top_offset - 2 * og;

    if (n == 1) {
        XMoveResizeWindow(dpy, tiled[0]->win,
                          og,
                          top_offset + og,
                          std::max(1, usable_w - 2 * border_width),
                          std::max(1, usable_h - 2 * border_width));
    } else if (n > 1) {
        int master_w = static_cast<int>((usable_w - ig) * tag_mfacts[current_tag]);
        int stack_w  = usable_w - master_w - ig;
        int stack_n  = n - 1;
        int stack_h  = (usable_h - ig * (stack_n - 1)) / stack_n;

        XMoveResizeWindow(dpy, tiled[0]->win,
                          og,
                          top_offset + og,
                          std::max(1, master_w - 2 * border_width),
                          std::max(1, usable_h - 2 * border_width));

        for (int i = 1; i < n; ++i) {
            int y = top_offset + og + (i - 1) * (stack_h + ig);
            int h = (i == n - 1)
                        ? (top_offset + og + usable_h - y)
                        : stack_h;
            XMoveResizeWindow(dpy, tiled[i]->win,
                              og + master_w + ig,
                              y,
                              std::max(1, stack_w - 2 * border_width),
                              std::max(1, h - 2 * border_width));
        }
    }

    for (auto* c : visible) {
        if (c->is_floating) XRaiseWindow(dpy, c->win);
    }

    if (visible.empty()) {
        focusClient(None);
    } else if (focused_win == None || std::none_of(visible.begin(), visible.end(), [](Client* c) { return c->win == focused_win; })) {
        focusClient(visible[0]->win);
    } else {
        focusClient(focused_win);
    }
}

void manage(Window w) {
    if (w == bar_win) return;
    if (findClient(w)) {
        tile();
        return;
    }

    XWindowAttributes attr;
    if (!XGetWindowAttributes(dpy, w, &attr) || attr.override_redirect ||
        attr.c_class == InputOnly) {
        return;
    }

    XSetWindowBorderWidth(dpy, w, border_width);
    XSelectInput(dpy, w, EnterWindowMask);

    int target_tag = current_tag;
    bool floating = shouldFloat(w);
    bool switch_view = false;
    bool is_scratchpad = false;
    applyRules(w, target_tag, floating, switch_view, is_scratchpad);

    if (is_scratchpad) {
        floating = true;
        target_tag = current_tag;
        scratchpad_win = w;
        scratchpad_visible = scratchpad_pending;
        scratchpad_pending = false;
    }
    if (switch_view) current_tag = target_tag;

    if (floating) {
        int cx = std::max(0, (sw - attr.width) / 2);
        int cy = std::max(bar_visible ? (bar_height + bar_pad_y) : 0,
                          (sh - attr.height) / 2);
        XMoveWindow(dpy, w, cx, cy);
    }

    clients.push_back({w, target_tag, floating, is_scratchpad,
                       attr.map_state != IsUnmapped, 0});
    focused_win = w;
    tile();
}

void unmanage(Window w) {
    clients.erase(std::remove_if(clients.begin(), clients.end(),
                                 [w](const Client& c) { return c.win == w; }),
                  clients.end());
    if (w == scratchpad_win) {
        scratchpad_win = None;
        scratchpad_visible = false;
        scratchpad_pending = false;
    }
    if (focused_win == w) focused_win = None;
    tile();
}

void sendConfigureNotify(Window w) {
    XWindowAttributes attr;
    if (!XGetWindowAttributes(dpy, w, &attr)) return;

    int x = attr.x;
    int y = attr.y;
    Window child;
    XTranslateCoordinates(dpy, w, root, 0, 0, &x, &y, &child);

    XEvent ev{};
    ev.xconfigure.type = ConfigureNotify;
    ev.xconfigure.display = dpy;
    ev.xconfigure.event = w;
    ev.xconfigure.window = w;
    ev.xconfigure.x = x;
    ev.xconfigure.y = y;
    ev.xconfigure.width = attr.width;
    ev.xconfigure.height = attr.height;
    ev.xconfigure.border_width = attr.border_width;
    ev.xconfigure.above = None;
    ev.xconfigure.override_redirect = False;
    XSendEvent(dpy, w, False, StructureNotifyMask, &ev);
}

void scanExistingWindows() {
    Window root_return, parent_return;
    Window* children = nullptr;
    unsigned int count = 0;
    if (!XQueryTree(dpy, root, &root_return, &parent_return, &children, &count)) return;

    for (unsigned int i = 0; i < count; ++i) {
        XWindowAttributes attr;
        if (XGetWindowAttributes(dpy, children[i], &attr) &&
            attr.map_state == IsViewable) {
            manage(children[i]);
        }
    }
    if (children) XFree(children);
}

void spawn(const Arg* arg) {
    if (!arg || !arg->cmd) return;
    pid_t pid = fork();
    if (pid == 0) {
        if (dpy) close(ConnectionNumber(dpy));
        setsid();
        execl("/bin/sh", "sh", "-c", arg->cmd, (char*)nullptr);
        _exit(1);
    }
    if (pid > 0) spawned_pids.push_back(pid);
}

void reapSpawnedChildren() {
    spawned_pids.erase(
        std::remove_if(spawned_pids.begin(), spawned_pids.end(), [](pid_t pid) {
            int status = 0;
            pid_t result = waitpid(pid, &status, WNOHANG);
            if (result == pid) return true;
            if (result < 0 && errno != EINTR) {
                std::perror("mywm: wait for spawned command");
                return true;
            }
            return false;
        }),
        spawned_pids.end());
}

void viewTag(const Arg* arg) {
    if (arg && arg->i >= 0 && arg->i < num_tags) {
        current_tag = arg->i;
        tile();
    }
}

void tagClient(const Arg* arg) {
    if (!arg || focused_win == None) return;
    if (Client* c = findClient(focused_win)) {
        c->tag = arg->i;
        tile();
    }
}

void focusStack(const Arg* arg) {
    std::vector<Window> visible;
    for (auto& c : clients) {
        if ((c.is_scratchpad && scratchpad_visible) || c.tag == current_tag) {
            visible.push_back(c.win);
        }
    }
    if (visible.size() < 2) return;

    auto it = std::find(visible.begin(), visible.end(), focused_win);
    int idx = (it == visible.end()) ? 0 : std::distance(visible.begin(), it);
    idx = (idx + arg->i + visible.size()) % visible.size();
    focusClient(visible[idx]);
}

void setMasterFact(const Arg* arg) {
    if (!arg) return;
    tag_mfacts[current_tag] = std::clamp(tag_mfacts[current_tag] + arg->f, 0.05f, 0.95f);
    tile();
}

void changeGaps(const Arg* arg) {
    if (!arg) return;
    gaps_enabled = true;
    cur_gappx_inner = std::max(0, cur_gappx_inner + arg->i);
    cur_gappx_outer = std::max(0, cur_gappx_outer + arg->i);
    tile();
}

void toggleGaps(const Arg* arg) {
    gaps_enabled = !gaps_enabled;
    tile();
}

void zoom(const Arg* arg) {
    if (focused_win == None) return;
    std::vector<int> tiled_indices;
    for (int i = 0; i < static_cast<int>(clients.size()); ++i) {
        if (clients[i].tag == current_tag && !clients[i].is_floating) {
            tiled_indices.push_back(i);
        }
    }
    if (tiled_indices.size() < 2) return;

    int master_idx = tiled_indices[0];
    int target_idx = -1;

    if (clients[master_idx].win == focused_win) {
        target_idx = tiled_indices[1];
    } else {
        for (int idx : tiled_indices) {
            if (clients[idx].win == focused_win) {
                target_idx = idx;
                break;
            }
        }
    }

    if (target_idx != -1) {
        Client moved = clients[target_idx];
        clients.erase(clients.begin() + target_idx);
        clients.insert(clients.begin() + master_idx, moved);
        focused_win = moved.win;
        tile();
    }
}

void killClient(const Arg* arg) {
    if (focused_win == None) return;
    // Try graceful WM_DELETE_WINDOW first; force kill only if unsupported
    if (!sendEvent(focused_win, atom_wm_delete)) {
        XGrabServer(dpy);
        XSetCloseDownMode(dpy, DestroyAll);
        XKillClient(dpy, focused_win);
        XSync(dpy, False);
        XUngrabServer(dpy);
    }
}

void toggleBar(const Arg* arg) {
    bar_visible = !bar_visible;
    if (bar_visible) XMapRaised(dpy, bar_win);
    else XUnmapWindow(dpy, bar_win);
    tile();
}

void toggleFloating(const Arg* arg) {
    if (focused_win == None) return;
    if (Client* c = findClient(focused_win)) {
        c->is_floating = !c->is_floating;
        tile();
    }
}

void toggleScratchpad(const Arg* arg) {
    if (scratchpad_win == None) {
        if (scratchpad_pending) return;
        Arg scratchpad_arg{scratchpad_cmd, 0, 0.0f};
        scratchpad_pending = true;
        spawn(&scratchpad_arg);
        return;
    }

    Client* c = findClient(scratchpad_win);
    if (!c) {
        scratchpad_win = None;
        scratchpad_visible = false;
        scratchpad_pending = false;
        return;
    }

    scratchpad_visible = !scratchpad_visible;
    if (scratchpad_visible) {
        c->tag = current_tag;
        focused_win = c->win;
    }
    tile();
}

void quitWM(const Arg* arg) {
    running = 0;
}

void handleMouseDrag(XButtonEvent& btn) {
    Window w = btn.subwindow;
    if (w == None || w == bar_win) return;

    Client* c = findClient(w);
    if (!c) return;

    focusClient(w);
    if (!c->is_floating) {
        c->is_floating = true;
        tile();
    }

    XWindowAttributes attr;
    if (!XGetWindowAttributes(dpy, w, &attr)) return;

    bool is_move = (btn.button == Button1);
    Cursor active_cursor = is_move ? cursor_move : cursor_resize;

    if (XGrabPointer(dpy, root, False, PointerMotionMask | ButtonReleaseMask,
                     GrabModeAsync, GrabModeAsync, None, active_cursor, CurrentTime) != GrabSuccess) {
        return;
    }

    XEvent ev;
    while (true) {
        XMaskEvent(dpy, PointerMotionMask | ButtonReleaseMask | ExposureMask, &ev);
        if (ev.type == MotionNotify) {
            int dx = ev.xmotion.x_root - btn.x_root;
            int dy = ev.xmotion.y_root - btn.y_root;
            if (is_move) {
                XMoveWindow(dpy, w, attr.x + dx, attr.y + dy);
            } else {
                XResizeWindow(dpy, w, std::max(50, attr.width + dx), std::max(50, attr.height + dy));
            }
        } else if (ev.type == ButtonRelease) {
            break;
        }
    }

    XUngrabPointer(dpy, CurrentTime);
}

int getTagWidth(int i) {
    return getTextWidth(tags[i]) + 24;
}

void drawBar() {
    if (!bar_visible) return;

    int bar_w = sw - 2 * bar_pad_x;
    XSetForeground(dpy, DefaultGC(dpy, screen), px_bg);
    XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), 0, 0, bar_w, bar_height);

    int x = 0;
    int text_y = (bar_height + getFontAscent() - getFontDescent()) / 2;

    // 1. Draw Clickable Icon Tags (with occupied indicator)
    for (int i = 0; i < num_tags; ++i) {
        int w = getTagWidth(i);
        bool has_windows = std::any_of(clients.begin(), clients.end(),
                                       [i](const Client& c) { return c.tag == i; });

        if (i == current_tag) {
            XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
            XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x, 0, w, bar_height);
            drawText(&xft_bg, x + 12, text_y, tags[i]);
        } else {
            drawText(&xft_fg, x + 12, text_y, tags[i]);
            if (has_windows) {
                XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
                XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x + 6, bar_height - 3, w - 12, 3);
            }
        }
        x += w;
    }

    // 2. Draw Right-Aligned Clickable Status Blocks
    std::string status = getStatusText();
    int status_w = getTextWidth(status);
    int right_edge = bar_w - 12;
    drawText(&xft_fg, right_edge - status_w, text_y, status);
    updateBlockBounds(right_edge, getTextWidth);

    XFlush(dpy);
}

void refreshBlocks(const Arg* arg) {
    requestBlockUpdates(true);
    drawBar();
}

void handleBarClick(int click_x, unsigned int button) {
    if (button == Button1) {
        int x = 0;
        for (int i = 0; i < num_tags; ++i) {
            int w = getTagWidth(i);
            if (click_x >= x && click_x < x + w) {
                Arg a{nullptr, i, 0.0f};
                viewTag(&a);
                drawBar();
                return;
            }
            x += w;
        }
    }

    if (handleBlockClick(click_x, button)) {
        drawBar();
    }
}

void grabInput() {
    unsigned int modifiers[4] = { 0, LockMask, Mod2Mask, LockMask | Mod2Mask };
    for (const auto& k : keys) {
        KeyCode code = XKeysymToKeycode(dpy, k.keysym);
        if (code) {
            for (unsigned int mod : modifiers) {
                XGrabKey(dpy, code, k.mod | mod, root, True, GrabModeAsync, GrabModeAsync);
            }
        }
    }

    for (unsigned int mod : modifiers) {
        XGrabButton(dpy, Button1, MODKEY | mod, root, True, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None);
        XGrabButton(dpy, Button3, MODKEY | mod, root, True, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None);
    }
}

int main() {
    dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        std::cerr << "mywm: cannot open X display\n";
        return 1;
    }
    XSetErrorHandler(xerror);
    std::signal(SIGINT, stopWM);
    std::signal(SIGTERM, stopWM);

    screen = DefaultScreen(dpy);
    root = RootWindow(dpy, screen);
    sw = DisplayWidth(dpy, screen);
    sh = DisplayHeight(dpy, screen);

    XSelectInput(dpy, root, SubstructureRedirectMask | SubstructureNotifyMask |
                              StructureNotifyMask | ButtonPressMask);
    XSync(dpy, False);

    cursor_normal = XCreateFontCursor(dpy, XC_left_ptr);
    cursor_move   = XCreateFontCursor(dpy, XC_fleur);
    cursor_resize = XCreateFontCursor(dpy, XC_sizing);
    XDefineCursor(dpy, root, cursor_normal);

    atom_wm_type        = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    atom_wm_type_dialog = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
    atom_wm_protocols   = XInternAtom(dpy, "WM_PROTOCOLS", False);
    atom_wm_delete      = XInternAtom(dpy, "WM_DELETE_WINDOW", False);

    px_bg = allocHexColor(col_bg);
    px_accent = allocHexColor(col_accent);
    px_inact = allocHexColor(col_inact);

    Colormap cmap = DefaultColormap(dpy, screen);
    Visual* vis = DefaultVisual(dpy, screen);
    XftColorAllocName(dpy, vis, cmap, col_fg, &xft_fg);
    XftColorAllocName(dpy, vis, cmap, col_bg, &xft_bg);
    XftColorAllocName(dpy, vis, cmap, col_accent, &xft_accent);
    initFonts();

    XSetWindowAttributes attrs;
    attrs.override_redirect = True;
    attrs.background_pixel = px_bg;
    attrs.event_mask = ExposureMask | ButtonPressMask;

    int bar_w = sw - 2 * bar_pad_x;
    bar_win = XCreateWindow(dpy, root, bar_pad_x, bar_pad_y, bar_w, bar_height, 0, CopyFromParent, InputOutput, CopyFromParent,
                            CWOverrideRedirect | CWBackPixel | CWEventMask, &attrs);
    XMapRaised(dpy, bar_win);
    xft_draw = XftDrawCreate(dpy, bar_win, vis, cmap);

    scanExistingWindows();
    grabInput();
    initBlockSignals();
    initMenuSocket();
    requestBlockUpdates(true);
    drawBar();

    int x_fd = ConnectionNumber(dpy);
    struct pollfd pfd = { x_fd, POLLIN, 0 };
    int exit_status = 0;

    while (running) {
        pollMenuSocket();
        reapSpawnedChildren();
        requestBlockUpdates();

        std::vector<pollfd> poll_fds{pfd};
        for (const auto& state : block_states) {
            if (state.fd >= 0) poll_fds.push_back({state.fd, POLLIN, 0});
        }

        int ret = poll(poll_fds.data(), poll_fds.size(), 500);
        if (ret < 0) {
            if (errno == EINTR) continue;
            std::perror("mywm: poll");
            exit_status = 1;
            break;
        }

        if (processBlockCommands()) drawBar();

        while (XPending(dpy) > 0) {
            XEvent ev;
            XNextEvent(dpy, &ev);

            if (ev.type == Expose && ev.xexpose.window == bar_win) {
                drawBar();
            } else if (ev.type == ButtonPress) {
                if (ev.xbutton.window == bar_win) {
                    handleBarClick(ev.xbutton.x, ev.xbutton.button);
                } else if (CLEANMASK(ev.xbutton.state) == MODKEY) {
                    handleMouseDrag(ev.xbutton);
                }
            } else if (ev.type == KeyPress) {
                KeySym keysym = XLookupKeysym(&ev.xkey, 0);
                for (const auto& k : keys) {
                    if (keysym == k.keysym && CLEANMASK(k.mod) == CLEANMASK(ev.xkey.state) && k.func) {
                        k.func(&k.arg);
                        drawBar();
                    }
                }
            } else if (ev.type == MapRequest) {
                manage(ev.xmaprequest.window);
                drawBar();
            } else if (ev.type == ConfigureRequest) {
                XConfigureRequestEvent& request = ev.xconfigurerequest;
                Client* c = findClient(request.window);
                if (!c || c->is_floating) {
                    XWindowChanges changes{};
                    changes.x = request.x;
                    changes.y = request.y;
                    changes.width = request.width;
                    changes.height = request.height;
                    changes.border_width = request.border_width;
                    changes.sibling = request.above;
                    changes.stack_mode = request.detail;
                    XConfigureWindow(dpy, request.window, request.value_mask, &changes);
                } else {
                    sendConfigureNotify(request.window);
                }
            } else if (ev.type == ConfigureNotify &&
                       ev.xconfigure.window == root) {
                sw = ev.xconfigure.width;
                sh = ev.xconfigure.height;
                XMoveResizeWindow(dpy, bar_win, bar_pad_x, bar_pad_y,
                                  std::max(1, sw - 2 * bar_pad_x), bar_height);
                tile();
                drawBar();
            } else if (ev.type == UnmapNotify) {
                Window w = ev.xunmap.window;
                if (Client* c = findClient(w)) {
                    if (c->pending_unmaps > 0) {
                        --c->pending_unmaps;
                    } else {
                        c->mapped = false;
                        unmanage(w);
                        drawBar();
                    }
                }
            } else if (ev.type == DestroyNotify) {
                Window w = ev.xdestroywindow.window;
                if (findClient(w)) {
                    unmanage(w);
                    drawBar();
                }
            } else if (ev.type == EnterNotify) {
                focusClient(ev.xcrossing.window);
            }
        }
    }
    closeMenuSocket();
    if (xft_draw) XftDrawDestroy(xft_draw);
    for (XftFont* font : xft_fonts) XftFontClose(dpy, font);
    XftColorFree(dpy, vis, cmap, &xft_fg);
    XftColorFree(dpy, vis, cmap, &xft_bg);
    XftColorFree(dpy, vis, cmap, &xft_accent);
    XCloseDisplay(dpy);
    return exit_status;
}
