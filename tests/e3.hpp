#pragma once
#include "frame_json.hpp"
#include "e3_fixture.hpp"
namespace native_scenarios {
static void playE3(ocha::Engine &host, const fs::path &root) {
    using namespace e3_fixture;
    for (int i = 0; i < 49; ++i) {
        Game game(host, root / to_string(i));
        auto source = scripts();
        auto bg = images();
        auto audio = e3_fixture::sound();
        auto &main = source[0].second;
        auto &layers = source[1].second;
        auto &actions = source[2].second;
        auto &branch = source[3].second;
        auto edit = [](string &body, const string &before, const string &after) {
            auto where = body.find(before);
            assert(where != string::npos);
            body.replace(where, before.size(), after);
        };
        switch (i) {
        case 1:
            edit(main, "data/bg/RED.png", "DATA\\BG\\red.png");
            break;
        case 2:
            source[0].first = "Other.txt";
            break;
        case 3:
            edit(main, "data/scp/layer.txt", "data/scp/unknown.txt");
            break;
        case 4:
            edit(main, "data/scp/layer.txt", "data/scp/appaccess.txt");
            break;
        case 5:
            edit(main, "data/bg/RED.png", "data/bg/../bg/RED.png");
            break;
        case 6:
            edit(main, "data/sound/voice.wav", "data/sound/missing.wav");
            break;
        case 7:
            edit(main, "#CGFlag", "#Command");
            break;
        case 8:
            edit(main, "#IFMode, 1", "#IFMode, 3");
            break;
        case 9:
            edit(main, "\"Cross\"", "\"Invalid\"");
            break;
        case 10:
            edit(main, "\"Blind\", \"B\", 4", "\"Blind\", \"B\", 0");
            break;
        case 11:
            edit(main, "\"Cross\", \"B\"", "\"Cross\", \"Over\"");
            break;
        case 12:
            edit(main, "#TitleBack;", "#ScpCall, \"unknown.txt\";");
            break;
        case 13:
            edit(main, "#ExitScp;", "");
            break;
        case 14:
            edit(main, "\"Write\", \"data/sound/voice.wav\"", "\"Missing\"");
            break;
        case 15:
            edit(main, "#InputWait;", "#InputWait, 1, -1;");
            break;
        case 16:
            edit(main, "Start", "");
            break;
        case 17:
            edit(layers, "#BGMLayer", "#SELayer");
            break;
        case 18:
            edit(layers, "\"B\", 64", "\"B\", 0");
            break;
        case 19:
            edit(layers, "\"North\"", "\"South\"");
            break;
        case 20:
            edit(actions, "\"STEPTIME\"", "\"Unsupported\"");
            break;
        case 21:
            edit(actions, "0.05", "nan");
            break;
        case 22:
            edit(actions, "24, \"END\"", "24, \"A\"");
            break;
        case 23:
            edit(actions, "\"Show\"", "\"Lower\"");
            break;
        case 24:
            edit(actions, "\"PLAY2\", -1", "\"PLAY2\", -4");
            break;
        case 25:
            edit(branch, "@B;", "@A;");
            break;
        case 26:
            edit(branch, "@B;", "@C;");
            break;
        case 27:
            edit(branch, "\"South\", \"B\", 1", "\"South\", \"B\", 0");
            break;
        case 28:
            edit(branch, "#LabelJump, \"End\"", "#LabelJump, \"Missing\"");
            break;
        case 29:
            edit(branch, "\"Text\", \"Write\" {\nOcean", "\"Text\", \"Bad\" {\nOcean");
            break;
        case 30:
            edit(branch, "\"South\", \"Down\"", "\"South\", \"Hide\"");
            break;
        case 31:
            edit(branch, "@End;", "@End;\n#LabelJump, \"End\";");
            break;
        case 32:
            audio[0].second.pop_back();
            break;
        case 33:
            bg[0].second.pop_back();
            break;
        case 34:
            bg[1].second = "not a PNG";
            break;
        case 35:
            bg.push_back({"RED.PNG", bg[0].second});
            break;
        case 36:
            edit(branch, "@End;", "@End;\nnot a command");
            break;
        case 37:
            edit(main, "\"Write\", \"data/sound/voice.wav\"", "\"Write\", \"data/sound/voice.wav");
            break;
        case 38:
            audio[2].first = "Else.wav";
            break;
        case 39:
            edit(branch, "#IFMode, 1;", "#MoveWait;\n#IFMode, 2;");
            break;
        case 43:
            edit(main,"\"B\", \"Show\";","\"B\", \"Show;");
            break;
        case 44:
            edit(main,"\"B\", \"Show\";","\"B\", \"UnknownMotion;");
            break;
        case 45:
            edit(main,"\"B\", \"Show\";","\"B\", \"Show, Extra;");
            break;
        case 40:
            edit(main, "data/bg/blue.png", "data/other/blue.png");
            break;
        }
        if(i==46 || i==47){
            // 24 independent binary menus have over 16 million paths.
            // A reset on the second arm of the first menu invalidates the
            // message layer at the next menu even at the same script cursor.
            string calls;
            for(int n=0;n<24;n++)calls+="#ScpCall, \"data/scp/choice.txt\";\n";
            edit(main,"#ScpCall, \"data/scp/choice.txt\";",calls);
            if(i==47)edit(branch,"@End;","#Reset;\n@End;");
        }
        if(i==48){
            branch="@Loop;\n"+branch;
            edit(branch,"@End;","@End;\n#LabelJump, \"Loop\";");
        }
        auto bin = cabinet(source);
        if (i == 41)
            bin.replace(276, 4, little(4));
        if (i == 42)
            bin.replace(280 + 256, 4, bin.substr(268, 4));
        game.add(i == 1 ? "Data/ScP.CAB" : "Data/scp.cab", bin);
        game.add("Data/bg.cab", cabinet(bg));
        game.add("Data/Sound.cab", cabinet(audio));
        bool ready=i<2 || i==43 || i==46;
        game.check("e3", ready);
        if (!ready)
            continue;
        game.expect("Enter", "Start");
        game.key("Enter");
        game.key("Enter");
        game.key("Enter");
        if(i==46){
            for(int n=0;n<24;++n){
                if(n==23)game.key("F5");
                if(n%2)game.key("ArrowDown");
                game.expect("Enter",n%2?"Ocean":"Pines");
                if(n!=23)game.key("Enter");
            }
            game.expect("Enter","Return");
            game.key("F9");
            game.expect("Enter","Pines");
            game.expect("Enter","Return");
            game.stop();
            continue;
        }
        game.key("F5");
        if (i == 0) {
            game.key("ArrowDown");
            game.expect("Enter", "Ocean");
        } else {
            OchaEvent input{};
            input.device = OCHA_DEV_POINTER;
            input.type = OCHA_DOWN;
            input.phase = OCHA_PHASE_DOWN;
            input.x = 520;
            input.y = 490;
            host.dispatch(input);
            input.type = OCHA_TOUCH;
            input.phase = OCHA_PHASE_UP;
            host.dispatch(input);
            assert(game.frame(.1f).find("Ocean") != string::npos);
        }
        game.expect("Enter", "Return");
        game.key("F9");
        game.expect("Enter", "Pines");
        game.key("F5");
        game.expect("Enter", "Return");
        game.expect("Enter", "剧本已结束");
        game.expect("F9", "Pines");
        game.stop();
    }
    cout << "PASS E3 PackDat3 script calls, motion, image options, audio, save replay and strict "
            "rejection"
         << endl;
}
} // namespace native_scenarios
