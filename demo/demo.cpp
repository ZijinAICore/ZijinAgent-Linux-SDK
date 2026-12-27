// Linux Base terminal demo using only the public V1 ABI.
#include <zijinagent/zijin_agent_api.h>

#include "activation.h"
#include "auth_error.h"
#include "demo_host.h"
#include "voice_audio.h"
#include "terminal_menu.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <glob.h>
#include <limits.h>
#include <memory>
#include <optional>
#include <poll.h>
#include <string_view>
#include <sys/resource.h>
#include <sys/stat.h>

namespace {
using std::string;
using Clock = std::chrono::steady_clock;
using Agent = std::unique_ptr<ZijinAgent, decltype(&ZijinAgentDestroy)>;

using terminal::Mode;
using terminal::Settings;
constexpr int kFrame = 960;  // 20 ms at 48 kHz
constexpr int kWindow = 15;
DemoHost host;
void interrupt(int) { host.interrupted = 1; }

bool local_terminal() {
    static const bool local = host.local_terminal();
    return local;
}

// A keyboard may still be attached when stdout is a pipe or a service log.
bool interactive_output() {
    return local_terminal() && isatty(STDOUT_FILENO);
}

bool keyboard_ready() {
    if (!local_terminal()) return false;
    pollfd input{STDIN_FILENO, POLLIN, 0};
    return poll(&input, 1, 0) > 0 && (input.revents & POLLIN);
}

bool stopped() {
    if (host.stop_requested()) return true;
    pollfd fds[] = {{STDOUT_FILENO, 0, 0}, {local_terminal() ? STDIN_FILENO : -1, 0, 0}};
    if (poll(fds, 2, 0) <= 0) return false;
    if ((fds[0].revents | fds[1].revents) & (POLLERR | POLLHUP | POLLNVAL)) return true;
    return false;
}

bool prepare_files() {
    // Resources and prompts travel with the executable, independent of the caller's CWD.
    char path[PATH_MAX];
    if (!realpath("/proc/self/exe", path)) return false;
    string bin(path);
    if (chdir((bin.substr(0, bin.rfind('/')) + "/..").c_str())) return false;
    // The SDK owns the resource version, membership and integrity checks.
    struct stat st{};
    return !lstat(host.resources, &st) && S_ISDIR(st.st_mode) && !access(host.resources, R_OK | X_OK);
}

struct Card {
    string id;
    bool usb;
    bool playback;
};

Card find_card(const string &requested) {
    // Prefer a single USB microphone over the board codec. Don't guess between USB devices.
    glob_t matches{};
    std::vector<Card> cards;
    if (!glob("/proc/asound/card[0-9]*/pcm0c", 0, nullptr, &matches)) {
        for (size_t i = 0; i < matches.gl_pathc; ++i) {
            string dir(matches.gl_pathv[i]);
            dir.resize(dir.rfind('/'));
            string id;
            if (!(std::ifstream(dir + "/id") >> id) || !voice_audio::valid_card(id)) continue;
            Card card{id, access((dir + "/usbid").c_str(), F_OK) == 0,
                      access((dir + "/pcm0p").c_str(), F_OK) == 0};
            string number = dir.substr(dir.rfind("card") + 4);
            if (requested.empty() || requested == id || requested == number) cards.push_back(card);
        }
    }
    globfree(&matches);
    if (cards.size() == 1) return cards.front();
    if (std::count_if(cards.begin(), cards.end(), [](const Card &c) { return c.usb; }) == 1) {
        for (const auto &card : cards) if (card.usb) return card;
    }
    if (cards.empty()) {
        std::cerr << "没有找到可用的麦克风，请检查 USB 连接及 arecord -l。\n";
    } else {
        std::cerr << "检测到多个输入，请用 --mic 指定其中一个";
        if (local_terminal() && isatty(STDERR_FILENO)) {
            for (const auto &card : cards) std::cerr << "  " << card.id;
        }
        std::cerr << '\n';
    }
    return {};
}

struct Events {
    std::optional<string> wake_json, command_json;
};

void on_event(ZijinAgent *, ZijinAgentEvent type, const char *json, void *user) {
    auto &events = *static_cast<Events *>(user);
    // Keep a copy even for a malformed event. A missing payload must fail validation.
    if (type == ZJ_EVENT_WAKE_WORD_DETECTED && !events.wake_json)
        events.wake_json = json ? json : "";
    if (type == ZJ_EVENT_COMMAND_DETECTED && !events.command_json)
        events.command_json = json ? json : "";
}

void explain_error(const char *action, auth::Error error) {
    std::cerr << action;
    if (!error.code.empty()) std::cerr << "  " << error.code;
    std::cerr << "  " << error.hint << '\n';
}

void explain_runtime_error() {
    auto error = auth::error(ZijinAgentGetLastAuthError());
    if (error.code.empty()) std::cerr << "语音引擎调用或事件异常，请检查 SDK 与资源版本。\n";
    else explain_error("语音处理失败", error);
}

Agent create_agent(Events &events, const string &wake, bool initial) {
    ZijinAgentConfigV1 cfg;
    ZijinAgentConfigInitV1(&cfg);
    // The SDK resolves its own resources relative to the business library.
    host.configure(cfg);
    cfg.standard_wake_word = wake.c_str();
    cfg.callback = on_event;
    cfg.user_data = &events;
    Agent agent(ZijinAgentCreateV1(&cfg), ZijinAgentDestroy);
    if (agent) {
        if (initial) std::cout << "本地授权有效，已复用" << std::endl;
        return agent;
    }
    auto error = auth::error(ZijinAgentGetLastAuthError());
    // L2004 without a key can also mean a previous activation needs recovery.
    if (initial && !cfg.data_dir && error.code == "L2004" && !host.stop_requested()) {
        std::cerr << "请先核对原授权目录和上次激活结果。\n";
        if (!local_terminal() || !activation::Input::create(cfg, agent)) {
            std::cerr << "未提交激活请求。仅支持在交互终端输入。\n";
            return agent;
        }
        if (activation::cancelled) host.interrupted = 1;
        if (agent) {
            std::cout << "授权成功" << std::endl;
            return agent;
        }
        error = auth::error(ZijinAgentGetLastAuthError(), true);
    }
    explain_error("启动失败", error);
    return agent;
}

// A stream owns one arecord child. All exits (including timeout and Ctrl+C)
// release the microphone and discard queued PCM before any prompt is played.
class Capture {
public:
    explicit Capture(const Card &card) : pid_(voice_audio::capture(card.id, fd_, false)) {}
    Capture(const Capture &) = delete;
    Capture &operator=(const Capture &) = delete;
    ~Capture() {
        if (pid_ > 0) voice_audio::stop_capture(pid_, fd_);
    }

