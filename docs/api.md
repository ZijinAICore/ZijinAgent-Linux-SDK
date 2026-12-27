# Linux V1 C 接口

[客户头文件](../sdk/include/zijinagent/zijin_agent_api.h) · [最小 C 示例](../examples/v1.c) · [音频输入](audio.md) · [错误码](error-codes.md)

## 配置与创建

按单实例、单线程串行调用接入。创建配置时先调用 `ZijinAgentConfigInitV1(&cfg)`，它会填写 `struct_size`、`abi_version` 及默认值。请使用配套头文件，保留这两个字段的初始化结果。

| 字段 | 填写方式 |
|---|---|
| `standard_wake_word` | 必填，一个可用的中文唤醒词（建议 4–6 个汉字）。用 `/`、`,` 或 `，` 连接多个词会创建失败 |
| `num_calibration_samples` | 正整数，默认 5 |
| `api_key` | 默认 NULL，复用本地授权。需要联网时遵循[激活流程](activation.md) |
| `resource_dir`、`data_dir`、`cache_dir` | 传 NULL 使用默认位置，或分别传入[符合要求的绝对路径](deployment.md) |
| `callback`、`log_callback` | 业务事件回调和可选日志回调。创建期间可能收到日志 |
| `user_data` | 回调上下文，保持有效直至所有回调结束且实例已销毁 |

输入字符串使用以 NUL 结尾的 UTF-8。`ZijinAgentCreateV1(&cfg)` 返回后可释放配置及其输入字符串。只有非空的 `ZijinAgent*` 表示成功。空句柄时在原调用线程立即调用 `ZijinAgentGetLastAuthError()` 并复制返回文本。该指针由 SDK 管理，不要释放，也不要跨下一次查询或线程退出继续使用。授权码为 `OK` 时仍可能因配置错误创建失败。

## 注册词表与开始监听

以下返回整数状态的接口均以 `ZJ_STATUS_OK`（100）表示成功，`ZJ_STATUS_ERROR`（-1）表示失败。逐次检查结果，任何一步失败都不要继续正常流程。

1. `ZijinAgentSetCommandWords` 接收一个 JSON 字符串，示例如下。

   ```json
   {"commands":["打开空调","关闭空调"]}
   ```

   `commands` 为非空字符串数组（单次启用需少于 200 条），元素不得为空，不含斜杠、空格、制表符、换行或 NUL。使用可识别的中文词。重复词会去重，每次调用替换整张表，失败时保留旧表。输入缓冲区在调用返回后可复用。
2. 默认模式为 `ZJ_RECOGNITION_MODE_WAKE_WORD`。如需应用自行控制，保持 `ZijinAgentSetOneShotMode(agent, false)`。从空闲状态调用 `ZijinAgentStartListening`，收到监听开始事件后确认调用成功。
3. 用 `ZijinAgentProcessAudio` 送 16 kHz 或用 `ZijinAgentProcessAudio48k` 送 48 kHz。一次只走一种采样率。见[块大小和转换规则](audio.md)。
4. 每次送音返回成功后再处理该次事件。唤醒后用 `ZijinAgentSetRecognitionMode` 切到 `ZJ_RECOGNITION_MODE_COMMAND`，命令完成后按业务需要切回唤醒模式。切换模式后继续送音，无需再次启动监听。

`ZijinAgentSetOneShotMode(agent, true)` 让 SDK 负责唤醒与命令的模式切换。使用此选项时不要再按上面的手动流程切换。[终端 Demo](../demo/demo.cpp) 的三种交互由应用管理，均关闭 OneShot。

## 事件与回调

业务回调签名为 `void (ZijinAgent*, ZijinAgentEvent, const char*, void*)`，后两个参数为 JSON 字符串和上下文。事件 JSON 顶层为对象，字段值均为字符串。

| 事件 | 值 | JSON 示例或字段 |
|---|---:|---|
| `ZJ_EVENT_UNKNOWN` | 0 | 未知事件，不执行动作 |
| `ZJ_EVENT_WAKE_WORD_DETECTED` | 1 | `{"text":"小福小福"}` |
| `ZJ_EVENT_COMMAND_DETECTED` | 2 | `{"text":"打开空调","command":"打开空调"}` |
| `ZJ_EVENT_LISTENING_STARTED` | 3 | `{}` |
| `ZJ_EVENT_CALIBRATION_STEP_DONE` | 4 | `step`、`total`、`text`，前两项也是字符串 |
| `ZJ_EVENT_CALIBRATION_FAILED` | 5 | `{}` |
| `ZJ_EVENT_CALIBRATION_SUCCESS` | 6 | `{}` |

