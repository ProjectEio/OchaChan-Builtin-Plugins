#pragma once
namespace native_scenarios {
static void playNekopack(ocha::Engine &host, const fs::path &root) {
    // The script pair is necessary. A random colon in an unrelated .txt must
    // not turn an ordinary directory into a NEKOPACK game.
    const string jp = ":Sora:\r\n\x81\x75\x82\xa0\x81\x76\r\n";
    const string script = jp + "The wind rises.\r\n:Guide:\r\nFollow me.";
    const vector<string> cases = {
        script,
        ":Guide:\nFollow me.\n\nQuiet.\n:Sora:\nHome.",
        ":Sora:",
        ":Sora:\n:Guide:\nline",
        ":Sora:voice\nline",
        "::\nline",
        script + "\n #jump next",
        script + "\n.select",
        script + "\n;unknown",
        script + "\n\tmacro",
        script + "\n:Guide:\n\x81"s,
        script + "\nline\0end"s,
        ":Guide:\n" + string(4100, 'a'),
        "ordinary: notes",
        ":\nbody",
        script + "\n:  :\nline",
        script + "\n:Name:tail:\nbody",
    };
    for (size_t i = 0; i < cases.size(); ++i) {
        Game game(host, root / to_string(i));
        if (i == 1)
            game.add("SCRIPT/VOICEMAP.TXT", "voice");
        game.add(i == 1 ? "SCRIPT/START.TXT" : "script/start.txt", cases[i]);
        if (i != 1)
            game.add("script/voicemap.txt", "voice");
        game.check("nekopack", i < 2);
        if (i < 2) {
            game.expect("Enter", i ? "Follow me" : "あ");
            game.key("F5");
            game.expect("Enter", i ? "Quiet" : "wind");
            game.expect("F9", i ? "Guide" : "Sora");
            game.expect("Enter", i ? "Quiet" : "wind");
            game.expect("Enter", i ? "Home" : "Follow me");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    Game plain(host, root / "unrelated");
    plain.add("script/start.txt", script);
    plain.add("other/voicemap.txt", "voice");
    put(plain.root / "index.tsv", plain.files);
    put(plain.root / "title.txt", "plain");
    assert(host.analyze(plain.root.string(), false).find("engine_id\tnekopack\n") == string::npos);
}
} // namespace native_scenarios