    bool read_frame(int16_t (&pcm)[kFrame], Clock::time_point deadline) {
        if (pid_ < 0) return false;
        size_t used = 0;
        auto limit = std::min(deadline, Clock::now() + std::chrono::seconds(3));
        while (used < sizeof(pcm)) {
            if (stopped() || Clock::now() >= limit) return false;
            pollfd input{fd_, POLLIN, 0};
            int ready = poll(&input, 1, 100);
            if (ready == 0 || (ready < 0 && errno == EINTR)) continue;
            if (ready < 0) return false;
            ssize_t bytes = read(fd_, reinterpret_cast<char *>(pcm) + used, sizeof(pcm) - used);
            if (bytes < 0 && errno == EINTR) continue;
            if (bytes <= 0) return false;
            used += bytes;
        }
        return Clock::now() < deadline;
    }
private:
    int fd_ = -1;
    pid_t pid_;
};

// The SDK emits a flat UTF-8 object. Only a registered command in this
// listening window may trigger a simulated action.
enum class Result { Wake, Command, Menu, Timeout, Stop, AudioError, SdkError };

string event_word(std::string_view json, ZijinAgentEvent type) {
    // Only accept the SDK's literal UTF-8 Han phrases used by this demo.
    // Consume the whole object so a partial or duplicate field cannot trigger an action.
    auto take = [&](std::string_view token) {
        auto pos = json.find_first_not_of(" \t\r\n");
        if (pos == json.npos || json.substr(pos, token.size()) != token) return false;
        json.remove_prefix(pos + token.size());
        return true;
    };
    if (!take("{")) return {};
    string text, command;
    do {
        string *value = nullptr;
        if (take(R"("text")")) value = &text;
        else if (type == ZJ_EVENT_COMMAND_DETECTED && take(R"("command")")) value = &command;
        else return {};
        if (!value->empty() || !take(":") || !take("\"")) return {};
        auto end = json.find('"');
        if (end == json.npos || end > 120) return {};
        *value = string(json.substr(0, end));
        if (!terminal::han(*value)) return {};
        json.remove_prefix(end + 1);
    } while (take(","));
    if (!take("}") || json.find_first_not_of(" \t\r\n") != json.npos) return {};
    if (type == ZJ_EVENT_WAKE_WORD_DETECTED) return text;
    return type == ZJ_EVENT_COMMAND_DETECTED && text == command ? text : string{};
}

struct Devices {
    bool ac = false, window = false, music = false;

