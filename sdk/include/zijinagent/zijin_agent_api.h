#ifndef ZIJIN_AGENT_API_H_
#define ZIJIN_AGENT_API_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZijinAgent ZijinAgent;

typedef enum {
    ZJ_EVENT_UNKNOWN = 0,
    ZJ_EVENT_WAKE_WORD_DETECTED = 1,
    ZJ_EVENT_COMMAND_DETECTED = 2,
    ZJ_EVENT_LISTENING_STARTED = 3,
    ZJ_EVENT_CALIBRATION_STEP_DONE = 4,
    ZJ_EVENT_CALIBRATION_FAILED = 5,
    ZJ_EVENT_CALIBRATION_SUCCESS = 6,
    ZJ_STATUS_OK = 100,
    ZJ_STATUS_ERROR = -1,
} ZijinAgentEvent;

typedef enum {
    ZJ_RECOGNITION_MODE_WAKE_WORD = 0,
    ZJ_RECOGNITION_MODE_COMMAND = 1
} ZijinAgentRecognitionMode;

/* 业务与日志回调在调用线程同步执行，创建期间也可能收到日志。通过 user_data
 * 关联实例，agent 可能为 NULL。文本是借用的 UTF-8 字符串，只在回调期间有效。
 * 要延后处理请先复制。回调应尽快返回，不抛异常，不在回调中创建、操作或销毁实例。
 * 同线程重入时创建返回 NULL，操作返回 ZJ_STATUS_ERROR，销毁不执行也不排队。
 *
 * result_json 是 JSON 对象，按事件解析，所有字段值均为字符串。
 * 唤醒含 text，命令含同值的 text 和 command，校准步骤含 step、total 和 text。
 * 监听开始、校准成功或失败返回 {}。执行动作前检查字段及当前注册词。 */
typedef void (*ZijinAgentCallback)(ZijinAgent* agent, ZijinAgentEvent event,
                                   const char* result_json, void* user_data);
typedef void (*ZijinAgentLogCallback)(const char* log_message, void* user_data);

/* 先调用 ZijinAgentConfigInitV1。配置和输入字符串在创建返回后可释放，
 * 回调和 user_data 需保持有效。字符串为以 NUL 结尾的 UTF-8，目录传 NULL 或绝对路径。 */
typedef struct {
    uint32_t struct_size;
    uint32_t abi_version;
    const char* standard_wake_word;  /* 必填，单个唤醒词，不含 / 或中英文逗号。 */
    int32_t num_calibration_samples; /* 正整数，默认 5。 */
    const char* api_key;             /* 复用时传 NULL。仅创建期间借用，返回后由调用方清理。 */
    const char* resource_dir;        /* 默认相对 libzijinagent.so 所在目录的 ../resources。 */
    const char* data_dir;            /* 授权数据目录，默认按当前用户环境选择。 */
    const char* cache_dir;           /* 已存在的可写缓存父目录，传不含符号链接的真实路径，默认 /tmp。 */
    ZijinAgentCallback callback;
    ZijinAgentLogCallback log_callback;
    void* user_data;                 /* 在回调结束和实例销毁前保持有效。 */
} ZijinAgentConfigV1;

#define ZIJIN_AGENT_ABI_V1 1u

static inline void ZijinAgentConfigInitV1(ZijinAgentConfigV1* config) {
    const ZijinAgentConfigV1 defaults = {
        sizeof(ZijinAgentConfigV1), ZIJIN_AGENT_ABI_V1, 0, 5, 0, 0, 0, 0, 0, 0, 0
    };
    if (config) *config = defaults;
}

/* V1 按单实例、单线程串行调用接入。未承诺多实例或并发调用。
 * 仅非 NULL 句柄表示创建成功。失败时在原调用线程立即查询并复制授权码。
 * 返回的指针由 SDK 管理，再次查询或线程退出后不可依赖。
 * 授权码不代表操作状态，配置错误也可能返回空句柄和 "OK"。 */
ZijinAgent* ZijinAgentCreateV1(const ZijinAgentConfigV1* config);
const char* ZijinAgentGetLastAuthError(void);

/* 操作成功返回 ZJ_STATUS_OK，失败返回 ZJ_STATUS_ERROR。
 * 例如 {"commands":["打开空调","关闭空调"]}。传非空字符串数组，同词去重。
 * 整表替换，失败保留旧表。输入 JSON 仅借用至本次调用返回。 */
int32_t ZijinAgentSetCommandWords(ZijinAgent* agent, const char* command_words_json);
/* 默认唤醒模式。等送音调用成功返回后再根据事件切换。 */
int32_t ZijinAgentSetRecognitionMode(ZijinAgent* agent, ZijinAgentRecognitionMode mode);
/* OneShot 默认关闭。开启时由 SDK 切换，和应用自行切换模式的单轮对话分开使用。 */
int32_t ZijinAgentSetOneShotMode(ZijinAgent* agent, bool enable);
/* 从空闲状态开始监听。重复启动请先 Reset。 */
int32_t ZijinAgentStartListening(ZijinAgent* agent);
/* 仅在监听或校准期间送音。单声道归一化 float PCM，样本必须为有限值。
 * 长度为正样本数，缓冲区在本次调用返回后即可复用。建议每次 20 ms。
 * 送音失败时丢弃本次事件，停止送音并 Reset 或销毁重建。 */
/* 16 kHz，20 ms 为 320 个样本。 */
int32_t ZijinAgentProcessAudio(ZijinAgent* agent, const float* samples, int32_t num_samples);
/* 48 kHz，20 ms 为 960 个样本，每次最多 1920 个。 */
int32_t ZijinAgentProcessAudio48k(ZijinAgent* agent, const float* samples_48k, int32_t num_samples_48k);
/* 从空闲状态开始校准。每段先送音，再调用 StopCurrentRecording 结束该段。
 * 校准成功回到空闲。中途取消用 Reset 恢复原唤醒词。 */
int32_t ZijinAgentStartCalibration(ZijinAgent* agent);
int32_t ZijinAgentStopCurrentRecording(ZijinAgent* agent);
/* 成功后回到空闲，保留命令表、当前识别模式和 OneShot 设置。需重新启动监听。 */
int32_t ZijinAgentReset(ZijinAgent* agent);
/* 停止采集和送音，等待所有调用及回调返回后销毁一次，随后释放 user_data。
 * NULL 可安全传入。已销毁的句柄不可再用。 */
void ZijinAgentDestroy(ZijinAgent* agent);

#ifdef __cplusplus
}
#endif

#endif /* ZIJIN_AGENT_API_H_ */
