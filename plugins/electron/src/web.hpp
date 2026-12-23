#pragma once
#include "web_package.hpp"

namespace ocha::electron {
using std::string;
using std::string_view;
// A web project can also ship a development launcher for desktop builds.
// Its independent browser entry belongs to the plugin that recognizes it.
inline bool separateExport(const string &root, const playback::json_mini::Value &pack) {
    const auto *dev = pack.get("devDependencies"), *deps = pack.get("dependencies");
    const auto *commands = pack.get("scripts");
    if (!dev || !dev->get("electron") || (deps && deps->get("electron")) || !commands)
        return false;
    auto serve = commands->get("serve");
    if (!serve || serve->str().empty()) return false;
    const auto html = web::readText(root + "index.html", 16u << 20);
    const auto body = web::asciiLower(html);
    return body.find("require(") == body.npos && body.find("window.electron") == body.npos &&
           body.find("ipcrenderer") == body.npos && web::scripts(html, body, root);
}

inline string renderer(const string &root, const string &main) {
    if (!main.ends_with(".js") && !main.ends_with(".cjs") && !main.ends_with(".mjs")) return {};
    string js = web::readText(root + main, 2u << 20);
    if (js.find("BrowserWindow") == js.npos) return {};
    // Match loadFile("page.html") or loadFile(path.join(__dirname, "page.html")).
    auto pos = js.find(".loadFile(");
    if (pos == js.npos) return {};
    string_view args(js.data() + pos + 10, js.size() - pos - 10);
    auto skip = [&] { args.remove_prefix(std::min(args.find_first_not_of(" \t\r\n"), args.size())); };
    auto take = [&](string_view token) {
        skip();
        if (!args.starts_with(token)) return false;
        args.remove_prefix(token.size());
        return true;
    };
    bool joined = take("path.join(") || take("path.resolve(") || take("join(");
    if (joined && (!take("__dirname") || !take(","))) return {};
    string name = joined ? web::directory(main) : "";
    for (int i = 0; i < 8; ++i) {
        skip();
        if (args.empty() || (args.front() != '"' && args.front() != '\'')) return {};
        auto end = args.find(args.front(), 1);
        if (end == args.npos) return {};
        auto part = web::localName(string(args.substr(1, end - 1)));
        if (part.empty()) return {};
        name += part;
        args.remove_prefix(end + 1);
        if (take(")")) return name;
        if (!take(",")) return {};
        if (!joined) return name;
        name += '/';
    }
    return {};
}
} // namespace ocha::electron
using WebPlayer = ocha::web::Desktop<ocha::electron::renderer, ocha::electron::separateExport>;
