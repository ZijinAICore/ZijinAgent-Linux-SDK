#pragma once

#include <cstring>
#include <string_view>

namespace auth {

struct Error {
    std::string_view code;
    std::string_view hint;
};

// Return only local literals. Never retain or print the SDK's thread-local text.
inline Error error(const char *raw, bool with_key = false) {
    static constexpr Error errors[] = {
        {"L2001", "授权格式异常，请保留原授权并联系技术支持。"},
        {"L2002", "授权内容无效，请核对原授权文件。"},
        {"L2003", "请检查网络、系统时间和 CA 证书。激活结果待确认，请勿反复提交。"},
        {"L2004", "请核对原授权目录和上次激活结果。本次没有发起激活。"},
        {"L2005", "无法确认授权结果，请保留原授权并联系技术支持。"},
        {"L2006", "设备额度不足，请核对可用额度。"},
        {"L2007", "试用授权已到期，请核对系统时间和授权有效期。"},
        {"L2008", "请核对系统时间和授权生效时间。"},
        {"L2009", "授权已到期，请核对有效期。"},
        {"L2010", "授权已被撤销，请联系技术支持。"},
        {"L2011", "授权校验失败，请保留原授权并联系技术支持。"},
        {"L2101", "无法确认设备信息，请检查设备兼容性和读取权限。"},
        {"L2102", "授权与本机不匹配，请核对原授权。"},
        {"L2103", "需要恢复原授权，请联系技术支持。"},
        {"L2104", "请检查授权目录、归属和读写权限。再次提交前请核对上次激活结果。"},
    };
    if (raw) {
        // OK does not imply that creation succeeded.
        if (!std::strcmp(raw, "OK")) return {"", "请检查配置、模型资源和缓存目录。"};
        if (with_key && !std::strcmp(raw, "L2004"))
            return {"L2004", "请检查凭据和产品权限，请勿反复提交。"};
        for (const auto &entry : errors)
            if (!std::strcmp(raw, entry.code.data())) return entry;
    }
    return {"L2999", "请检查配置、模型资源和缓存目录，保留原授权。"};
}

}  // namespace auth
