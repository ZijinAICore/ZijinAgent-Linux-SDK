/* 使用本地授权。从标准输入读取 48 kHz 单声道 S16_LE 裸 PCM。 */
#include <zijinagent/zijin_agent_api.h>
#include <stdio.h>
#include <string.h>

#define WAKE_WORD "小福小福"
static const char* const commands[] = {
    "打开设置", "开始录屏", "回到主页", "打开车窗", "关闭车窗",
    "打开音乐", "暂停音乐", "打开空调", "关闭空调"
};

/* 示例只使用固定汉字词表和配套 V1 的紧凑输出。动态文本应使用 JSON 库。 */
static int register_commands(ZijinAgent* agent) {
    char words[512] = "{\"commands\":[";
    size_t used = strlen(words);
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        int n = snprintf(words + used, sizeof(words) - used, "%s\"%s\"", i ? "," : "", commands[i]);
        if (n < 0 || (size_t)n >= sizeof(words) - used) return ZJ_STATUS_ERROR;
        used += (size_t)n;
    }
    if (sizeof(words) - used < sizeof("]}")) return ZJ_STATUS_ERROR;
    memcpy(words + used, "]}", sizeof("]}"));
    return ZijinAgentSetCommandWords(agent, words);
}

static int matches_event(ZijinAgentEvent event, const char* json) {
    if (!json) return 0;
    if (event == ZJ_EVENT_LISTENING_STARTED) return strcmp(json, "{}") == 0;
    if (event == ZJ_EVENT_WAKE_WORD_DETECTED)
        return strcmp(json, "{\"text\":\"" WAKE_WORD "\"}") == 0;
    if (event != ZJ_EVENT_COMMAND_DETECTED) return 0;
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        char expected[128];
        int n = snprintf(expected, sizeof(expected), "{\"text\":\"%s\",\"command\":\"%s\"}",
                         commands[i], commands[i]);
        if (n > 0 && (size_t)n < sizeof(expected) && strcmp(json, expected) == 0) return 1;
    }
    return 0;
}

static void on_event(ZijinAgent* agent, ZijinAgentEvent event, const char* json, void* user) {
    (void)agent;
    /* 回调内核对文本，只保留事件类型。 */
    ZijinAgentEvent* result = user;
    if (*result != ZJ_STATUS_ERROR) *result = matches_event(event, json) ? event : ZJ_STATUS_ERROR;
}

static int listen_pcm(ZijinAgent* agent, ZijinAgentEvent* event) {
    if (register_commands(agent) != ZJ_STATUS_OK ||
        ZijinAgentStartListening(agent) != ZJ_STATUS_OK ||
        *event != ZJ_EVENT_LISTENING_STARTED) return 1;
    puts("LISTENING");

    int16_t pcm[960];
    float samples[960];
    size_t n;
    while ((n = fread(pcm, sizeof(*pcm), 960, stdin)) != 0) {
        for (size_t i = 0; i < n; ++i) samples[i] = pcm[i] / 32768.0f;
        *event = ZJ_EVENT_UNKNOWN;
        if (ZijinAgentProcessAudio48k(agent, samples, (int32_t)n) != ZJ_STATUS_OK ||
            *event == ZJ_STATUS_ERROR) return 1;
        /* 送音返回后再切换模式，不在回调内调用 SDK。 */
        if (*event == ZJ_EVENT_WAKE_WORD_DETECTED) {
            puts("WAKE");
            if (ZijinAgentSetRecognitionMode(agent, ZJ_RECOGNITION_MODE_COMMAND) != ZJ_STATUS_OK) return 1;
        } else if (*event == ZJ_EVENT_COMMAND_DETECTED) {
            puts("COMMAND");
            if (ZijinAgentSetRecognitionMode(agent, ZJ_RECOGNITION_MODE_WAKE_WORD) != ZJ_STATUS_OK) return 1;
        }
    }
    return ferror(stdin) ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc > 3 || (argc > 1 && argv[1][0] != '/') || (argc > 2 && argv[2][0] != '/')) {
        fputs("用法 v1 [授权目录绝对路径 [缓存目录绝对路径]] < audio.pcm\n", stderr);
        return 2;
    }
    ZijinAgentEvent event = ZJ_EVENT_UNKNOWN;
    ZijinAgentConfigV1 cfg;
    ZijinAgentConfigInitV1(&cfg);
    cfg.standard_wake_word = WAKE_WORD;
    cfg.callback = on_event;
    cfg.user_data = &event;
    if (argc > 1) cfg.data_dir = argv[1];
    if (argc > 2) cfg.cache_dir = argv[2];
    ZijinAgent* agent = ZijinAgentCreateV1(&cfg);
    if (!agent) {
        const char* auth = ZijinAgentGetLastAuthError();
        char code[16];
        snprintf(code, sizeof(code), "%s", auth ? auth : "");
        fputs(strcmp(code, "L2004") == 0 ? "请核对本地授权目录。\n" : "创建失败。\n", stderr);
        return 1;
    }
    int result = listen_pcm(agent, &event);
    ZijinAgentDestroy(agent);
    return result;
}
