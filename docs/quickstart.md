# 快速入门：5 分钟体验离线语音 & 写出第一个语音程序

[返回首页](../README.md) · [安装和编译](installation.md) · [V1 接口与选词规范](api.md)

本指南提供两条极速路径：**前 2 步带你 5 分钟在开发板上直接体验离线唤醒与命令控制**；**第 3、4 步带你 5 分钟编译并跑通第一个 C 语言离线语音识别程序**。

---

## 1. 准备程序（1 分钟）

- **克隆公开仓库的用户**：先按[安装说明](installation.md)确认已装 `gcc`/`g++`，在 Linux ARM64 工程根目录执行 `bash scripts/build.sh`，随后直接跳到第 2 步。
- **下载 Releases 完整发行包的用户**：将同一版本的 `ZijinAgent-Linux-SDK-<版本>.zip` 和同名 `.zip.sha256` 放入 ARM64 Linux 上的空目录，执行以下 Bash 命令校验：

```bash
sha256sum -c ZijinAgent-Linux-SDK-*.zip.sha256
```

确认显示 `OK` 且当前尚无同名解压目录后，解压并核对文件完整性、架构与录音声卡（后文相对路径均从工程根目录计算）：

```bash
unzip ZijinAgent-Linux-SDK-*.zip
cd ZijinAgent-Linux-SDK-*/
sha256sum -c --quiet RELEASE_MANIFEST.txt
cat VERSION
uname -m
arecord -l
```

清单校验成功时没有任何输出；若报错请停止运行并重新核对下载文件。确认 `uname -m` 为 `aarch64`，且 `arecord -l` 中存在支持设备 0 的录音声卡。

---

## 2. 5 分钟极速体验离线唤醒与命令控制

使用能访问声卡的普通账号。若在开发板外接物理屏幕（无图形桌面的原生控制台）直接操作出现菱形字符或字号过小，请改用 SSH UTF-8 终端或按[常见问题](faq.md)通过 `fbterm -s 36` 启动大字号中文终端。首次使用请先阅读[设备绑定及额度](activation.md)，按场景二选一启动：

- **首次激活或使用默认授权目录**：运行 `./demo/bin/zijin-demo`。仅在确认需要联网激活或恢复时，才在私密交互终端按不回显提示输入 `1` 与凭据。
- **已有指定授权目录**：事先将 `DATA_DIR` 设为原授权目录的绝对路径，运行 `./demo/bin/zijin-demo --data-dir "$DATA_DIR"`（仅尝试离线复用）。

如有多张声卡，可在末尾追加 `--mic 2`（将 `2` 替换为 `arecord -l` 中的实际声卡编号）。加载完成后按下表直接开口体验：

| 屏幕提示 | 你说的话 | 预期结果 |
|---|---|---|
| `现在请说“小福小福”` | **小福小福** | 显示“唤醒成功”和“我在” |
| `请说命令` | **打开空调** | 显示识别结果与“模拟空调 关 → 开”，随后回到等待唤醒 |

### 现场定制你的专属唤醒词与命令词

无需改代码或重训模型，直接在运行中的终端按 **回车键** 打开交互菜单即可现场定制：

1. **体验换唤醒词**：输入 `1` 回车 → 输入 `2` 切换为预设“**云端精灵**”（或选 `1`“**智能管家**”，也可直接输入 4–6 字自定义中文词如“你好紫金”），等待引擎自动重建后即可用新词唤醒。
2. **体验改命令词与免唤醒试说**：输入 `2` 回车 → 输入编号替换原有命令，或输入 `A` 新增自定义命令（单次启用总数需少于 200 条），确认后立即进入 **15 秒免唤醒试说窗口**，直接说出新命令即可验证识别效果。
3. **体验三种交互模式**：输入 `3` 回车 → 自由切换 `1` 连续唤醒、`2` 单轮对话、`3` 一唤醒多指令；测试完毕输入 `Q` 回车退出。若想修改 Demo 默认词表并固化到程序中，可编辑 [terminal_menu.h](../demo/terminal_menu.h) 后执行 `bash scripts/build.sh` 重编。声学选词建议详见 [V1 接口与选词规范](api.md)，启动异常请查[错误码](error-codes.md)。

---

## 3. 5 分钟写出第一个 C 语言离线语音程序

仓库自带不足百行的纯 C 最小示例 [examples/v1.c](../examples/v1.c)，演示了从头文件接入、注册命令词到送入音频流并响应唤醒/指令事件的完整闭环。

将 [V1 头文件](../sdk/include/zijinagent/zijin_agent_api.h) 所在的 `sdk/include` 加入头文件搜索路径（`#include <zijinagent/zijin_agent_api.h>`），链接目录指向 `sdk/lib` 并直接链接 `-lzijinagent`。在包根目录执行以下两条命令即可编译出你的第一个离线语音程序 `build/pcm-client`：

```bash
mkdir -p build
cc -std=c11 -Isdk/include examples/v1.c -Lsdk/lib -Wl,-rpath-link,sdk/lib \
  '-Wl,-rpath,$ORIGIN/../sdk/lib' -lzijinagent -o build/pcm-client
```

上述运行期库搜索路径适用于 `build/pcm-client` 这一目录层级（部署目录变化时按[部署说明](deployment.md)调整相对路径）。在已激活的设备上准备一段 [48 kHz 单声道 S16_LE 裸 PCM 音频](audio.md)（如 `speech.pcm`），即可直接回放识别：

```bash
./build/pcm-client < speech.pcm
```

若使用自定义授权目录，运行 `./build/pcm-client "$DATA_DIR" < speech.pcm`（仅离线复用本地授权）。程序启动打印 `LISTENING`，识别到唤醒词与已注册命令词时依次输出 `WAKE`、`COMMAND`。

---

## 4. 接入自有工程的四步标准流程

1. **初始化与创建**：调用 `ZijinAgentConfigInitV1` 初始化配置，填入 1 个中文唤醒词（建议 4–6 字）、事件回调和上下文指针；调用 `ZijinAgentCreateV1` 获取实例句柄，若返回空句柄则立即在同一线程调用 `ZijinAgentGetLastAuthError` 复制公开错误码并终止后续流程。
2. **注册词表与启动监听**：调用 `ZijinAgentSetCommandWords` 传入当前场景命令词 JSON（少于 200 条），再调用 `ZijinAgentStartListening`。所有状态接口均以 `ZJ_STATUS_OK`（`100`）代表成功，切勿用 `0` 判断成功。
3. **持续送音与模式流转**：按采集采样率选择 `16 kHz` 或 `48 kHz` 接口持续送入单声道归一化浮点 PCM；回调内仅复制并保存必要事件文本，等当次送音调用成功返回后，再根据事件切换唤醒/命令模式并执行已注册的业务动作。
4. **安全停止与释放**：退出或不可恢复异常时，先停止音频采集与送音，等待所有 SDK 调用及回调返回后执行一次 `ZijinAgentDestroy`，最后释放上下文资源。

完整代码实现请对照 [examples/v1.c](../examples/v1.c) 的 `main`、`listen_pcm` 与 `on_event`；批量量产声学设计及动态词表规范请阅读 [V1 接口与选词规范](api.md)。
