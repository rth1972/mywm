#pragma once
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xft/Xft.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>
#include "config.h"
#include "font.h"

namespace fs = std::filesystem;

extern Display* dpy;
extern Window root, bar_win;
extern int screen, sw;
extern bool bar_visible;
extern XftDraw* xft_draw;
extern XftColor xft_fg, xft_bg;
extern unsigned long px_bg, px_accent;

inline std::vector<std::string> getPathCommands() {
    std::set<std::string> unique_cmds;
    const char* path_env = std::getenv("PATH");
    if (!path_env) return {};

    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        std::error_code ec;
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.is_regular_file(ec) || entry.is_symlink(ec)) {
                std::string p = entry.path().string();
                if (access(p.c_str(), X_OK) == 0) {
                    unique_cmds.insert(entry.path().filename().string());
                }
            }
        }
    }
    return std::vector<std::string>(unique_cmds.begin(), unique_cmds.end());
}

inline void drawLauncher(const std::string& input, const std::vector<std::string>& matches, int selected_idx) {
    XSetForeground(dpy, DefaultGC(dpy, screen), px_bg);
    XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), 0, 0, sw, bar_height);

    int text_y = (bar_height + getFontAscent() - getFontDescent()) / 2;
    int x = 0;

    std::string prompt = "Howdy:";
    int prompt_w = getTextWidth(prompt) + 20;
    XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
    XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x, 0, prompt_w, bar_height);
    drawText(&xft_bg, x + 10, text_y, prompt);
    x += prompt_w;

    std::string display_input = input + "_";
    int input_w = std::max(160, getTextWidth(display_input) + 24);
    drawText(&xft_fg, x + 10, text_y, display_input);
    x += input_w;

    for (int i = selected_idx; i < static_cast<int>(matches.size()); ++i) {
        int item_w = getTextWidth(matches[i]) + 20;
        if (x + item_w > sw) break;

        if (i == selected_idx) {
            XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
            XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x, 0, item_w, bar_height);
            drawText(i == selected_idx ? &xft_bg : &xft_fg, x + 10, text_y, matches[i]);
        } else {
            drawText(i == selected_idx ? &xft_bg : &xft_fg, x + 10, text_y, matches[i]);
        }
        x += item_w;
    }

    XFlush(dpy);
}


inline std::string showMenu(const std::string& prompt, const std::vector<std::string>& items) {
    bool was_hidden = !bar_visible;
    XMapRaised(dpy, bar_win);
    XSync(dpy, False);

    // Retry keyboard grab up to 500ms (same as upstream dmenu)
    bool grabbed = false;
    for (int i = 0; i < 50; ++i) {
        if (XGrabKeyboard(dpy, root, True, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess) {
            grabbed = true;
            break;
        }
        usleep(10000); // 10ms
    }

    if (!grabbed) {
        if (was_hidden) XUnmapWindow(dpy, bar_win);
        return "";
    }

    std::string input;
    int selected = 0;

    auto filterMatches = [&]() {
        std::vector<std::string> res;
        std::string lower_in = input;
        std::transform(lower_in.begin(), lower_in.end(), lower_in.begin(), ::tolower);

        for (const auto& item : items) {
            std::string lower_item = item;
            std::transform(lower_item.begin(), lower_item.end(), lower_item.begin(), ::tolower);
            if (lower_item.rfind(lower_in, 0) == 0) res.push_back(item);
        }
        if (!lower_in.empty()) {
            for (const auto& item : items) {
                std::string lower_item = item;
                std::transform(lower_item.begin(), lower_item.end(), lower_item.begin(), ::tolower);
                if (lower_item.rfind(lower_in, 0) != 0 && lower_item.find(lower_in) != std::string::npos) {
                    res.push_back(item);
                }
            }
        }
        return res;
    };

    std::vector<std::string> matches = filterMatches();
    // Temporarily override prompt in drawLauncher or draw inline:
    auto drawCustom = [&]() {
        int bar_w = sw - 2 * bar_pad_x;
        XSetForeground(dpy, DefaultGC(dpy, screen), px_bg);
        XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), 0, 0, bar_w, bar_height);

        int text_y = (bar_height + getFontAscent() - getFontDescent()) / 2;
        int x = 0;

        int prompt_w = getTextWidth(prompt) + 20;
        XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
        XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x, 0, prompt_w, bar_height);
        drawText(&xft_bg, x + 10, text_y, prompt);
        x += prompt_w;

        std::string disp = input + "_";
        int input_w = std::max(120, getTextWidth(disp) + 20);
        drawText(&xft_fg, x + 10, text_y, disp);
        x += input_w;

        // Determine start index so selected item stays visible while showing preceding items
        int start = 0;
        // First pass: measure total width from start=0 to find where selected would land
        int test_x = x;
        for (int i = 0; i < static_cast<int>(matches.size()); ++i) {
            int item_w = getTextWidth(matches[i]) + 20;
            if (i == selected) {
                if (test_x + item_w > bar_w) {
                    // Selected doesn't fit from start=0; back up start so selected is at right edge
                    int excess = test_x + item_w - bar_w;
                    // Move start forward until we reclaim enough space
                    int reclaim = 0;
                    for (int j = 0; j <= selected; ++j) {
                        int w = getTextWidth(matches[j]) + 20;
                        if (reclaim + w > excess) { start = j; break; }
                        reclaim += w;
                    }
                }
                break;
            }
            test_x += item_w;
        }

        for (int i = start; i < static_cast<int>(matches.size()); ++i) {
            int item_w = getTextWidth(matches[i]) + 20;
            if (x + item_w > bar_w) break;

            if (i == selected) {
                XSetForeground(dpy, DefaultGC(dpy, screen), px_accent);
                XFillRectangle(dpy, bar_win, DefaultGC(dpy, screen), x, 0, item_w, bar_height);
                drawText(&xft_bg, x + 10, text_y, matches[i]);
            } else {
                drawText(&xft_fg, x + 10, text_y, matches[i]);
            }
            x += item_w;
        }
        XFlush(dpy);
    };

    drawCustom();
    std::string chosen;

    XEvent ev;
    while (true) {
        XNextEvent(dpy, &ev);
        if (ev.type == Expose && ev.xexpose.window == bar_win) {
            drawCustom();
        } else if (ev.type == KeyPress) {
            char buf[32];
            KeySym keysym;
            int len = XLookupString(&ev.xkey, buf, sizeof(buf) - 1, &keysym, nullptr);

            if (keysym == XK_Escape || (keysym == XK_c && (ev.xkey.state & ControlMask))) {
                break;
            } else if (keysym == XK_Return || keysym == XK_KP_Enter) {
                if (!matches.empty()) chosen = matches[selected];
                break;
            } else if (keysym == XK_BackSpace) {
                if (!input.empty()) {
                    input.pop_back();
                    selected = 0;
                    matches = filterMatches();
                }
            } else if (keysym == XK_Tab || keysym == XK_Right || (keysym == XK_n && (ev.xkey.state & ControlMask))) {
                if (!matches.empty()) selected = (selected + 1) % matches.size();
            } else if (keysym == XK_ISO_Left_Tab || keysym == XK_Left || (keysym == XK_p && (ev.xkey.state & ControlMask))) {
                if (!matches.empty()) selected = (selected - 1 + matches.size()) % matches.size();
            } else if (len > 0 && static_cast<unsigned char>(buf[0]) >= 32) {
                buf[len] = '\0';
                input += buf;
                selected = 0;
                matches = filterMatches();
            }
            drawCustom();
        }
    }

    XUngrabKeyboard(dpy, CurrentTime);
    if (was_hidden) XUnmapWindow(dpy, bar_win);
    return chosen;
}

