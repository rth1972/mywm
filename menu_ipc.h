#pragma once
#include <fcntl.h>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>
#include "launcher.h"

void drawBar();

inline int menu_sock_fd = -1;
inline const char* MENU_SOCK_PATH = "/tmp/mywm_menu.sock";

inline void initMenuSocket() {
    unlink(MENU_SOCK_PATH);
    menu_sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (menu_sock_fd < 0) return;

    int flags = fcntl(menu_sock_fd, F_GETFL, 0);
    fcntl(menu_sock_fd, F_SETFL, flags | O_NONBLOCK);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, MENU_SOCK_PATH, sizeof(addr.sun_path) - 1);

    if (bind(menu_sock_fd, (sockaddr*)&addr, sizeof(addr)) < 0 || listen(menu_sock_fd, 5) < 0) {
        close(menu_sock_fd);
        menu_sock_fd = -1;
    }
}

inline void closeMenuSocket() {
    if (menu_sock_fd >= 0) {
        close(menu_sock_fd);
        unlink(MENU_SOCK_PATH);
    }
}

// Protocol: Line 1 = prompt string, Lines 2..N = menu items
inline void pollMenuSocket() {
    if (menu_sock_fd < 0) return;

    int client_fd = accept(menu_sock_fd, nullptr, nullptr);
    if (client_fd < 0) return;

    std::string raw;
    char buf[512];
    pollfd pfd{client_fd, POLLIN, 0};
    while (poll(&pfd, 1, 500) > 0) {
        ssize_t n = read(client_fd, buf, sizeof(buf));
        if (n <= 0) break;
        raw.append(buf, n);
    }

    std::stringstream ss(raw);
    std::string prompt = "Select:";
    std::getline(ss, prompt);

    std::vector<std::string> items;
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty()) items.push_back(line);
    }

    // Release any lingering pointer grab from the bar click before grabbing keyboard
    XUngrabPointer(dpy, CurrentTime);
    XSync(dpy, False);

    std::string choice = showMenu(prompt, items);
    if (!choice.empty()) {
        choice += "\n";
        if (write(client_fd, choice.data(), choice.size()) < 0) {}
    }
    close(client_fd);
    drawBar();
}

