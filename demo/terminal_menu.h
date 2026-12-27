#pragma once

// Use ordinary terminal line input for both Chinese text and numbered choices.
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace terminal {
using std::cin;
using std::cout;
using std::string;

enum class Mode { Wake, Single, Continuous };

inline const char *mode_name(Mode mode) {
    if (mode == Mode::Wake) return "连续唤醒";
    return mode == Mode::Single ? "单轮对话" : "一唤醒多指令";
}

struct Entry {
    string word;
    string action;  // Application-owned action; editing a spoken phrase preserves it.
};

struct Settings {
    string wake = "小福小福";
    Mode mode = Mode::Single;
    std::vector<Entry> commands;

    Settings() {
        for (auto name : {"打开设置","开始录屏","回到主页","打开车窗","关闭车窗",
                          "打开音乐","暂停音乐","打开空调","关闭空调"})
            commands.push_back({name, name});
    }

    const Entry *find(const string &word) const {
        for (const auto &e : commands) if (e.word == word) return &e;
        return nullptr;
    }

    string json() const {
        // Every entry is validated as a sequence of Han characters before insertion.
        string result = R"({"commands":[)";
        for (const auto &e : commands) {
            if (result.back() != '[') result += ',';
            result += '"' + e.word + '"';
        }
        return result + "]}";
    }
};

inline string ask(const string &prompt) {
    cout << prompt << " > " << std::flush;
    string line;
    if (!std::getline(cin, line)) return "0";
    auto begin = line.find_first_not_of(" \t\r");
    if (begin == string::npos) return {};
    return line.substr(begin, line.find_last_not_of(" \t\r") - begin + 1);
}

// Returns a one-based selection or zero. Never pass arbitrary text to stoi.
inline size_t number(const string &s, size_t limit) {
    if (s.empty() || s.size() > 6) return 0;
    size_t n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return 0;
        n = n * 10 + (c - '0');
        if (n > limit) return 0;
    }
    return n;
}

inline bool han(const string &word) {
    if (word.empty() || word.size() > 120 || word.size() % 3) return false;
    for (size_t i = 0; i < word.size(); i += 3) {
        auto a = static_cast<unsigned char>(word[i]);
        auto b = static_cast<unsigned char>(word[i + 1]);
        auto c = static_cast<unsigned char>(word[i + 2]);
        if (a < 0xe4 || a > 0xe9 || (a == 0xe4 && b < 0xb8) ||
            (b & 0xc0) != 0x80 || (c & 0xc0) != 0x80) return false;
    }
    return true;
}

inline string choose_char(const string &syllable, const string &chars) {
    const size_t page = 9;
    size_t pos = 0, count = chars.size() / 3;
    for (;;) {
        cout << "\n" << syllable << "   第 " << (pos / page + 1) << " / "
             << (count + page - 1) / page << " 页\n";
        size_t size = std::min(page, count - pos);
        for (size_t n = 0; n < size; ++n)
            cout << n + 1 << " " << chars.substr((pos + n) * 3, 3) << "  ";
        string key = ask("\n选字  N 下一页  P 上一页  0 返回");
        if (key == "0") return {};
        if ((key == "n" || key == "N") && pos + page < count) pos += page;
        if ((key == "p" || key == "P") && pos >= page) pos -= page;
        size_t choice = number(key, size);
        if (choice) return chars.substr((pos + choice - 1) * 3, 3);
    }
}

