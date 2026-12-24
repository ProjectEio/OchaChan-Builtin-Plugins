#pragma once
#include "presentation.hpp"
namespace giga {
struct EventState : Presentation {
    bool party(const string &fn, const Arguments &a) {
        if (fn == "egs_clearfixmembers") {
            if (!a.empty())
                return false;
            fixedMembers.clear();
            return true;
        }
        if (fn == "egs_addmoney") {
            Int amount;
            return a.size() == 1 && !a[0].empty() && value(*program, a[0], amount) &&
                   binary(48, money, amount, money);
        }
        if (fn == "egs_setshoplevel")
            return a.size() == 1 && !a[0].empty() && number(a, 0, shop, 0, INT32_MAX);
        string name;
        if (!stringAt(a, 0, name) || name.empty())
            return false;
        if (fn == "egs_changememberskill") {
            string skill;
            if (a.size() != 2 || !stringAt(a, 1, skill) || !members.contains(name))
                return false;
            members.at(name).skill = std::move(skill);
            return true;
        }
        if (fn != "egs_addmember" && fn != "egs_addfixmembers")
            return false;
        int level = 1, active = 1;
        if (a.size() > 3 || !number(a, 1, level, 1, 65535, 1) || !number(a, 2, active, 0, 1, 1))
            return false;
        auto &group = fn == "egs_addmember" ? members : fixedMembers;
        if (group.size() >= 4096 && !group.contains(name))
            return false;
        auto &item = group[name];
        item.level = level;
        item.enabled = active != 0;
        return true;
    }
    bool progress(const string &fn, const Arguments &a) {
        if (a.size() != 2 || a[0].empty() || a[1].empty())
            return false;
        int val, index;
        if (fn == "setextraoption") {
            if (!number(a, 0, index, 0, 65535) || !number(a, 1, val, INT32_MIN, INT32_MAX))
                return false;
            options[index] = val;
            return true;
        }
        string key;
        if (!stringAt(a, 0, key) || key.empty())
            return false;
        if (fn == "egs_setstageobjectstate") {
            if (!number(a, 1, val, INT32_MIN, INT32_MAX))
                return false;
            states[key] = val;
            return true;
        }
        if (!number(a, 1, val, 0, 1))
            return false;
        if (fn == "egs_setstageobjectvisible")
            visible[key] = val;
        else if (fn == "egs_setstageactionenabled")
            allowed[key] = val;
        else if (fn == "egs_setstageplayableflag")
            stageEnabled[key] = val;
        else if (fn == "egs_setheroinebtnenable" && program->globals.contains(key))
            enabled[key] = val;
        else if (fn == "egs_setheroinebtnvisible" && program->globals.contains(key))
            buttons[key] = val;
        else
            return false;
        return true;
    }
};
} // namespace giga