inline void openLauncher(const Arg* arg) {
    if (use_rofi) {
        Arg rofi_arg{"rofi -show drun", 0, 0.0f};
        spawn(&rofi_arg);
        return;
    }
    bool was_hidden = !bar_visible;
    if (was_hidden) XMapRaised(dpy, bar_win);

    if (XGrabKeyboard(dpy, root, True, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) {
        if (was_hidden) XUnmapWindow(dpy, bar_win);
        return;
    }

    std::vector<std::string> all_cmds = getPathCommands();
    std::string input;
    int selected = 0;

    auto filterMatches = [&]() {
        std::vector<std::string> res;
        for (const auto& cmd : all_cmds) {
            if (cmd.rfind(input, 0) == 0) res.push_back(cmd);
        }
        if (!input.empty()) {
            for (const auto& cmd : all_cmds) {
                if (cmd.rfind(input, 0) != 0 && cmd.find(input) != std::string::npos) {
                    res.push_back(cmd);
                }
            }
        }
        return res;
    };

    std::vector<std::string> matches = filterMatches();
    drawLauncher(input, matches, selected);

    XEvent ev;
    while (true) {
        XNextEvent(dpy, &ev);
        if (ev.type == Expose && ev.xexpose.window == bar_win) {
            drawLauncher(input, matches, selected);
        } else if (ev.type == KeyPress) {
            char buf[32];
            KeySym keysym;
            int len = XLookupString(&ev.xkey, buf, sizeof(buf) - 1, &keysym, nullptr);

            if (keysym == XK_Escape || (keysym == XK_c && (ev.xkey.state & ControlMask))) {
                break;
            } else if (keysym == XK_Return || keysym == XK_KP_Enter) {
                std::string cmd_to_run = (!(ev.xkey.state & ShiftMask) && !matches.empty())
                                             ? matches[selected]
                                             : input;
                if (!cmd_to_run.empty()) {
                    Arg run_arg{cmd_to_run.c_str(), 0};
                    spawn(&run_arg);
                }
                break;
            } else if (keysym == XK_BackSpace) {
                if (!input.empty()) {
                    input.pop_back();
                    selected = 0;
                    matches = filterMatches();
                }
            } else if (keysym == XK_Tab || keysym == XK_Right || (keysym == XK_n && (ev.xkey.state & ControlMask))) {
                if (!matches.empty()) selected = (selected + 1) % matches.size();
            } else if (keysym == XK_ISO_Left_Tab || keysym == XK_Left || (keysym == XK_p && (ev.xkey.state & ControlMask))) {
                if (!matches.empty()) selected = (selected - 1 + matches.size()) % matches.size();
            } else if (len > 0 && static_cast<unsigned char>(buf[0]) >= 32) {
                buf[len] = '\0';
                input += buf;
                selected = 0;
                matches = filterMatches();
            }

            drawLauncher(input, matches, selected);
        }
    }

    XUngrabKeyboard(dpy, CurrentTime);
    if (was_hidden) XUnmapWindow(dpy, bar_win);
}

