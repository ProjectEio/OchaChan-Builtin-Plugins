#pragma once
namespace native_scenarios {
static void playTaskforce(ocha::Engine &host, const fs::path &root) {
    const string xml =
        "<title>Test</title><datafolder>Story</datafolder><advsystem>"
        "<screen width=\"800\" height=\"600\"/><text><normalmode>"
        "<font size=\"24\" color=\"#eeeeff\"/><text x=\"46\" y=\"70\" width=\"700\"/>"
        "<select y=\"-28\" size=\"24\"/></normalmode></text></advsystem>";
    const string decl = "PLAY_ONCE=1\r\nmacro prepare\r\nvalue=0\r\nfor i=1 to 4\r\n"
                        "list(i)=i*2\r\nvalue=value+list(i)\r\nnext\r\nendmacro\r\n";
    const string opener = "keywait\r\n@prepare\r\nif value<>20 then goto bad\r\n"
                          "date_set 2024,2,28\r\ndate_add 1\r\nif _day<>29 then goto bad\r\n"
                          "gosub start\r\nselect sel,\"East\",\"West\"\r\n"
                          "if sel=0 and value=20 then goto one\r\ngoto two\r\n"
                          "label bad\r\nquit\r\n";
    const string story = "label one\r\n\x82\xa0 East arrival\r\ngoto done\r\n"
                         "label two\r\n\x82\xa2 West arrival\r\nlabel done\r\n"
                         "\x82\xa4 Finish\r\nquit\r\nlabel start\r\n"
                         "\x82\xa6\r\n\x81\x75"
                         "Arrival\x81\x76\r\nreturn\r\n";
    const string definitions = "scripts\\define\\flags.inc\r\n";
    const string manifest = "scripts\\Title.txt\r\nscripts\\chapter.txt\r\n";
    auto literals = [](const string &data) {
        string out;
        for (size_t i = 0; i < data.size(); i += 8)
            out += string(1, char(255)) + data.substr(i, 8);
        return out;
    };
    auto archive = [&](string main, int issue) {
        vector<pair<string, string>> files = {
            {"scripts\\defines.ini", definitions}, {"scripts\\scripts.ini", manifest},
            {"scripts\\define\\flags.inc", decl},  {"scripts\\TITLE.TXT", main},
            {"scripts\\chapter.txt", story},       {"sound\\tone.wav", wave()}};
        if (issue == 1)
            files[0].second = "../flags.inc";
        if (issue == 2)
            files[1].second += manifest;
        if (issue == 3)
            files[2].second = "macro unclosed\r\n";
        if (issue == 4)
            files[4].first = "scripts\\Title.txt";
        if (issue == 5)
            files[4].second += "\x81";
        if (issue == 6)
            files[5].second = "RIFFshort";
        if (issue == 7)
            files[0].first = "scripts/../defines.ini";
        if (issue == 8)
            files[4].second += "label done\n";
        if (issue == 9)
            files[5].first = "scripts/../../media";
        if (issue == 10)
            files[5].second = string(12, 0);
        string out = "tskforce"s + little(unsigned(files.size())), payload;
        unsigned pos = unsigned(12 + 268 * files.size());
        for (size_t i = 0; i < files.size(); ++i) {
            auto &[key, data] = files[i];
            key.resize(256);
            string blob = i == 3 ? literals(data) : data;
            if (issue == 11 && i == 3)
                blob.pop_back();
            if (issue == 12 && i == 3)
                blob += char(0);
            if (issue == 13 && i == 3)
                blob = "\0\xef\xff"s;
            auto offset = pos + unsigned(payload.size());
            if (issue == 14 && i == 2)
                offset = pos;
            out += key + little(offset) + little(unsigned(data.size())) +
                   little(unsigned(blob.size()));
            payload += blob;
        }
        return out + payload;
    };
    for (int choice = 0; choice < 2; ++choice) {
        Game game(host, root / ("route" + to_string(choice)));
        string pre = choice ? "se 0,\"sound\\tone.wav\",play_once\r\n" : "";
        game.add("story.dat", archive(pre + opener, 0));
        game.add("taskforce.xml", xml);
        game.check("taskforce", true);
        game.expect("Enter", "Arrival");
        game.expect("Enter", "East");
        game.expect("F5", "已快存");
        if (choice)
            game.key("ArrowDown");
        game.expect("Enter", choice ? "West arrival" : "East arrival");
        game.expect("Enter", "Finish");
        game.expect("F9", "East");
        if (!choice)
            game.key("ArrowDown");
        game.expect("Enter", choice ? "East arrival" : "West arrival");
        game.key("F5");
        game.expect("Enter", "Finish");
        game.expect("F9", choice ? "East arrival" : "West arrival");
        game.expect("Enter", "Finish");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
    vector<string> bad = {"unknown 4\n",
                          "goto missing\n",
                          "gosub missing\n",
                          "@missing\n",
                          "goto spin\nlabel spin\ngoto spin\n",
                          "a=1/0\n",
                          "a=2147483647+1\n",
                          "if 1 then goto nowhere\n",
                          "select s,\"broken\n",
                          "return\n",
                          "wait 999999999\n",
                          "bg \"unknown.png\"\n",
                          "voice \"NONE\"\n",
                          "layer_movie_load 3,\"../invalid.mpg\",1\n",
                          "for v=1 to 9\n",
                          "layer_reference_set 2,3\nlayer_reference_set 3,2\n",
                          "quit\n",
                          "date_set 2023,2,29\n",
                          "getbutton result\n",
                          "se 8,\"sound\\tone.wav\",1\n"};
    for (size_t i = 0; i < bad.size(); ++i) {
        Game game(host, root / ("invalid" + to_string(i)));
        game.add("taskforce.xml", xml);
        game.add("Story.DAT", archive(bad[i] + opener, 0));
        game.check("taskforce", false);
    }
    for (int n = 1; n <= 17; ++n) {
        Game game(host, root / ("pack" + to_string(n)));
        string cfg = xml;
        if (n == 15)
            cfg.replace(cfg.find("800"), 3, "-1");
        if (n == 16)
            cfg.replace(cfg.find("Story"), 5, "Other");
        if (n == 17)
            cfg += "<title>";
        game.add("TASKFORCE.XML", cfg);
        string pre = n == 6 || n == 10 ? "se 0,\"sound\\tone.wav\",1\n" : "";
        game.add("story.dat", archive(pre + opener, n));
        game.check("taskforce", false);
    }
}
} // namespace native_scenarios
