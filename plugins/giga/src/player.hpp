#pragma once
#include "install.hpp"
#include "mixer.hpp"

namespace giga {
struct Runtime : Reader<Player, Script, Runtime, Saves, Mixer> {
    Runtime() : Reader("giga") {}
    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        Installation game{arc, path};
        if (!game.load(env, entry))
            return ocha_index_only(env, arc.issue.c_str());
        return ready(env, "AVGEngine V2 ZMOA");
    }
    void playPageAudio() {
        sound.set(arc, 0, player.scene.music, player.audioFade[0]);
        sound.set(arc, 1, player.scene.voice, player.audioFade[1]);
        for (int i = 0; i < 4; ++i) {
            if (player.changed[i])
                sound.set(arc, i + 2, player.effects[i], player.audioFade[i + 2]);
            else if (player.restoreAudio)
                sound.set(arc, i + 2, {}, 0);
        }
    }
    int onTimer(ocha_session h, ocha_event e) {
        return player.timer ? 0 : Reader::onTimer(h, e);
    }
    bool transientPage() const { return player.timer != 0; }
    bool extraAction(int command) const {
        return inBackground ||
               (reading() && player.timer && command != OCHA_ACT_BACK);
    }
    void extraButtons(vector<Button> &items) const {
        if (reading() && player.timer)
            items.clear();
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.timer && elapsed >= player.timer)
            next();
        playing |= !atTitle && (player.timer || elapsed < player.flashIn + player.flashOut);
        return false;
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        auto in = player.flashIn, out = player.flashOut;
        if (elapsed < in + out) {
            float value = elapsed < in ? float(elapsed / in) : 1.f - float((elapsed - in) / out);
            stage.drawColorRect(0, 0, 1280, 720,
                                (u32(clamp(value, 0.f, 1.f) * 255) << 24) | player.color);
        }
        if (hidden || !player.messageVisible || player.text.empty())
            return true;
        if (!player.choices.empty()) {
            label(player.text, 72, 28, 28, 1136, white, true);
            return true;
        }
        auto &name = player.faceSync ? player.actor : player.face;
        if (!player.faces.contains(name)) {
            dialogue();
            return true;
        }
        stage.drawColorRect(0, 487, 1280, 233, 0xe5151529);
        if (stage.ready)
            for (auto &key : player.faces.at(name))
                stage.picture(arc, key, 38, 499, 190, 190);
        label(player.text, 255, 507, 27, 956);
        return true;
    }
};
} // namespace giga
