#pragma once
#include "formats.hpp"
#include "web_support.hpp"
#include "json_mini.hpp"

namespace ocha::web {
inline string localName(string name) {
    while (name.starts_with("./")) name.erase(0, 2);
    return relative(name) ? name : "";
}
inline string directory(const string &path) {
    return path.substr(0, path.rfind('/') + 1);
}

// Read only package metadata and literal renderer paths. The desktop bootstrap
// and Node modules are never executed by the host.
template <auto resolve, auto separateExport = nullptr>
struct Desktop {
    static int onParse(ocha_session h) {
        string manifest = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!relative(manifest)) return OCHA_INDEX_ONLY;
        string root = string(ocha_data_dir(h)) + "/" + directory(manifest);
        auto json = readText(string(ocha_data_dir(h)) + "/" + manifest, 1u << 20);
        playback::json_mini::Value pack;
        if (!playback::json_mini::parse(json, pack) || !pack.get("main") || !pack.get("name"))
            return ocha_index_only(h, "应用清单缺少有效的名称或入口");
        auto main = localName(pack.get("main")->str());
        auto page = main.empty() ? string{} : localName(resolve(root, main));
        if constexpr (separateExport != nullptr) {
            // An explicit renderer keeps ownership, including missing dependencies.
            if (page.empty() && !main.empty() && separateExport(root, pack)) return OCHA_DECLINED;
        }
        if (!ocha_has_capability(h, OCHA_CAP_LOCAL_WEB))
            return ocha_index_only(h, "需要可独立运行的本地网页及配套脚本");
        auto lower = asciiLower(page);
        if (!lower.ends_with(".html") && !lower.ends_with(".htm"))
            return ocha_index_only(h, "未找到可直接打开的本地 HTML 页面");
        auto html = readText(root + page, 16u << 20);
        auto body = asciiLower(html);
        if (body.find("require(") != body.npos ||
            body.find("window.electron") != body.npos || body.find("ipcrenderer") != body.npos ||
            !scripts(html, body, root + directory(page)))
            return ocha_index_only(h, "页面缺少本地脚本或依赖桌面接口");
        return launch(h, directory(manifest) + page) ? OCHA_READY : -1;
    }
    static int onStart(ocha_session h, ocha_event) {
        return ocha_notify(h, OCHA_NOTICE_OPEN_WEB, ocha_get(h, OCHA_FIELD_ENTRY));
    }
};
} // namespace ocha::web
