#pragma once
#include <fcntl.h>
#include <poll.h>
#include <cerrno>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>
#include "launcher.h"
#include "menu_socket.h"

void drawBar();

inline int menu_sock_fd = -1;
inline std::string menu_sock_path;

inline bool removeStaleMenuSocket(const sockaddr_un& addr) {
    int probe_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (probe_fd < 0) return false;

    int result = connect(probe_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    int connect_error = errno;
    close(probe_fd);
    if (result == 0) {
        errno = EADDRINUSE;
        return false;
    }
    if (connect_error != ECONNREFUSED && connect_error != ENOENT) {
        errno = connect_error;
        return false;
    }

    struct stat path_stat {};
    if (lstat(menu_sock_path.c_str(), &path_stat) < 0) return errno == ENOENT;
    if (!S_ISSOCK(path_stat.st_mode) || path_stat.st_uid != getuid()) {
        errno = EEXIST;
        return false;
    }
    return unlink(menu_sock_path.c_str()) == 0;
}

inline void initMenuSocket() {
    menu_sock_path = menuSocketPath();
    menu_sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (menu_sock_fd < 0) {
        std::perror("mywm: create menu socket");
        return;
    }

    int flags = fcntl(menu_sock_fd, F_GETFL, 0);
    if (flags < 0 || fcntl(menu_sock_fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        std::perror("mywm: make menu socket nonblocking");
        close(menu_sock_fd);
        menu_sock_fd = -1;
        return;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, menu_sock_path.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(menu_sock_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0 &&
        (errno != EADDRINUSE || !removeStaleMenuSocket(addr) ||
         bind(menu_sock_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0)) {
        std::perror("mywm: bind menu socket");
        close(menu_sock_fd);
        menu_sock_fd = -1;
        return;
    }
    if (listen(menu_sock_fd, 5) < 0) {
        std::perror("mywm: listen on menu socket");
        close(menu_sock_fd);
        menu_sock_fd = -1;
        unlink(menu_sock_path.c_str());
    }
}

inline void closeMenuSocket() {
    if (menu_sock_fd >= 0) {
        close(menu_sock_fd);
        unlink(menu_sock_path.c_str());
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

