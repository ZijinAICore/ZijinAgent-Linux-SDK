#pragma once

#include <zijinagent/zijin_agent_api.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <memory>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace activation {

// Activation runs synchronously on the main thread.
inline volatile sig_atomic_t cancelled = 0;
inline void cancel(int) { cancelled = 1; }

class Input {
    static constexpr int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP};
    struct sigaction previous[sizeof(signals) / sizeof(signals[0])]{};
    unsigned installed = 0;
    termios original{};
    bool hidden = false;
    char key[4096]{};

    bool apply(const termios &settings) {
        int rc;
        do { rc = tcsetattr(STDIN_FILENO, TCSAFLUSH, &settings); } while (rc && errno == EINTR);
        return rc == 0;
    }

    bool restore() {
        if (hidden && !apply(original)) return false;
        hidden = false;
        return true;
    }

    // Canonical input yields one line. Leave room to detect truncation at
    // the Linux line limit. Never let stdio buffer a second line of input.
    ssize_t line(const char *prompt) {
        if (cancelled || std::fputs(prompt, stderr) < 0 || std::fflush(stderr)) return -1;
        pollfd in{STDIN_FILENO, POLLIN, 0};
        while (!cancelled) {
            int ready = poll(&in, 1, 100);
            if (cancelled || ready < 0 || (in.revents & (POLLHUP | POLLERR | POLLNVAL))) return -1;
            if (!ready) continue;
            ssize_t n = read(STDIN_FILENO, key, sizeof(key) - 1);
            if (cancelled || n < 2 || key[n - 1] != '\n') return -1;
            key[n - 1] = 0;
            return n - 1;
        }
        return -1;
    }

    bool read_key() {
        if (!isatty(STDOUT_FILENO) || !isatty(STDERR_FILENO) ||
            tcgetattr(STDIN_FILENO, &original) || !(original.c_lflag & ICANON)) return false;
        cancelled = 0;
        struct sigaction action{};
        sigemptyset(&action.sa_mask);
        action.sa_handler = cancel;
        for (int sig : signals) {
            if (sigaction(sig, &action, &previous[installed])) return false;
            ++installed;
        }
        termios settings = original;
        settings.c_lflag &= ~(ECHO | ECHONL);
        settings.c_lflag |= ISIG | NOFLSH;
        settings.c_iflag &= ~IXON;
        if (!apply(settings)) return false;
        hidden = true;
        if (tcgetattr(STDIN_FILENO, &settings) || (settings.c_lflag & (ECHO | ECHONL))) return false;
        if (line("如需激活或恢复，请输入 1 并回车，其他输入取消（不回显）。\n") != 1 ||
            key[0] != '1' || tcflush(STDIN_FILENO, TCIFLUSH)) return false;
        ssize_t n = line("激活或恢复将联网提交设备绑定信息，可能占用一台设备额度。\n"
                         "请输入 AccessKey 后回车（不回显，直接回车取消）  ");
        if (!restore()) return false;
        std::fputc('\n', stderr);
        return !cancelled && n > 0 && std::all_of(key, key + n, [](unsigned char c) {
            return c > 32 && c != 127;
        });
    }

    Input() = default;
    Input(const Input &) = delete;
    Input &operator=(const Input &) = delete;
    ~Input() {
        for (volatile char &ch : key) ch = 0;
        restore();
        while (installed) {
            --installed;
            sigaction(signals[installed], &previous[installed], nullptr);
        }
    }

public:
    // Only this call-local config borrows the buffer. The caller's config stays keyless.
    static bool create(ZijinAgentConfigV1 cfg,
                       std::unique_ptr<ZijinAgent, decltype(&ZijinAgentDestroy)> &agent) {
        Input input;
        if (!input.read_key() || cancelled) return false;
        cfg.api_key = input.key;
        agent.reset(ZijinAgentCreateV1(&cfg));
        return true;
    }
};
}  // namespace activation
