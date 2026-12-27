# 安装和编译

[快速入门](quickstart.md) · [授权管理](activation.md) · [部署说明](deployment.md)

## 确认环境

本版面向 ARM64 Linux，参考系统为 Debian 12、glibc 2.36。请先向提供方确认目标设备和系统版本。以下命令用于核对环境。

```bash
uname -m
getconf GNU_LIBC_VERSION
date -u
arecord -l
```

- 使用支持中文的 UTF-8 终端和普通账号。Demo 会禁用进程的核心转储，无法禁用或以 root 运行时会退出。若在未启用图形桌面的开发板外接物理屏幕（原生 `/dev/tty1` 控制台）直接运行，内核默认缺少中文字库会显示菱形乱码且字号较小，请改用 SSH 终端，或按[常见问题](faq.md)安装 `fbterm` 与中文字体（如 `fbterm -s 36`）后再启动。
- 参考系统使用 Bash、GNU coreutils、diffutils、unzip、alsa-utils、ca-certificates、libcurl4、libssl3、libstdc++6 及其系统依赖。请通过系统包管理器补齐。自行编译还需 build-essential，包括支持 C11 的 C 编译器和支持 C++17 的 C++ 编译器。
- 运行终端 Demo 需要可访问的录音设备、挂载的 `/proc` 及可用的 ALSA 工具。使用已有 PCM 文件的 C 示例不依赖麦克风。授权数据目录和缓存目录要求见[部署说明](deployment.md)。

在 Debian 12 上，管理员可按需安装下面的软件包。第一条用于运行和校验，第二条只在编译时需要。安装完成后切回普通账号。

```bash
apt-get install bash coreutils diffutils unzip alsa-utils ca-certificates libcurl4 libssl3 libstdc++6
apt-get install build-essential
```

## 从公开仓库编译

克隆仓库或解压平台源码归档后，在工程根目录运行以下命令。使用普通账号，确认工程目录可写。无需单独下载其他 SDK 文件。

```bash
bash scripts/build.sh
./demo/bin/zijin-demo
```

脚本使用系统的 `gcc` 和 `g++`，也可通过 `CC` 和 `CXX` 指定编译器。成功后生成 `demo/bin/zijin-demo` 和 `examples/bin/v1`。首次激活前请先阅读[授权管理](activation.md)。

## 从完整发行包启动

按[快速入门](quickstart.md)校验后解压到新目录。两个程序已编译好，可直接运行。需要改动示例时，请保留解压原件，在可写副本中执行上面的构建命令。

| 位置 | 内容 |
|---|---|
| `VERSION`、`CHANGELOG.md`、`LICENSE`、`legal/` | 版本、变更、许可范围及相应声明 |
| `docs/`、`scripts/build.sh` | 接入文档和本机构建脚本 |
| `sdk/include/zijinagent/zijin_agent_api.h` | 客户 C 接口 |
| `sdk/lib/`、`sdk/resources/`、`sdk/PAIR.sha256` | 配套动态库、完整资源目录和配套校验值 |
| `demo/`、`examples/v1.c` | 终端 Demo 源码与 C 示例 |
| `model/` | 发行包另提供七份加密资源和索引的副本，内容与 `sdk/resources/` 一致 |
| `RELEASE_MANIFEST.txt` | 发行包中其余文件的 SHA-256 清单 |
| `demo/bin/zijin-demo`、`examples/bin/v1` | 完整发行包自带，仓库中需先构建 |

Demo 默认读取 `sdk/resources/`。接入其他工程可整套使用 `model/`，配置方法见[部署说明](deployment.md)。

每次构建都会核对版本、头文件、库和资源的配套校验值。若不匹配，请重新获取同版完整工程。配套校验用于发现混装，下载时仍需核对可信渠道提供的校验文件。保留许可及声明，使用 SDK 和资源时请遵守适用的商业授权。
