#pragma once
#include "runtime/native_output.hpp"
#include "mission.hpp"
#include <deque>
namespace cryengine {
// FlowGraph node contracts: CryFlowGraph/FlowSystem/Nodes, FlowInputNode,
// FlowHUDNodes and FlowLogicNodes. Edges activate the destination input port.
struct Link {
    size_t node;
    string from, to;
};
struct Node {
    enum Kind { Start, Key, Once, Gate, Display } kind = Start;
    vector<Link> links;
    string value;
    bool initial = false, center = false;
    float duration = 0, x = 0, y = 0, size = 0;
    u32 color = 0xffffffff;
    bool configure(const string &name, const Tag &props) {
        if (name == "Game:Start")
            return props.flag("InGame", true, initial);
        if (name == "Debug:InputKey") {
            kind = Key;
            initial = true;
            value = lower(props.value("Key"));
            return !value.empty() && props.value("NonDevMode") == "1";
        }
        if (name == "Logic:Once") {
            kind = Once;
            return true;
        }
        if (name == "Logic:Gate") {
            kind = Gate;
            return props.flag("Closed", false, initial);
        }
        if (name != "Debug:DisplayMessage")
            return false;
        kind = Display;
        value = props.value("message");
        if (value.empty() || !props.flag("centered", false, center) ||
            !props.number("DisplayTime", 0, 3600, duration) || !props.number("posX", 50, 1280, x) ||
            !props.number("posY", 50, 720, y) || !props.number("fontSize", 2, 10, size) || !size)
            return false;
        if (x < 1)
            x *= 1280;
        if (y < 1)
            y *= 720;
        auto rgb = props.value("clr_Color", "1,1,1");
        color = 0xff000000;
        for (int i = 0; i < 3; ++i) {
            char *end = nullptr;
            float channel = strtof(rgb.c_str(), &end);
            if (end == rgb.data() || !(channel >= 0 && channel <= 1) ||
                (i < 2 ? *end != ',' : *end != '\0'))
                return false;
            color |= u32(lroundf(channel * 255)) << (16 - 8 * i);
            if (i < 2)
                rgb = end + 1;
        }
        return true;
    }
    bool output(const string &p) const {
        if (kind == Key)
            return p == "Pressed" || p == "Released";
        if (kind == Start)
            return p == "output";
        if (kind == Display)
            return p == "Show" || p == "Hide";
        return p == "Out";
    }
    bool input(const string &p) const {
        if (kind == Key)
            return p == "Enable" || p == "Disable";
        if (kind == Once)
            return p == "Reset" ||
                   (p.size() == 6 && p.starts_with("Input") && p.back() >= '1' && p.back() <= '6');
        if (kind == Gate)
            return p == "In" || p == "Open" || p == "Close";
        return kind == Display && (p == "Show" || p == "Hide");
    }
};
struct Flag {
    u32 active = 0;
    float remaining = 0;
};
struct Progress {
    u32 signature = 0;
    array<Flag, 128> flags{};
};
struct Graph {
    vector<Node> nodes;
    map<string, string> keys;
    Progress boot;
    static string binding(const string &key) {
        if (key == "up" || key == "down" || key == "left" || key == "right") {
            string code = "Arrow" + key;
            code[5] = char(code[5] - 32);
            return code;
        }
        if (key == "enter")
            return "Enter";
        if (key == "space")
            return "Space";
        if (key.size() == 1 && key[0] >= 'a' && key[0] <= 'z')
            return "Key" + string(1, char(key[0] - 32));
        return {};
    }
    bool build(const Tag &graph) {
        bool enabled;
        if (!graph.flag("enabled", true, enabled) || !enabled || graph.children.size() != 2 ||
            graph.children[0].name != "Nodes" || graph.children[1].name != "Edges")
            return false;
        map<int, size_t> index;
        for (auto &node : graph.children[0].children) {
            int id;
            if (nodes.size() >= 128 || node.name != "Node" || !node.id("Id", id) ||
                !index.emplace(id, nodes.size()).second || node.children.size() != 1 ||
                node.children[0].name != "Inputs" || !node.children[0].children.empty())
                return false;
            auto &n = nodes.emplace_back();
            if (!n.configure(node.value("Class"), node.children[0]))
                return false;
            if (n.kind == Node::Key) {
                auto code = binding(n.value);
                if (code.empty() || keys.size() >= 24)
                    return false;
                keys[n.value] = code;
            }
            boot.flags[nodes.size() - 1].active = n.initial;
        }
        for (auto &edge : graph.children[1].children) {
            int from, to;
            if (edge.name != "Edge" || !edge.children.empty() ||
                !edge.flag("enabled", true, enabled))
                return false;
            if (!enabled)
                continue;
            if (!edge.id("nodeOut", from) || !edge.id("nodeIn", to) || !index.contains(from) ||
                !index.contains(to))
                return false;
            auto &n = nodes[index[from]];
            Link link{index[to], edge.value("portOut"), edge.value("portIn")};
            if (!n.output(link.from) || !nodes[link.node].input(link.to))
                return false;
            n.links.push_back(std::move(link));
        }
        return true;
    }
    bool parse(const Bytes &b) {
        if (b.empty())
            return false;
        Xml xml{{reinterpret_cast<const char *>(b.data()), b.size()}};
        Tag mission;
        if (!xml.document(mission) || mission.name != "Mission" ||
            !mission.value("Script").empty() || mission.children.size() != 1 ||
            mission.children[0].name != "Objects")
            return false;
        for (auto &entity : mission.children[0].children) {
            if (entity.name != "Entity" || entity.value("EntityClass") != "FlowgraphEntity")
                return false;
            for (auto &part : entity.children) {
                if (part.name == "Properties" && part.children.empty())
                    continue;
                if (part.name != "FlowGraph" || !build(part))
                    return false;
            }
        }
        // Bound fan-out before accepting the mission. Reject feedback loops.
        vector<int> cost(nodes.size());
        auto walk = [&](auto &&self, size_t i) -> int {
            if (cost[i])
                return cost[i];
            cost[i] = -1;
            int n = 1;
            for (auto &link : nodes[i].links) {
                int more = self(self, link.node);
                if (more < 0 || (n += more) > 1024)
                    return -1;
            }
            return cost[i] = n;
        };
        bool keyPath = false;
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (walk(walk, i) < 0)
                return false;
            if (nodes[i].kind == Node::Key && !nodes[i].links.empty())
                keyPath = true;
        }
        if (!keyPath)
            return false;
        boot.signature = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].kind == Node::Start && nodes[i].initial)
                send(boot, i, "output");
        bool visible = false;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].kind == Node::Display && boot.flags[i].active)
                visible = true;
        if (!visible)
            return false;
        // Discover a visible change even if the first input only opens a gate.
        auto flags = [&](const Progress &p) {
            array<u64, 2> bits{};
            for (size_t i = 0; i < nodes.size(); ++i)
                bits[i / 64] |= u64(p.flags[i].active) << (i % 64);
            return bits;
        };
        set<array<u64, 2>> seen{flags(boot)};
        deque<Progress> queue{boot};
        unsigned budget = 1024;
        while (!queue.empty()) {
            auto current = queue.front();
            queue.pop_front();
            for (auto &[key, code] : keys) {
                if (!budget--)
                    return false;
                auto trial = current;
                for (auto port : {"Pressed", "Released"}) {
                    fire(trial, key, port);
                    for (size_t i = 0; i < nodes.size(); ++i)
                        if (nodes[i].kind == Node::Display &&
                            trial.flags[i].active != boot.flags[i].active)
                            return true;
                }
                if (seen.insert(flags(trial)).second)
                    queue.push_back(trial);
            }
        }
        return false;
    }
    void send(Progress &p, size_t src, string_view port) const {
        deque<const Link *> queue;
        auto emit = [&](size_t id, string_view output) {
            for (auto &link : nodes[id].links)
                if (link.from == output)
                    queue.push_back(&link);
        };
        emit(src, port);
        while (!queue.empty()) {
            auto &link = *queue.front();
            queue.pop_front();
            auto i = link.node;
            auto &flag = p.flags[i];
            auto &in = link.to;
            switch (nodes[i].kind) {
            case Node::Key:
                flag.active = in == "Enable";
                break;
            case Node::Gate:
                if (in == "In") {
                    if (!flag.active)
                        emit(i, "Out");
                } else
                    flag.active = in == "Close";
                break;
            case Node::Once:
                if (in == "Reset")
                    flag.active = false;
                else if (!flag.active) {
                    flag.active = true;
                    emit(i, "Out");
                }
                break;
            case Node::Display:
                if (in == "Show") {
                    flag.active = 1;
                    flag.remaining = nodes[i].duration;
                    emit(i, "Show");
                } else if (flag.active) {
                    flag = {};
                    emit(i, "Hide");
                }
                break;
            default:
                break;
            }
        }
    }
    void fire(Progress &p, const string &key, string_view port) const {
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].kind == Node::Key && nodes[i].value == key && p.flags[i].active)
                send(p, i, port);
    }
};
struct Runtime {
    Graph graph;
    Progress progress;
    ocha::runtime::Output out;
    bool paused = false;
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".xml"))
            return ocha_index_only(env, "CryEngine 配置需要原始 XML 任务");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        auto files = ocha_list_files(env, ".xml");
        char f[1025];
        while (ocha_next_path(&files, f, sizeof(f)) > 0)
            if (entry != f && lower(f).starts_with(lower(base) + "mission_"))
                return ocha_index_only(env, "有多个 CryEngine 任务入口");
        string path = string(ocha_data_dir(env)) + "/" + entry;
        auto n = fileSize(path);
        graph = {};
        if (!n || n > 4u << 20 || !graph.parse(Entry{path, 0, u32(n)}.read()))
            return ocha_index_only(env,
                                   "需要独立的 CryEngine 文字任务，包含按键和可执行的显示节点");
        ocha_set(env, OCHA_FIELD_RUNTIME, "CryEngine Mission FlowGraph");
        return OCHA_READY;
    }
    int draw(ocha_session env) {
        out.present();
        bool timed = false;
        for (size_t i = 0; i < graph.nodes.size(); ++i) {
            auto &n = graph.nodes[i];
            auto &state = progress.flags[i];
            if (n.kind != Node::Display || !state.active)
                continue;
            timed |= state.remaining > 0;
            ocha_draw_text(env, n.center, n.x, n.y, n.size * 12, 1280 - n.x, n.color,
                           n.value.c_str());
        }
        return ocha_request_frames(env, timed && !paused);
    }
    int onStart(ocha_session env, ocha_event) {
        paused = false;
        progress = graph.boot;
        vector<OchaControl> buttons;
        int k = 30;
        for (auto &[key, code] : graph.keys) {
            ocha_input(env, k, OCHA_DEV_KEY, code.c_str(), key.c_str());
            buttons.push_back(ocha_button(k++, key.c_str()));
        }
        ocha_input(env, 8, OCHA_DEV_KEY, "F5", "快存");
        ocha_input(env, 9, OCHA_DEV_KEY, "F9", "快读");
        buttons.push_back(ocha_button(8, "快存"));
        buttons.push_back(ocha_button(9, "快读"));
        ocha_ui(env, buttons.data(), unsigned(buttons.size()));
        if (!out.resize(1280, 720) || !out.attach(env, ocha_window(env), false))
            return -1;
        fill(out.pixels.begin(), out.pixels.end(), 0xff000000);
        return draw(env);
    }
    int onInput(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        if (e->action >= 30 && size_t(e->action - 30) < graph.keys.size()) {
            auto it = next(graph.keys.begin(), e->action - 30);
            if (e->phase == OCHA_PHASE_DOWN || e->phase == OCHA_PHASE_UP)
                graph.fire(progress, it->first, e->phase == OCHA_PHASE_UP ? "Released" : "Pressed");
        } else if (e->phase == OCHA_PHASE_UP) {
            if (e->action == 8) {
                bool ok = ocha::runtime::writeSaveFile(ocha_save_dir(env), "cryengine", &progress,
                                                       sizeof(progress));
                ocha_notify(env, OCHA_NOTICE_MESSAGE, ok ? "已保存任务状态" : "任务存档失败");
            } else if (e->action == 9) {
                Progress p;
                bool valid =
                    ocha::runtime::loadSaveFile(ocha_save_dir(env), "cryengine", &p, sizeof(p)) &&
                    p.signature == graph.boot.signature;
                for (size_t i = 0; valid && i < graph.nodes.size(); ++i)
                    valid = p.flags[i].active <= 1 && p.flags[i].remaining >= 0 &&
                            p.flags[i].remaining <= graph.nodes[i].duration;
                if (valid)
                    progress = p;
                else
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "没有有效任务存档");
            }
        }
        return draw(env);
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        for (size_t i = 0; i < graph.nodes.size(); ++i) {
            auto &f = progress.flags[i];
            if (f.active && f.remaining > 0) {
                f.remaining -= clamp(e->dt, 0.f, .25f);
                if (f.remaining <= 0) {
                    f = {};
                    graph.send(progress, i, "Hide");
                }
            }
        }
        return draw(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        return draw(env);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return draw(env);
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace cryengine
