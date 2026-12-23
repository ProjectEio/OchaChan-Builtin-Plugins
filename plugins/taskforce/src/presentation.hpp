#pragma once
#include "motion.hpp"
#include <chrono>

namespace taskforce {
enum class Stop {
    Running,
    Text,
    Options,
    Buttons,
    Schedule,
    Map,
    Inventory,
    Save,
    Load,
    Delay,
    Interruptible,
    Key,
    Quit
};
struct Button {
    int code = 0, x = 0, y = 0, w = 0, h = 0;
    string over, normal;
    bool hit(int px, int py) const { return px >= x && py >= y && px - x < w && py - y < h; }
};
struct Channel {
    string file;
    u32 sequence = 0;
    bool repeat = false;
    int loopSample = 0;
    double since = 0;
};
struct Meter {
    string file, watch;
    int x = 0, y = 0, level = 0, maximum = 100, value = 0;
    bool show = false, sound = true, levels = true;
};
struct Filter {
    int duration = 0;
    double start = 0;
    u32 color = 0;
    bool inverse = false, flash = false;
    double amount(double now) const {
        double t = duration > 0 ? clamp((now - start) / duration, 0., 1.) : 1.;
        return inverse || flash ? 1. - t : t;
    }
};
struct Presentation : Layers {
    Stop stop = Stop::Running;
    double until = 0;
    u32 audioCount = 0;
    array<Channel, 9> audio{};
    string text, speaker, window, selectTarget, sceneId, rule, prior;
    vector<string> options;
    vector<Button> buttons;
    struct Icon {
        int id;
        string image, caption;
    };
    vector<Icon> icons;
    string cursor;
    int hotX = 0, hotY = 0;
    shared_ptr<Pixels> mask;
    static constexpr int pointCode = 1 << 30;
    bool mapInput(const string &op, const vector<string> &args) {
        if (op == "mousecursor_reset") {
            cursor.clear();
            return args.empty();
        }
        if (op == "mousecursor_set")
            return args.size() == 3 && path(args[0], cursor) && image(cursor) &&
                   numbers(args, 1, hotX, hotY) && abs(hotX) <= 8192 && abs(hotY) <= 8192;
        if (op == "select_icon_init") {
            icons.clear();
            return args.empty();
        }
        if (op == "select_icon_add") {
            Icon icon;
            if (args.size() != 3 || icons.size() >= 24 || !integer(args[0], icon.id, 0, 65535) ||
                !path(args[1], icon.image) || !image(icon.image) || !quoted(args[2], icon.caption))
                return false;
            icons.push_back(std::move(icon));
            return true;
        }
        string key;
        if (op != "select_mouseclick" || args.size() != 1 || !path(args[0], key) || !image(key))
            return false;
        mask = make_shared<Pixels>();
        if (!mask->decode(game->files.at(key).read()) || mask->w != game->config.width ||
            mask->h != game->config.height)
            return false;
        stop = Stop::Map;
        return true;
    }
    bool hitMap(int choice) {
        int code = -1, color = 0;
        if (choice >= pointCode && mask) {
            int x = (choice - pointCode) >> 14, y = choice & 16383;
            if (x >= mask->w || y >= mask->h)
                return false;
            color = mask->rgba[size_t(y) * mask->w + x] & 255;
            if (!assign("_x", x) || !assign("_y", y))
                return false;
        } else if (size_t(choice) < icons.size())
            code = icons[choice].id;
        else
            return false;
        mask.reset();
        return assign("_select", code) && assign("_color", color);
    }
    struct Activity {
        int code;
        string icon;
    };
    vector<Activity> activities;
    vector<int> week;
    static constexpr unsigned workDays = 5;
    bool schedule(const vector<string> &args) {
        if (args.size() != 5)
            return false;
        activities.clear();
        week.clear();
        const char *types[] = {"study_", "work_", "reception", "rest", "lesson"};
        for (int category = 0; category < 5; ++category) {
            int level;
            if (!integer(args[category], level, 0, 4))
                return false;
            for (int i = 0; i < level; ++i) {
                string key = "system/schedule/schedule_" + string(types[category]);
                if (i || category < 2)
                    key += to_string(i + 1);
                key += ".png";
                if (!image(key))
                    return false;
                activities.push_back({10 * (category + 1) + i, std::move(key)});
            }
        }
        for (auto suffix :
             {"input", "button_ok", "button_clear", "button_ok_over", "button_clear_over"})
            if (!image("system/schedule/schedule_" + string(suffix) + ".png"))
                return false;
        if (activities.empty())
            return false;
        stop = Stop::Schedule;
        return true;
    }
    bool plan(int index) {
        if (week.size() < workDays)
            week.push_back(index);
        else if (index == 1)
            week.clear();
        else {
            for (size_t i = 0; i < week.size(); ++i)
                if (!assign("_schedule_command(" + to_string(i) + ")", activities[week[i]].code))
                    return false;
            stop = Stop::Running;
        }
        return true;
    }
    map<string, string> replacements;
    map<int, Meter> meters;
    set<int> sold;
    vector<int> inventory;
    struct ItemRow {
        int id, slot, price;
    };
    vector<ItemRow> displayItems;
    string itemScreen;
    bool inventoryDialog(const string &op) {
        if (game->catalog.empty())
            return false;
        itemScreen = "system/item/";
        if (op == "shopmode_buy")
            itemScreen += "itemshop_buy.png";
        else if (op == "shopmode_sell")
            itemScreen += "itemshop_sell.png";
        else
            itemScreen += "item.png";
        if (!image(itemScreen))
            return false;
        displayItems.clear();
        if (op == "shopmode_buy") {
            for (auto &[id, it] : game->catalog)
                if (!sold.contains(id) && it.price > 0)
                    displayItems.push_back({id, 0, it.price});
        } else {
            for (size_t slot = 0; slot < inventory.size(); ++slot) {
                int id = inventory[slot];
                const auto &item = game->catalog.at(id);
                displayItems.push_back({id, int(slot), item.price});
            }
        }
        if (displayItems.size() >= 4096)
            return false;
        displayItems.push_back({0, -1, 0});
        stop = Stop::Inventory;
        return true;
    }
    bool selectItem(int pick) {
        auto item = displayItems.at(pick);
        return assign("_item", item.id) && assign("_itemno", item.slot) &&
               assign("_price", item.price);
    }
    set<string> scenes;
    int boxX = 0, boxY = 0, eventWait = 0;
    bool showDate = false, showMoney = false, showSmall = false, showCalendar = false;
    bool voices = true;
    int red = 0, green = 0, blue = 0;
    Filter fade, flash;
    double shakeStart = 0, transitionStart = 0;
    int shakeTime = 0, shakeX = 0, shakeY = 0, shakePeriod = 0, transitionTime = 0;
    struct Weather {
        int count, mode;
    };
    map<string, Weather> weather;
    void setup(const Assets &arc) {
        game = &arc;
        boxX = arc.config.box.x;
        boxY = arc.config.box.y;
        window = arc.config.box.image;
    }
    bool pause(int ms, bool interruptible = false) {
        if (ms < 0 || ms > 3600000)
            return false;
        if (ms) {
            stop = interruptible ? Stop::Interruptible : Stop::Delay;
            until = time + ms;
        }
        return true;
    }
    void silence(int bus) {
        audio[bus] = {};
        audio[bus].sequence = ++audioCount;
    }
    bool sound(int bus, const string &file, int mode, int sample = 0) {
        if (bus < 0 || bus >= int(audio.size()) || mode < 1 || mode > 3 || sample < 0)
            return false;
        if (!resource(file, Medium::Audio))
            return false;
        const auto &info = game->meta.at(file);
        if (sample && u64(sample) * 1000 >= u64(info.duration + 1) * info.rate)
            return false;
        audio[bus] = {file, ++audioCount, mode == 2, sample, time};
        return mode != 3 || pause(info.duration);
    }
    bool voice(int bus, const string &name) {
        if (!identifier(name))
            return false;
        if (!voices)
            return true;
        return sound(bus, "voice/" + lower(name) + ".ogg", 1);
    }
    bool audioCommand(const string &op, const vector<string> &args) {
        size_t n = args.size();
        int a = 0, b = 0;
        string file;
        if (op == "bgm_stop" || op == "se_bg_stop" || op == "voice_bg_stop") {
            if (n)
                return false;
            silence(op == "bgm_stop" ? 0 : op == "voice_bg_stop" ? 2 : 3);
            return true;
        }
        if (op == "se_stop") {
            if (n != 1 || !integer(args[0], a, 0, 4))
                return false;
            silence(4 + a);
            return true;
        }
        if (op == "bgm" || op == "bgm_loopin") {
            if (n != 2 || !path(args[0], file) || !integer(args[1], a, 0, INT32_MAX))
                return false;
            return op == "bgm" ? sound(0, file, a) : sound(0, file, 2, a);
        }
        if (op == "se_bg")
            return n == 1 && path(args.front(), file) && sound(3, file, 2);
        if (op == "se") {
            if (n != 3 || !integer(args[0], a, 0, 4) || !path(args[1], file) ||
                !integer(args[2], b, 1, 3))
                return false;
            if (file.starts_with("se/"))
                file = "sound/" + file;
            return sound(4 + a, file, b);
        }
        if (op == "voice" || op == "voice_bg") {
            if (n != 1)
                return false;
            if (!quoted(args[0], file))
                file = args[0];
            return voice(op == "voice" ? 1 : 2, file);
        }
        return false;
    }
    bool showLine(string line, string name, string clip) {
        if (line.empty() || line.size() > 8192 || name.size() > 128)
            return false;
        if (!window.empty() && !image(window))
            return false;
        if (!game->config.prompt.empty() && !image(game->config.prompt))
            return false;
        if (!clip.empty() && !voice(1, clip))
            return false;
        auto replaceAll = [](string &s, const string &from, const string &to) {
            if (from.empty())
                return false;
            size_t pos = 0;
            while ((pos = s.find(from, pos)) != s.npos) {
                s.replace(pos, from.size(), to);
                if (s.size() > 8192)
                    return false;
                pos += to.size();
            }
            return true;
        };
        for (const auto &[from, to] : replacements)
            if (!replaceAll(name, from, to) || !replaceAll(line, from, to))
                return false;
        for (size_t pos = 0; (pos = line.find('[', pos)) != string::npos;) {
            auto end = line.find(']', pos + 1);
            if (end == string::npos)
                break;
            auto field = line.substr(pos + 1, end - pos - 1);
            if (!identifier(field)) {
                pos = end + 1;
                continue;
            }
            auto it = values.find(lower(field));
            if (it == values.end()) {
                pos = end + 1;
                continue;
            }
            auto value = to_string(int(it->second));
            line.replace(pos, end + 1 - pos, value);
            pos += value.size();
        }
        if (!replaceAll(line, "<br>", "\n"))
            return false;
        text = std::move(line);
        speaker = std::move(name);
        stop = Stop::Text;
        return true;
    }
    bool input(const string &op, const vector<string> &args) {
        if (op == "clearbutton") {
            buttons.clear();
            return args.empty();
        }
        if (op == "setbutton") {
            Button v;
            int mode;
            if (args.size() != 6 || buttons.size() >= 64 ||
                !numbers(args, 0, v.code, v.x, v.y, mode) || v.code < 0 || v.code > 65535 ||
                abs(v.x) > 8192 || abs(v.y) > 8192 || mode || !path(args[4], v.over) ||
                !path(args[5], v.normal) || !image(v.over) || !image(v.normal))
                return false;
            auto info = game->meta.at(v.normal);
            v.w = info.w;
            v.h = info.h;
            for (const auto &item : buttons)
                if (item.code == v.code)
                    return false;
            buttons.push_back(std::move(v));
            return true;
        }
        if (op == "getbutton") {
            if (buttons.empty() || args.size() != 1 || !address(args[0], selectTarget))
                return false;
            stop = Stop::Buttons;
            return true;
        }
        if (op == "select") {
            if (args.size() < 2 || args.size() > 25 || !address(args.front(), selectTarget))
                return false;
            if (!game->config.select.image.empty() && !image(game->config.select.image))
                return false;
            for (size_t i = 1; i < args.size(); ++i) {
                string item;
                if (!quoted(args[i], item) || item.empty() || item.size() > 512)
                    return false;
                options.push_back(std::move(item));
            }
            stop = Stop::Options;
            return true;
        }
        return false;
    }
    bool screen(const string &op, const vector<string> &args) {
        size_t n = args.size();
        int a = 0, b = 0;
        if (op == "screen_color_set")
            return n == 3 && numbers(args, 0, red, green, blue) &&
                   max({abs(red), abs(green), abs(blue)}) <= 255;
        if (op == "screen_vibration") {
            shakeStart = time;
            return n == 4 && numbers(args, 0, shakeTime, shakeX, shakeY, shakePeriod) &&
                   shakeTime >= 0 && shakeTime <= 600000 && shakePeriod > 0 &&
                   abs(shakeX) <= 4096 && abs(shakeY) <= 4096;
        }
        if (op == "screen_transition_rule_set" && n == 1 && args[0] == "\"\"") {
            rule.clear();
            return true;
        }
        if (op == "screen_transition_rule_set")
            return n == 1 && path(args.front(), rule) && image(rule);
        if (op.starts_with("screen_effect_")) {
            auto type = op.substr(14);
            bool off = type.ends_with("_off");
            if (off)
                type.resize(type.size() - 4);
            if (type != "snow" && type != "rain" && type != "storm" && type != "stardust")
                return false;
            if (off) {
                weather.erase(type);
                return !n;
            }
            if (n != 2 || !numbers(args, 0, a, b) || a < 0 || a > 2048 || b < 0 || b > 32)
                return false;
            weather[type] = {a, b};
            return true;
        }
        if (n != 1 || !integer(args.front(), a, 0, 600000))
            return false;
        if (op == "screen_flash")
            flash = {a, time, 0xffffff, false, true};
        else if (op == "screen_transition") {
            transitionTime = a;
            transitionStart = time;
        } else if (op == "screen_whitein" || op == "screen_whiteout" || op == "screen_blackin" ||
                   op == "screen_blackout")
            fade = {a, time, op.starts_with("screen_white") ? 0xffffffu : 0u, op.ends_with("in"),
                    false};
        else
            return false;
        return true;
    }
    bool meter(const string &op, const vector<string> &args) {
        if (args.empty())
            return false;
        int id, a = 0;
        if (!integer(args[0], id, 0, 63))
            return false;
        auto &bar = meters[id];
        size_t n = args.size();
        if (op == "lifebar_open" || op == "lifebar_close") {
            bar.show = op == "lifebar_open";
            return n == 1 && (!bar.show || !bar.file.empty());
        }
        if (op == "lifebar_position")
            return n == 3 && numbers(args, 1, bar.x, bar.y) && abs(bar.x) <= 8192 &&
                   abs(bar.y) <= 8192;
        if (n != 2)
            return false;
        if (op == "lifebar_load")
            return path(args[1], bar.file) && image(bar.file);
        if (op == "lifebar_setauto")
            return address(args[1], bar.watch);
        if (!integer(args[1], a))
            return false;
        if (op == "lifebar_levelmode")
            bar.levels = a != 0;
        else if (op == "lifebar_soundmode")
            bar.sound = a != 0;
        else if (op == "lifebar_setlevel")
            bar.level = a;
        else if (op == "lifebar_setmax" && a > 0)
            bar.maximum = a;
        else if (op == "lifebar_set") {
            bar.watch.clear();
            bar.value = a;
        } else
            return false;
        return true;
    }
    bool date(int y, int m, int d, int diff = 0) {
        using namespace std::chrono;
        if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31 || abs(diff) > 36500)
            return false;
        year_month_day now{year{y}, month{unsigned(m)}, day{unsigned(d)}};
        if (!now.ok())
            return false;
        sys_days daysNow = sys_days{now} + days{diff};
        year_month_day delta{daysNow};
        return assign("_year", int(delta.year())) && assign("_month", unsigned(delta.month())) &&
               assign("_day", unsigned(delta.day())) &&
               assign("_weekday", weekday{daysNow}.c_encoding());
    }
    bool status(const string &op, const vector<string> &args) {
        int a = 0, b = 0, c = 0;
        size_t n = args.size();
        if (op.starts_with("lifebar_"))
            return meter(op, args);
        if (op == "date_set")
            return n == 3 && numbers(args, 0, a, b, c) && date(a, b, c);
        if (op == "date_add")
            return n == 1 && integer(args[0], a) &&
                   date(int(values["_year"]), int(values["_month"]), int(values["_day"]), a);
        if (op == "money_set")
            return n == 2 && numbers(args, 0, a, b) && assign("_money", a) &&
                   assign("_repayment", b);
        if (op == "item_soldout") {
            if (n != 2 || !numbers(args, 0, a, b) || a < 0 || a > 65535)
                return false;
            if (b)
                sold.insert(a);
            else
                sold.erase(a);
            return true;
        }
        if (op == "item_get" || op == "item_delete") {
            if (n != 1 || !integer(args[0], a, 0, 65535))
                return false;
            if (op == "item_get") {
                if (!game->catalog.contains(a) || inventory.size() >= 4094)
                    return false;
                inventory.push_back(a);
            } else {
                if (size_t(a) >= inventory.size())
                    return false;
                inventory.erase(inventory.begin() + a);
            }
            return true;
        }
        if (op.ends_with("_open") || op.ends_with("_close")) {
            bool show = op.ends_with("_open");
            if (op.starts_with("date_"))
                showDate = show;
            else if (op.starts_with("calendar_"))
                showCalendar = show;
            else if (op.starts_with("money_"))
                showMoney = show;
            else if (op.starts_with("minimoney_"))
                showSmall = show;
            else
                return false;
            return !n;
        }
        if (op.ends_with("_add") || op.ends_with("_sub")) {
            auto counter = op.substr(0, op.size() - 4);
            if (counter != "money" && counter != "minimoney" && counter != "repayment")
                return false;
            if (counter == "minimoney")
                counter = "money";
            string key = "_" + counter;
            return n == 1 && integer(args[0], a) &&
                   assign(key, values[key] + (op.ends_with("_add") ? a : -a));
        }
        return false;
    }
};
} // namespace taskforce