inline string input_word(bool wake) {
    const char *first = wake ? "智能管家" : "有点冷了";
    const char *second = wake ? "云端精灵" : "打开灯";
    std::ifstream file("console/pinyin.txt");
    if (file) {
        cout << "\n输入中文或拼音，音节用空格隔开，ü 写作 v。\n"
             << (wake ? "例如 zhi neng guan jia" : "例如 da kai deng");
    } else {
        cout << "\n输入中文或选择数字预设。";
    }
    cout << "    预设 1 " << first << "  2 " << second << '\n';
    string raw = ask("新说法  0 取消");
    if (raw == "0" || raw.empty()) return {};
    if (raw == "1") return first;
    if (raw == "2") return second;
    if (han(raw)) return raw;

    if (!file) {
        cout << "未找到拼音表，请使用数字预设或直接输入中文。\n";
        return {};
    }
    std::map<string, string> dictionary;
    string code, chars;
    while (file >> code >> chars) dictionary[code] = chars;
    std::istringstream input(raw);
    std::vector<string> syllables;
    string word;
    while (input >> code) {
        for (char &c : code) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        auto it = dictionary.find(code);
        if (it == dictionary.end() || word.size() >= 120) {
            cout << "请按音节输入不带声调的拼音，最多 40 个字。\n";
            return {};
        }
        syllables.push_back(code);
        word += it->second.substr(0, 3);
    }
    // Prefer the preset for this exact phrase without changing 关 in 关闭空调.
    if (wake && syllables == std::vector<string>{"zhi", "neng", "guan", "jia"})
        word = first;
    while (han(word)) {
        cout << "\n候选  " << word << "\n";
        string key = ask("回车确认  输入第几个字可改字  0 取消");
        if (key.empty()) return word;
        if (key == "0") break;
        size_t n = number(key, syllables.size());
        if (!n) continue;
        const auto &syllable = syllables[n - 1];
        string replacement = choose_char(syllable, dictionary.at(syllable));
        if (!replacement.empty()) word.replace((n - 1) * 3, 3, replacement);
    }
    return {};
}

inline void list(const Settings &s) {
    cout << "\n当前命令\n";
    size_t i = 0;
    for (const auto &e : s.commands) {
        cout << "  " << ++i << "  " << e.word;
        if (e.word != e.action) cout << "  →  " << (e.action.empty() ? "仅显示" : e.action);
        cout << '\n';
    }
}

inline void shortcuts() {
    cout << "\n1 换唤醒词   2 改命令   3 切模式   4 看词表\n"
            "5 恢复默认   6 继续听   U 撤销     Q 退出\n"
            "数字或字母后按回车。单独按回车暂停收音。\n";
}

enum class Edit { Resume, Apply, Undo, Quit };

inline Edit menu(Settings &next, string &trial) {
    // Called only once the capture child is gone. All changes stay in a draft.
    string choice;
    std::getline(cin, choice);
    cout << "\n收音已暂停。\n";
    while (cin) {
        if (choice == "q" || choice == "Q") return Edit::Quit;
        if (choice == "u" || choice == "U") return Edit::Undo;
        if (choice == "6" || choice == "0") return Edit::Resume;
        if (choice == "5") {
            string yes = ask("恢复默认唤醒词、命令和模式？输入 Y 确认");
            if (yes != "Y" && yes != "y") return Edit::Resume;
            next = Settings{};
            return Edit::Apply;
        }
        if (choice == "3") {
            size_t mode = number(ask("1 连续唤醒  2 单轮对话  3 一唤醒多指令  0 返回"), 3);
            if (!mode) return Edit::Resume;
            next.mode = mode == 1 ? Mode::Wake : mode == 2 ? Mode::Single : Mode::Continuous;
            return Edit::Apply;
        }
        if (choice == "1") {
            string wake = input_word(true);
            if (wake.empty() || wake == next.wake) return Edit::Resume;
            if (next.find(wake)) {
                cout << "唤醒词与命令重复，已保留原设置。\n";
                return Edit::Resume;
            }
            next.wake = wake;
            return Edit::Apply;
        }
        if (choice == "2") {
            list(next);
            string key = ask("输入编号替换  A 新增  D 删除  0 取消");
            if (key == "d" || key == "D") {
                size_t n = number(ask("删除哪一条？输入编号，0 取消"), next.commands.size());
                if (!n) return Edit::Resume;
                if (next.commands.size() == 1) {
                    cout << "请至少保留一条命令。\n";
                    return Edit::Resume;
                }
                next.commands.erase(next.commands.begin() + n - 1);
                return Edit::Apply;
            }
            size_t n = number(key, next.commands.size());
            if (!n && key != "a" && key != "A") return Edit::Resume;
            string word = input_word(false);
            if (word.empty()) return Edit::Resume;
            if (word == next.wake || next.find(word)) {
                cout << "口令重复，已保留原设置。\n";
                return Edit::Resume;
            }
            if (n) next.commands[n-1].word = word;
            else next.commands.push_back({word, {}});
            trial = word;
            return Edit::Apply;
        }
        if (choice == "4") list(next);
        cout << "\n唤醒词  " << next.wake << "    模式  " << mode_name(next.mode) << '\n';
        shortcuts();
        choice = ask("请选择");
    }
    return Edit::Quit;
}
}  // namespace terminal
