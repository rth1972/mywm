#pragma once

#include <cstdlib>
#include <string>
#include <unistd.h>

inline std::string menuSocketPath() {
    const char* display = std::getenv("DISPLAY");
    std::string suffix = display ? display : "default";
    for (char& ch : suffix) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) {
            ch = '_';
        }
    }
    if (suffix.size() > 64) suffix.resize(64);
    return "/tmp/mywm_menu_" + std::to_string(static_cast<unsigned long>(getuid())) +
           "_" + suffix + ".sock";
}
