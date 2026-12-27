#!/usr/bin/env bash
# Native Linux ARM64 build. Both programs use only the V1 header and business library.
set -euo pipefail
export LC_ALL=C
unset CDPATH
shopt -s dotglob

mismatch() {
    echo '版本或文件不匹配，请重新获取同版完整仓库或发行包。' >&2
    exit 1
}

header=sdk/include/zijinagent/zijin_agent_api.h
receipt=sdk/PAIR.sha256
check_sdk() (
    cd -- "$1" || mismatch
    for dir in sdk sdk/include sdk/include/zijinagent sdk/lib sdk/resources; do
        [[ -d $dir && ! -L $dir ]] || mismatch
    done
    files=(VERSION "$header" sdk/lib/* sdk/resources/*)
    for file in "$receipt" "${files[@]}"; do
        [[ -f $file && -s $file && ! -L $file ]] || mismatch
    done
    sha256sum "${files[@]}" | sha256sum | cut -d' ' -f1 | cmp -s - "$receipt" || mismatch
)

if (( $# )); then
    echo '请在工程根目录运行 bash scripts/build.sh。' >&2
    exit 1
fi
cd -P -- "$(dirname -- "$0")/.."
if [[ $(uname -s) != Linux || $(uname -m) != aarch64 ]]; then
    echo '请在 ARM64 Linux 环境中构建。' >&2
    exit 1
fi
if [[ ! -r $header || ! -f sdk/lib/libzijinagent.so ]]; then
    echo '缺少配套 SDK，请检查仓库或发行包中 sdk/ 目录是否完整。' >&2
    exit 1
fi
check_sdk .

mkdir -p demo/bin examples/bin
work=$(mktemp -d)
trap 'rm -f -- "$work/exports.map" "$work/zijin-demo" "$work/v1"; rmdir -- "$work"' EXIT
printf '{ local: *; };\n' > "$work/exports.map"
flags=(-O2 -fPIE -pie -Wall -Wextra -Isdk/include)
link=(-Lsdk/lib -Wl,-rpath-link,sdk/lib -lzijinagent
      '-Wl,--enable-new-dtags,-rpath,$ORIGIN/../../sdk/lib'
      -Wl,-z,now,-z,relro,-z,noexecstack "-Wl,--version-script=$work/exports.map")
"${CXX:-g++}" -std=c++17 "${flags[@]}" demo/demo.cpp "${link[@]}" -o "$work/zijin-demo"
"${CC:-gcc}" -std=c11 "${flags[@]}" examples/v1.c "${link[@]}" -o "$work/v1"
install -m 755 "$work/zijin-demo" demo/bin/zijin-demo
install -m 755 "$work/v1" examples/bin/v1
echo '已生成 demo/bin/zijin-demo 和 examples/bin/v1。'
