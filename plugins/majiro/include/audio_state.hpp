#pragma once
#include "sample_duration.hpp"
#include "../../shared/runtime/scene_state.hpp"

namespace ocha::majiro {

// A channel is part of script state, even when restoring without a device.
// Commands targeting different channels on the same page remain independent.
struct Cue {
    string file;
    int volume = 1000, balance = 0, fadeMs = 0;
    bool loop = false, paused = false, changed = false;
    enum Action { None, Play, Stop, Fade } action = None;
    int elapsed = 0, length = 0;
    int remaining(const Resources &arc) {
        if (file.empty())
            return max(0, length - elapsed);
        if (!length) {
            auto path = file;
            if (!file.ends_with(".wav") && !file.ends_with(".ogg"))
                path += arc.find(file + ".ogg") ? ".ogg" : ".wav";
            length = sampleDuration(arc.read(path));
        }
        if (length <= 0)
            return 0;
        return loop ? length - elapsed % length : max(0, length - elapsed);
    }
    void play(string name, bool repeat) {
        length = elapsed = 0;
        file = std::move(name);
        loop = repeat;
        paused = false;
        fadeMs = 0;
        action = file.empty() ? Stop : Play;
    }
    void stop(int duration = 0) {
        fadeMs = clamp(duration, 0, 600000);
        action = fadeMs ? Fade : Stop;
        length = file.empty() ? 0 : fadeMs;
        elapsed = 0;
        file.clear();
        paused = loop = false;
    }
    void begin() {
        action = None;
        changed = false;
        fadeMs = 0;
    }
};

struct AudioState {
    // Music, voice, four ordinary effects and explicit sound_ch channels.
    static constexpr int numbered = 6, channels = 20, voices = numbered + channels, voiceCount = 10;
    array<Cue, voices + voiceCount> buses{};
    bool pending = false;
    array<int, 3> master{1000, 1000, 1000};
    static constexpr size_t group(size_t i) { return i == 0 ? 0 : i == 1 || i >= voices ? 1 : 2; }
    void setVolume(size_t g, int volume) {
        master[g] = clamp(volume, 0, 1000);
        for (size_t i = 0; i < buses.size(); ++i)
            if (group(i) == g)
                buses[i].changed = true;
        pending = true;
    }
    void advance(int ms) {
        if (ms <= 0)
            return;
        for (auto &cue : buses)
            if (!cue.paused && (!cue.file.empty() || cue.elapsed < cue.length))
                cue.elapsed += min(ms, INT32_MAX - cue.elapsed);
    }
    void begin(bool continuing) {
        for (auto &c : buses)
            c.begin();
        pending = !continuing;
        if (!continuing)
            buses[1].stop();
    }
    static bool fileExists(const Resources &arc, const string &name) {
        return !name.empty() && ((name.ends_with(".wav") || name.ends_with(".ogg"))
                                     ? arc.find(name) != nullptr
                                     : arc.find(name + ".ogg") || arc.find(name + ".wav"));
    }
    static string source(const Resources &arc, string name) {
        name = resourceName(std::move(name));
        // Old script libraries also pass the path used to author a cue.
        // An indexed file, including its explicit extension, has priority.
        if (!name.empty() && !arc.find(name)) {
            auto dot = name.rfind('.');
            if (dot != string::npos && fileExists(arc, name.substr(0, dot)))
                name.resize(dot);
        }
        return name;
    }
    template <class Values, class Result>
    bool run(u32 id, const Values &args, const Resources &arc, Scene &scene, Result &ret,
             int &waitMs, bool &failed) {
        // Group controls change running channels without restarting samples or envelopes.
        switch (id) {
        case 0x0c7a0e97: // set_musicvolume
        case 0x6eaec2a0: // set_voicevolume
        case 0x072e738c: // set_soundvolume
            if (args.size() != 1)
                return failed = true;
            setVolume(id == 0x0c7a0e97 ? 0 : id == 0x6eaec2a0 ? 1 : 2, args[0].i);
            return true;
        case 0x11f22b33:
        case 0x7326e704:
        case 0x1aa65628:
            if (!args.empty())
                return failed = true;
            ret = master[id == 0x11f22b33 ? 0 : id == 0x7326e704 ? 1 : 2];
            return true;
        }
        enum Operation {
            Play,
            Stop,
            FadeOut,
            Volume,
            Pan,
            Pause,
            Resume,
            Active,
            Loop,
            Name,
            Exists,
            Wait,
            WaitFade
        };
        struct Command {
            u32 code;
            int slot;
            Operation op;
        };
        static constexpr Command list[] = {
            {0x4980f82c, 0, Play},     {0x0dc634c4, 0, Play},    {0xabb7fcfb, 0, Play},
            {0x844d2028, 0, Play},     {0xd334ba75, 0, Play},    {0x0c070535, 0, Stop},
            {0x15eedeaa, 0, FadeOut},  {0xe7b90df5, 0, Volume},  {0x2626fe02, 0, Pause},
            {0xd011ff32, 0, Resume},   {0xf8d8925b, 0, Active},  {0x32d0236c, 1, Play},
            {0x90d5298a, 1, Play},     {0x6f5ce23c, 1, Play},    {0x49e22db6, 1, Play},
            {0x812afdf0, 1, Play},     {0x05d6ed69, 1, Stop},    {0x45ad5f4d, 2, Exists},
            {0x649cfc79, 1, Exists},   {0xf62e3ca7, 2, Play},    {0x708b0256, 3, Play},
            {0xed84e320, 4, Play},     {0x884949e0, 5, Play},    {0x19fe0c4f, 2, Play},
            {0x12a4575a, 3, Play},     {0xde0e57c4, 4, Play},    {0xd4cb5edd, 5, Play},
            {0xb268f04f, 2, Play},     {0xde1e2ed0, 3, Play},    {0x4311cfa6, 4, Play},
            {0x26dc6566, 5, Play},     {0x83a53ffa, 2, Stop},    {0x546f69c3, 3, Stop},
            {0x838de99b, 4, Stop},     {0xc9b362d0, 5, Stop},    {0x76f06408, 2, Stop},
            {0x402386f4, 3, Stop},     {0x9db55f71, 4, Stop},    {0xe0c65929, 5, Stop},
            {0x926c13e5, 2, FadeOut},  {0x2e861c51, 3, FadeOut}, {0x39ae7891, 4, FadeOut},
            {0x5c7746d1, 5, FadeOut},  {0x201d3d29, 2, Volume},  {0xe799eac8, 3, Volume},
            {0x08cb5c29, 4, Volume},   {0xe9e5564d, 5, Volume},  {0x7f918815, 2, Pan},
            {0xb8155ff4, 3, Pan},      {0x5747e915, 4, Pan},     {0xb669e371, 5, Pan},
            {0x777aa894, 2, Active},   {0xa0b0fead, 3, Active},  {0x77527ef5, 4, Active},
            {0x3d6cf5be, 5, Active},   {0x5c4020e6, 2, Loop},    {0xe0aa2f52, 3, Loop},
            {0xf7824b92, 4, Loop},     {0x925b75d2, 5, Loop},    {0x5bf8f175, 2, Name},
            {0xe712fec1, 3, Name},     {0xf03a9a01, 4, Name},    {0x95e3a441, 5, Name},
            {0x8424cf12, -1, Play},    {0xdfcf9f75, -1, Stop},   {0x7b657bab, -1, FadeOut},
            {0xf9d7b692, -1, Volume},  {0xa65b03ae, -1, Pan},    {0x2b10081b, -1, Active},
            {0xb2f1993b, -1, Name},    {0x8e8167f2, -2, Play},   {0x5a981e41, -2, Stop},
            {0x8f905b3f, -2, FadeOut}, {0x4604b9af, -2, Name},   {0x94eaeffc, -2, Pan},
            {0xae47892f, -2, Active},  {0xcb665ac0, -2, Volume}, {0x8eb881ef, -2, Wait},
            {0x173b92d1, 1, FadeOut},  {0xdeaf7041, 1, Name},    {0xf1097a07, 1, Active},
            {0xdf91cfc5, 1, Pan},      {0x801d7af9, 1, Volume},  {0xd1f672c7, 1, Wait},
            {0x5785a054, 2, Wait},     {0x804ff66d, 3, Wait},    {0x57ad7635, 4, Wait},
            {0x1d93fd7e, 5, Wait},     {0x0bef00db, -1, Wait},   {0xd8279a9b, 0, Wait},
            {0x379fdb39, 0, WaitFade},
        };
        auto cmd = find_if(std::begin(list), std::end(list), [&](auto &c) { return c.code == id; });
        if (cmd == std::end(list))
            return false;
        int slot = cmd->slot;
        size_t index = 0;
        if (slot < 0) {
            const bool voice = slot == -2;
            if (args.empty() || args[0].i < 0 || args[0].i >= (voice ? voiceCount : channels))
                return failed = true;
            slot = (voice ? voices : numbered) + args[0].i;
            ++index;
        }
        auto &cue = buses[slot];
        auto op = cmd->op;
        if ((op == Play || op == FadeOut || op == Volume || op == Pan || op == Exists) &&
            args.size() <= index)
            return failed = true;
        if (op <= Resume)
            pending = true;
        switch (op) {
        case Play:
            cue.play(source(arc, args[index].s),
                     slot == 0 || (slot >= 2 && slot < voices && args.size() > index + 1 &&
                                   args[index + 1].i != 0));
            if (slot == 0)
                scene.music = cue.file;
            else if (slot == 1)
                scene.voice = cue.file;
            else if (slot < voices)
                scene.effect = cue.file;
            break;
        case Stop:
        case FadeOut:
            cue.stop(op == FadeOut ? args[index].i : 0);
            if (slot == 0)
                scene.music.clear();
            else if (slot == 1)
                scene.voice.clear();
            else if (slot == 2) {
                scene.effect.clear();
                scene.stopEffect = true;
            }
            break;
        case Volume:
            cue.volume = clamp(args[index].i, 0, 1000);
            cue.changed = true;
            break;
        case Pan:
            cue.balance = clamp(args[index].i, -1000, 1000);
            cue.changed = true;
            break;
        case Pause:
        case Resume:
            cue.paused = op == Pause;
            cue.changed = true;
            break;
        case Active:
            ret = int(!cue.paused && cue.remaining(arc) > 0);
            break;
        case Wait:
        case WaitFade:
            if (!cue.paused && (op == Wait || cue.file.empty()))
                waitMs = cue.remaining(arc);
            break;
        case Loop:
            ret = int(cue.loop);
            break;
        case Name:
            ret = cue.file;
            break;
        case Exists:
            ret = int(fileExists(arc, source(arc, args[index].s)));
            break;
        }
        return true;
    }
};
} // namespace ocha::majiro
