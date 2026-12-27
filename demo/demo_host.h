#pragma once

#include <zijinagent/zijin_agent_api.h>
#include "voice_audio.h"
#include <sys/stat.h>

// Paths are relative to demo/ after the executable has located its installation.
struct DemoHost {
    static constexpr const char *resources = "../sdk/resources";
    std::string mic;
    const char *data_dir = nullptr;
    volatile sig_atomic_t interrupted = 0;

    bool parse(int argc, char **argv) {
        for (int i = 1; i < argc; i += 2) {
            if (i + 1 == argc) return false;
            std::string option = argv[i];
            if (option == "--mic" && mic.empty() && voice_audio::valid_card(argv[i + 1])) {
                mic = argv[i + 1];
            } else if (option == "--data-dir" && !data_dir) {
                // An explicit directory means reuse only. Never create it or fall back.
                data_dir = argv[i + 1];
                struct stat st{};
                if (*data_dir != '/' || lstat(data_dir, &st) || !S_ISDIR(st.st_mode)) return false;
            } else return false;
        }
        const char *tty = (isatty(STDOUT_FILENO) && isatty(STDERR_FILENO)) ? ttyname(STDOUT_FILENO) : nullptr;
        if (tty && !std::strncmp(tty, "/dev/tty", 8) && tty[8] >= '0' && tty[8] <= '9') {
            bool vt = true;
            for (const char *p = tty + 8; *p; ++p) if (*p < '0' || *p > '9') vt = false;
            if (vt) {
                std::cerr << "[Tip] Linux native console (" << tty
                          << ") lacks Chinese glyphs (shown as diamonds).\n"
                          << "      Use an SSH UTF-8 terminal, or run via fbterm (e.g. fbterm -s 36 -- ./demo/bin/zijin-demo).\n"
                          << "      See docs/faq.md and docs/installation.md for details.\n";
            }
        }
        return true;
    }

    static constexpr const char *usage =
        "用法  zijin-demo [--mic 声卡名称或编号] [--data-dir 已有授权目录的绝对路径]\n";
    bool local_terminal() const { return isatty(STDIN_FILENO); }
    bool stop_requested() const { return interrupted != 0; }
    void configure(ZijinAgentConfigV1 &cfg) const { cfg.data_dir = data_dir; }
};
