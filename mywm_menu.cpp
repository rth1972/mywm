#include <cstring>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "menu_socket.h"

int main(int argc, char* argv[]) {
    std::string prompt = "Select:";
    bool rofi_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-p" && i + 1 < argc) {
            prompt = argv[++i];
        } else if (std::string(argv[i]) == "-r") {
            rofi_mode = true;
        }
    }

    std::string payload = prompt + "\n";
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty()) payload += line + "\n";
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 1;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::string socket_path = menuSocketPath();
    std::strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (connect(fd, (sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return 1;
    }

    if (write(fd, payload.data(), payload.size()) < 0) {
        close(fd);
        return 1;
    }
    shutdown(fd, SHUT_WR);

    char buf[512];
    ssize_t n;
    std::string response;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        response.append(buf, n);
    }
    close(fd);

    // If rofi mode, output just the selected item (rofi expects single line output)
    if (rofi_mode && !response.empty()) {
        // rofi expects the selected item on stdout, one line
        std::cout << response;
    } else {
        std::cout << response;
    }
    return 0;
}

