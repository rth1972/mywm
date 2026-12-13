#pragma once
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <string>
#include <vector>
#include "config.h"

struct BlockState {
    std::string output;
    std::chrono::steady_clock::time_point last_update{};
    bool initialized = false;
    int x_start = 0;
    int x_end = 0;
};

inline std::vector<BlockState> block_states;
inline std::atomic<int> pending_signal{0};

inline void blockSignalHandler(int sig) {
    pending_signal.store(sig - SIGRTMIN, std::memory_order_relaxed);
}

inline void initBlockSignals() {
    for (int i = 0; i < num_blocks; ++i) {
        if (blocks[i].signal > 0) {
            std::signal(SIGRTMIN + blocks[i].signal, blockSignalHandler);
        }
    }
}

inline std::string runBlockCmd(const char* cmd, int button = 0) {
    if (!cmd || !cmd[0]) return "";

    std::string full_cmd = (button > 0)
        ? ("BLOCK_BUTTON=" + std::to_string(button) + " " + cmd)
        : std::string(cmd);

    FILE* pipe = popen(full_cmd.c_str(), "r");
    if (!pipe) return "";

    char buf[256];
    std::string result;
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        result += buf;
    }
    pclose(pipe);

    while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
        result.pop_back();
    }
    return result;
}

inline std::string getStatusText(bool force_refresh = false) {
    if (static_cast<int>(block_states.size()) != num_blocks) {
        block_states.assign(num_blocks, BlockState{});
    }

    int sig = pending_signal.exchange(0, std::memory_order_relaxed);
    auto now = std::chrono::steady_clock::now();
    std::string status;

    for (int i = 0; i < num_blocks; ++i) {
        auto& st = block_states[i];
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - st.last_update).count();
        bool sig_match = (sig > 0 && blocks[i].signal == static_cast<unsigned int>(sig));

        if (force_refresh || sig_match || !st.initialized || (blocks[i].interval > 0 && elapsed >= blocks[i].interval)) {
            st.output = runBlockCmd(blocks[i].cmd, 0);
            st.last_update = now;
            st.initialized = true;
        }

        if (!st.output.empty()) {
            if (!status.empty() && block_delim) {
                status += block_delim;
            }
            if (blocks[i].icon && blocks[i].icon[0]) {
                status += blocks[i].icon;
            }
            status += st.output;
        }
    }
    return status;
}

inline void updateBlockBounds(int right_edge_x, int (*textWidthFn)(const std::string&)) {
    if (static_cast<int>(block_states.size()) != num_blocks) return;

    int delim_w = block_delim ? textWidthFn(block_delim) : 0;
    int cursor_x = right_edge_x;

    for (int i = num_blocks - 1; i >= 0; --i) {
        auto& st = block_states[i];
        if (st.output.empty()) {
            st.x_start = 0;
            st.x_end = 0;
            continue;
        }

        std::string full_item = (blocks[i].icon ? blocks[i].icon : "") + st.output;
        int w = textWidthFn(full_item);

        st.x_end = cursor_x;
        st.x_start = cursor_x - w;
        cursor_x = st.x_start - delim_w;
    }
}

inline bool handleBlockClick(int click_x, unsigned int button) {
    for (int i = 0; i < num_blocks; ++i) {
        auto& st = block_states[i];
        if (st.output.empty()) continue;

        if (click_x >= (st.x_start - 4) && click_x <= (st.x_end + 4)) {
            if (blocks[i].cmd && blocks[i].cmd[0]) {
                std::string click_cmd = "BLOCK_BUTTON=" + std::to_string(button) + " " + blocks[i].cmd;
                Arg a{click_cmd.c_str(), 0, 0.0f};
                spawn(&a);
                st.initialized = false;
            }
            return true;
        }
    }
    return false;
}