    void execute(const terminal::Entry &entry) {
        const string &action = entry.action;
        auto show = [](const char *name, bool &on, bool next) {
            if (interactive_output()) {
                std::cout << "模拟" << name << "    " << (on ? "开" : "关")
                          << (next == on ? "（状态未变）" : (next ? " → 开" : " → 关")) << std::endl;
            }
            on = next;
        };
        if (action == "打开空调" || action == "关闭空调") show("空调", ac, action == "打开空调");
        else if (action == "打开车窗" || action == "关闭车窗") show("车窗", window, action == "打开车窗");
        else if (action == "打开音乐" || action == "暂停音乐") show("音乐", music, action == "打开音乐");
        else if (!action.empty() && interactive_output()) std::cout << "模拟动作    " << action << std::endl;
    }
};

struct Round {
    bool command = false;
    string trial;
    string hit;
};

Result listen(ZijinAgent *agent, Events &events, const Card &card, const Settings &s, Round &round) {
    Capture stream(card);
    auto deadline = Clock::time_point::max();
    bool first = true, reminded = false;
    int16_t pcm[kFrame];
    while (stream.read_frame(pcm, deadline)) {
        if (keyboard_ready()) {
            if (interactive_output()) return Result::Menu;
            // Keep Q available without opening a menu in a redirected stream.
            string key;
            if (!std::getline(std::cin, key) || key == "q" || key == "Q") return Result::Stop;
        }
        if (first) {
            first = false;
            if (round.command) {
                deadline = Clock::now() + std::chrono::seconds(kWindow);
                if (round.trial.empty() || !interactive_output()) std::cout << "请说命令";
                else std::cout << "试说一次，不用唤醒，请说“" << round.trial << "”";
                std::cout << "    剩余 " << kWindow << " 秒" << std::endl;
            } else if (interactive_output()) {
                std::cout << "\n" << terminal::mode_name(s.mode) << "    现在请说“" << s.wake << "”";
                std::cout << "    回车看菜单" << std::endl;
            } else {
                std::cout << "等待唤醒" << std::endl;
            }
        }
        if (round.command && !reminded && Clock::now() + std::chrono::seconds(5) >= deadline) {
            std::cout << "还剩 5 秒" << std::endl;
            reminded = true;
        }
        float samples[kFrame];
        for (int i = 0; i < kFrame; ++i) samples[i] = pcm[i] / 32768.f;
        events = {};
        if (ZijinAgentProcessAudio48k(agent, samples, kFrame) != ZJ_STATUS_OK) return Result::SdkError;
        if (!round.command && events.wake_json) {
            if (event_word(*events.wake_json, ZJ_EVENT_WAKE_WORD_DETECTED) != s.wake)
                return Result::SdkError;
            return Result::Wake;
        }
        if (round.command && events.command_json) {
            round.hit = event_word(*events.command_json, ZJ_EVENT_COMMAND_DETECTED);
            if (!s.find(round.hit)) return Result::SdkError;
            if (round.trial.empty() || round.hit == round.trial) return Result::Command;
            if (interactive_output())
                std::cout << "听到“" << round.hit << "”，请再试“" << round.trial << "”" << std::endl;
        }
    }
    if (stopped()) return Result::Stop;
    return Clock::now() >= deadline ? Result::Timeout : Result::AudioError;
}

bool start_listening(ZijinAgent *agent, const Settings &s, bool command) {
    auto mode = command ? ZJ_RECOGNITION_MODE_COMMAND : ZJ_RECOGNITION_MODE_WAKE_WORD;
    return agent && ZijinAgentSetOneShotMode(agent, false) == ZJ_STATUS_OK &&
           ZijinAgentSetCommandWords(agent, s.json().c_str()) == ZJ_STATUS_OK &&
           ZijinAgentSetRecognitionMode(agent, mode) == ZJ_STATUS_OK &&
           ZijinAgentStartListening(agent) == ZJ_STATUS_OK;
}

// The stream is already closed when the menu opens. Only wake changes need
// a new agent. Never ask for another activation while editing or recovering.
bool edit(Agent &agent, Events &events, Settings &current, std::optional<Settings> &undo,
          Round &round) {
    Settings draft = current;
    round = {};
    auto op = terminal::menu(draft, round.trial);
    if (op == terminal::Edit::Quit || !std::cin || stopped()) {
        host.interrupted = 1;
        return true;
    }
    if (op == terminal::Edit::Undo) {
        if (undo) draft = *undo;
        else {
            std::cout << "暂无可撤销的修改。\n";
            op = terminal::Edit::Resume;
        }
    }
    bool recreate = draft.wake != current.wake;
    if (recreate) {
        std::cout << "正在切换唤醒词，听到提示前请稍候…" << std::endl;
        agent.reset();
        agent = create_agent(events, draft.wake, false);
    }
    round.command = !round.trial.empty();
    if ((recreate || ZijinAgentReset(agent.get()) == ZJ_STATUS_OK) &&
        start_listening(agent.get(), draft, round.command)) {
        if (op != terminal::Edit::Resume) {
            if (op == terminal::Edit::Undo) undo.reset();
            else undo = current;
            current = std::move(draft);
            std::cout << "已应用    " << current.wake << "    " << terminal::mode_name(current.mode)
                      << "    " << current.commands.size() << " 条命令" << std::endl;
        }
        return true;
    }
    // A later mode/listen failure can follow a successful command update.
    round = {};
    std::cerr << "切换失败，正在恢复上一次设置…\n";
    if (!recreate && ZijinAgentReset(agent.get()) == ZJ_STATUS_OK &&
        start_listening(agent.get(), current, false)) return true;
    agent.reset();
    agent = create_agent(events, current.wake, false);
    return start_listening(agent.get(), current, false);
}

int run(Agent &agent, Events &events, const Card &card, Settings &s) {
    if (!start_listening(agent.get(), s, false)) return 6;
    bool sound = card.playback && !access("prompts/wozai.wav", R_OK) && !access("prompts/haode.wav", R_OK);
    std::cout << "\n" << (sound ? "语音应答" : "仅文字应答");
    if (interactive_output()) {
        std::cout << "    模拟空调 关    车窗 关    音乐 关\n"
                     "唤醒后等到显示“请说命令”，再说“打开空调”。\n";
        terminal::list(s);
        terminal::shortcuts();
        std::cout << "修改仅在本次运行中有效。\n";
    } else std::cout << '\n';
    std::cout << std::flush;
    Devices devices;
    Round round;
    std::optional<Settings> undo;
    while (!stopped()) {
        auto result = listen(agent.get(), events, card, s, round);
        if (result == Result::Stop || stopped()) break;
        if (result == Result::AudioError) return 7;
        if (result == Result::SdkError) return 6;
        if (result == Result::Menu) {
            if (!edit(agent, events, s, undo, round)) return 6;
            continue;
        }
        if (result == Result::Timeout) {
            if (ZijinAgentReset(agent.get()) != ZJ_STATUS_OK ||
                !start_listening(agent.get(), s, false)) return 6;
            if (!round.trial.empty()) std::cout << "还没听到目标词。可正常唤醒再试，或按 U 撤销。\n";
            else std::cout << "本轮未收到命令，已返回等待唤醒。\n";
            round = {};
            continue;
        }
        const bool wake = result == Result::Wake;
        if (wake) {
            std::cout << "唤醒成功    我在" << std::endl;
        } else {
            if (interactive_output()) std::cout << "识别到      " << round.hit << "    好的" << std::endl;
            else std::cout << "命令已识别" << std::endl;
            if (!round.trial.empty()) std::cout << "新口令验证成功\n";
            devices.execute(*s.find(round.hit));
        }
        if (sound) {
            if (voice_audio::prompt(card.id, wake, false)) usleep(150000);
            else {
                sound = false;
                std::cerr << "提示音播放失败，已切换为文字应答。\n";
            }
        }
        bool more = wake ? s.mode != Mode::Wake : s.mode == Mode::Continuous && round.trial.empty();
        round = {};
        round.command = more;
        auto mode = more ? ZJ_RECOGNITION_MODE_COMMAND : ZJ_RECOGNITION_MODE_WAKE_WORD;
        if (ZijinAgentSetRecognitionMode(agent.get(), mode) != ZJ_STATUS_OK) return 6;
    }
    return 0;
}
}  // namespace

