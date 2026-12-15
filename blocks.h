#pragma once
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include "config.h"

extern Display* dpy;

struct BlockState {
    std::string output;
    std::string pending_output;
    std::chrono::steady_clock::time_point last_update{};
    bool initialized = false;
    bool running = false;
    bool pipe_eof = false;
    bool child_exited = false;
    bool refresh_pending = false;
    pid_t pid = -1;
    int fd = -1;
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

inline void startBlockCommand(int index) {
    auto& state = block_states[index];
    const char* cmd = blocks[index].cmd;
    if (!cmd || !cmd[0]) {
        state.output.clear();
        state.initialized = true;
        state.last_update = std::chrono::steady_clock::now();
        state.refresh_pending = false;
        return;
    }

    int pipe_fds[2];
    if (pipe(pipe_fds) < 0) {
        std::perror("mywm: create status block pipe");
        state.initialized = true;
        state.last_update = std::chrono::steady_clock::now();
        state.refresh_pending = false;
        return;
    }

    int flags = fcntl(pipe_fds[0], F_GETFL);
    if (flags < 0 || fcntl(pipe_fds[0], F_SETFL, flags | O_NONBLOCK) < 0) {
        std::perror("mywm: make status block pipe nonblocking");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        state.initialized = true;
        state.last_update = std::chrono::steady_clock::now();
        state.refresh_pending = false;
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        std::perror("mywm: fork status block");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        state.initialized = true;
        state.last_update = std::chrono::steady_clock::now();
        state.refresh_pending = false;
        return;
    }
    if (pid == 0) {
        close(pipe_fds[0]);
        if (dup2(pipe_fds[1], STDOUT_FILENO) < 0) _exit(126);
        close(pipe_fds[1]);
        if (dpy) close(ConnectionNumber(dpy));
        execl("/bin/sh", "sh", "-c", cmd, static_cast<char*>(nullptr));
        std::perror("mywm: execute status block");
        _exit(127);
    }

    close(pipe_fds[1]);
    state.pending_output.clear();
    state.pid = pid;
    state.fd = pipe_fds[0];
    state.running = true;
    state.pipe_eof = false;
    state.child_exited = false;
    state.initialized = true;
    state.last_update = std::chrono::steady_clock::now();
    state.refresh_pending = false;
}

inline void requestBlockUpdates(bool force_refresh = false) {
    if (static_cast<int>(block_states.size()) != num_blocks) {
        block_states.assign(num_blocks, BlockState{});
    }

    int sig = pending_signal.exchange(0, std::memory_order_relaxed);
    auto now = std::chrono::steady_clock::now();
    for (int i = 0; i < num_blocks; ++i) {
        auto& state = block_states[i];
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - state.last_update).count();
        bool sig_match = sig > 0 && blocks[i].signal == static_cast<unsigned int>(sig);
        bool due = !state.initialized ||
                   (blocks[i].interval > 0 && elapsed >= blocks[i].interval);

        if (force_refresh || sig_match) state.refresh_pending = true;
        if (!state.running && (due || state.refresh_pending)) {
            startBlockCommand(i);
        }
    }
}

inline bool processBlockCommands() {
    bool changed = false;
    char buf[512];
    constexpr size_t max_output_size = 4096;

    for (int i = 0; i < static_cast<int>(block_states.size()); ++i) {
        auto& state = block_states[i];
        if (!state.running) continue;

        if (state.fd >= 0) {
            while (true) {
                ssize_t n = read(state.fd, buf, sizeof(buf));
                if (n > 0) {
                    size_t available = max_output_size - state.pending_output.size();
                    state.pending_output.append(buf, std::min(available, static_cast<size_t>(n)));
                } else if (n == 0) {
                    close(state.fd);
                    state.fd = -1;
                    state.pipe_eof = true;
                    break;
                } else if (errno == EINTR) {
                    continue;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else {
                    std::perror("mywm: read status block output");
                    close(state.fd);
                    state.fd = -1;
                    state.pipe_eof = true;
                    break;
                }
            }
        }

        if (!state.child_exited) {
            int status = 0;
            pid_t result = waitpid(state.pid, &status, WNOHANG);
            if (result == state.pid) {
                state.child_exited = true;
                if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                    std::fprintf(stderr, "mywm: status block command exited unsuccessfully: %s\n",
                                 blocks[i].cmd ? blocks[i].cmd : "(null)");
                }
            } else if (result < 0 && errno != EINTR) {
                std::perror("mywm: wait for status block");
                state.child_exited = true;
            }
        }

        if (state.pipe_eof && state.child_exited) {
            while (!state.pending_output.empty() &&
                   (state.pending_output.back() == '\n' || state.pending_output.back() == '\r')) {
                state.pending_output.pop_back();
            }
            state.output = std::move(state.pending_output);
            state.pending_output.clear();
            state.running = false;
            state.pid = -1;
            state.last_update = std::chrono::steady_clock::now();
            changed = true;
        }
    }
    return changed;
}

inline std::string getStatusText() {
    std::string status;
    for (int i = 0; i < static_cast<int>(block_states.size()); ++i) {
        const auto& state = block_states[i];
        if (state.output.empty()) continue;

        if (!status.empty() && block_delim) status += block_delim;
        if (blocks[i].icon && blocks[i].icon[0]) status += blocks[i].icon;
        status += state.output;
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
                st.refresh_pending = true;
            }
            return true;
        }
    }
    return false;
}