- 业务和日志回调都在当前调用线程同步执行。回调中的实例参数可能为 NULL，请用 `user_data` 关联上下文。文本仅在回调期间有效，需要延后处理时先复制。
- 回调应尽快返回，不能抛出异常或重入 SDK。同线程回调内创建会返回 NULL，操作返回错误，销毁不执行且不会延后执行。
- 动态内容请用 JSON 解析器，核对事件、字段类型、唤醒词和当前注册的命令。命令的 `text` 与 `command` 应相同。解析失败、内容不符或送音失败时丢弃对应事件。C 示例只匹配配套版本固定词表的紧凑输出。

## 校准、重置与销毁

可选校准从空闲状态调用 `ZijinAgentStartCalibration`。每段先送音，再调用 `ZijinAgentStopCurrentRecording` 结束当前段，空段会失败。按校准事件跟进进度。成功后回到空闲，再启动监听。中途取消可调用 `ZijinAgentReset` 恢复原唤醒词。

重复启动前先停止送音并调用 `ZijinAgentReset`。重置成功后回到空闲，保留命令表、当前识别模式和 OneShot 设置。希望重新等唤醒时应明确切回唤醒模式，再调用 `ZijinAgentStartListening`。

退出或不可恢复的失败时，停止采集和送音，等所有调用与回调返回后在外层调用一次 `ZijinAgentDestroy`，再释放 `user_data`。NULL 可安全传入。销毁后的句柄不得再用。更换唤醒词时按上述顺序释放原实例，使用新词重新创建并注册命令。

## 唤醒词与命令词定制规范（边界与声学建议）

SDK 支持免训练自定义中文唤醒词与动态命令词，无需更换或重编模型资源即可实时调整词表。

### 1. 修改方式对比

- **终端 Demo 默认值与运行期定制**：运行中按回车打开菜单，选 `1` 换唤醒词（内置预设“智能管家”“云端精灵”或直接输入中文），选 `2` 增删改命令词；如需修改 Demo 启动默认词表，编辑 [terminal_menu.h](../demo/terminal_menu.h) 中的 `Settings` 结构体并运行 `bash scripts/build.sh` 重新编译。
- **自有应用代码定制**：唤醒词通过 `ZijinAgentConfigV1.standard_wake_word` 在创建实例时指定（运行中换唤醒词需先销毁旧实例再重新 `ZijinAgentCreateV1`）；命令词通过 `ZijinAgentSetCommandWords` 动态更新，支持随业务页面或设备状态在运行期热切换不同场景词表。

### 2. 格式边界与数量规模

| 维度 | 唤醒词规范 | 命令词规范 |
|---|---|---|
| **同时启用数量** | Linux V1 单实例固定 **1 个**（不支持 `/` 或逗号分隔多词） | 单次注册 **少于 200 条**（建议按业务场景拆分，单场景 **10–50 条** 识别率与资源开销最优） |
| **推荐字数** | **4–6 个简体中文汉字**（如“小福小福”“云端精灵”“智能管家”） | **2–8 个简体中文汉字**，优先 **3–6 字** 动宾短语（如“打开空调”“调高亮度”） |
| **字符限制** | 纯中文汉字，不含空格、标点、英文字母、数字或控制字符 | 纯中文汉字，数组非空，单条不含斜杠、空白符或 NUL |

### 3. 离线声学选词推荐准则

参考行业通用离线语音声学选词经验，设计产品词表时建议遵循以下四条原则，并在目标硬件与真实噪声环境下实测确认：

1. **音节清晰饱满、声韵调交替**：优先选用开口度大、元音响度高的音节（如含 `a`、`o`、`ai`、`ao`、`ang`、`ing`、`uan`），声母兼顾塞音/塞擦音与响音交替，声调有明显抑扬起伏，避免叠字轻声或全同调平铺。
2. **远离高频日常口语**：唤醒词应避免“你好”“早上好”“知道了”“没问题”等高频聊天短语，优先采用品牌特征词或专属组合词（如“你好紫金”“云端精灵”），显著降低环境人声误唤醒。
3. **规避弱化尾音与易混音堆叠**：避免把“呀”“吧”“呢”“了”等轻声虚词作为唯一区分特征；避免整词堆叠南北方口音易混淆的平翘舌（`z/c/s` 与 `zh/ch/sh`）或前后鼻音（`in/ing`、`en/eng`）。
4. **同场景指令拉开声学距离**：同一词表内避免同音词、近音词或仅单字微差（例如将易混的“打开灯 / 打开风”优化为“打开客厅灯 / 开启电风扇”），同时避免过短的 1–2 字指令成为长指令的前缀。