int main(int argc, char **argv) {
    umask(0077);
    rlimit off{0, 0};
    if (geteuid() == 0 || setrlimit(RLIMIT_CORE, &off)) {
        std::cerr << "请使用普通账号运行，并允许禁用 core dump。\n";
        return 2;
    }
    if (!host.parse(argc, argv)) {
        std::cerr << host.usage;
        return 2;
    }
    struct sigaction action{};
    sigemptyset(&action.sa_mask);
    action.sa_handler = interrupt;
    for (int sig : {SIGINT, SIGTERM, SIGHUP}) if (sigaction(sig, &action, nullptr)) return 2;
    signal(SIGPIPE, SIG_IGN);
    std::cout << "紫金语音体验  ·  Linux Base" << std::endl;
    if (!prepare_files()) {
        std::cerr << "资源包不完整或不可读，请检查安装包。\n";
        return 3;
    }
    Card card = find_card(host.mic);
    if (card.id.empty()) return 7;
    {
        Capture check(card);
        int16_t pcm[kFrame];
        if (!check.read_frame(pcm, Clock::time_point::max())) {
            if (stopped()) return 0;
            std::cerr << "麦克风不可用，请检查 arecord、设备占用、录音权限及 48 kHz 单声道输入。\n";
            return 7;
        }
    }
    if (interactive_output())
        std::cout << "麦克风      " << card.id << (card.usb ? " (USB)" : "") << '\n';
    std::cout << "正在加载语音引擎并检查本地授权…" << std::endl;
    Events events;
    Settings settings;
    auto agent = create_agent(events, settings.wake, true);
    if (!agent) return 4;
    if (stopped()) return 0;
    int rc = run(agent, events, card, settings);
    if (rc == 7) std::cerr << "收音中断，请检查麦克风后重新启动。\n";
    if (rc == 6 && agent) explain_runtime_error();
    if (!rc) std::cout << "已停止收音，退出体验。" << std::endl;
    return rc;
}
