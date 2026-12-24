#include "engine.hpp"
#include "frame_json.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

static void writeText(const fs::path &p, const std::string &content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out << content;
}

static void writeBytes(const fs::path &p, std::size_t n) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    std::string zeros(n, '\0');
    out.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
}

static void testDetection(const std::string &codeDir, const fs::path &workDir,
                          const std::string &directPlugin) {
    fs::path game1 = workDir / "game_nested";
    writeBytes(game1 / "data/level0", 8);
    writeBytes(game1 / "data/sub/NewPlayer_Data/globalgamemanagers", 4);
    writeText(game1 / "data/sub/NewPlayer_Data/app.info", "Company\nAnother game");
    writeBytes(game1 / "data/sub/NewPlayer_Data/sharedassets0.assets", 4);
    writeText(game1 / "title.txt", "archive");
    writeText(game1 / "index.tsv",
              "8\tlevel0\n"
              "4\tsub/NewPlayer_Data/globalgamemanagers\n"
              "20\tsub/NewPlayer_Data/app.info\n"
              "4\tsub/NewPlayer_Data/sharedassets0.assets\n");

    ocha::Engine eng(codeDir, &directPlugin);
    std::string report = eng.analyze(game1.string(), true);
    assert(report.find("engine_id\tunity\n") != std::string::npos);
    assert(report.find("title\tAnother game\n") != std::string::npos);
    assert(report.find("playable\tno\n") != std::string::npos);

    fs::path game2 = workDir / "game_other";
    writeBytes(game2 / "data/readme.md", 1);
    writeText(game2 / "title.txt", "not-unity");
    writeText(game2 / "index.tsv", "1\treadme.md\n");
    std::string report2 = eng.analyze(game2.string(), true);
    assert(report2.find("engine_id\t\n") != std::string::npos);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::cerr << "usage: native_test <plugin_bin> <workdir> [fixture]\n";
        return 2;
    }
    const std::string pluginPath = argv[1];
    const fs::path workDir = argv[2];
    const fs::path codeDir = workDir / "code";
    fs::create_directories(codeDir / "plugins");

    // 1. Inspect standalone plugin binary and verify immediate unload.
    std::string inspected = ocha::Engine::inspectPlugin(pluginPath);
    assert(inspected.rfind("engines\tunity\t", 0) == 0);
    assert(inspected.find(pluginPath) != std::string::npos);
    std::cout << "Inspect OK: " << inspected << "\n";

    // 2. Empty catalog, built-in lib_path & unified ElfModule loader (lib_open/lib_sym/lib_close).
    {
        ocha::Engine empty(codeDir.string());
        assert(empty.catalog().empty());
        assert(!empty.builtinLibDir().empty());
        std::string lzmaPath = empty.resolveLib("lzma");
        assert(!lzmaPath.empty() && fs::is_regular_file(lzmaPath));
        assert(empty.resolveLib("lzma.dll") == lzmaPath);
        assert(empty.resolveLib("liblzma.so").empty());
        assert(empty.resolveLib("../lzma").empty());
        assert(empty.resolveLib("sub/lzma").empty());
        assert(empty.resolveLib("missing_lib").empty());
        void *h = empty.openLib("lzma");
        assert(h != nullptr);
        assert(empty.libSymbol(h, "LzmaDecode") != nullptr);
        assert(empty.libSymbol(h, "NoSuchSymbol") == nullptr);
        empty.closeLib(h);
        empty.closeLib(h); // Double-close must be a safe no-op.
        try {
            ocha::Engine::inspectPlugin(lzmaPath);
            assert(false && "library without a registration entry accepted");
        } catch (const std::runtime_error &error) {
            assert(std::string(error.what()).find("ocha_module_register") != std::string::npos);
        }
        void *vh = empty.openLib("vorbis");
        assert(vh != nullptr);
        assert(empty.libSymbol(vh, "ocha_fsb5_vorbis_decode") != nullptr);
        assert(empty.libSymbol(vh, "ocha_fsb5_vorbis_free") != nullptr);
        empty.closeLib(vh);
        assert(empty.openLib("missing_lib") == nullptr);
        std::cout << "Built-in lib_path & ElfModule lib_open/sym/close OK (lzma + vorbis): "
                  << lzmaPath << "\n";
    }

    // 3. Direct path loading without copying into plugins/ folder.
    testDetection(codeDir.string(), workDir, pluginPath);
    std::cout << "Direct path detection OK.\n";

    // 4. Manifest with path= pointing to external plugin file.
    fs::path unityDir = codeDir / "plugins/unity";
    const std::string manifest = "id=unity\nname=Unity\nversion=0.2.0\nabi=8\nkind=engine\n"
                                 "path=" + pluginPath + "\ndescription=GPU=EGL/GLES3\n";
    writeText(codeDir / "plugins/active.txt", "unity\n");
    for (auto extra : {"abi=8", " entry=other.dll", "entry=other.dll", "name =Other", "missing separator"}) {
        writeText(unityDir / "ocha.ini", manifest + extra);
        try {
            ocha::Engine invalid(codeDir.string());
            assert(false && "invalid manifest accepted");
        } catch (const std::runtime_error &) {}
    }
    writeText(unityDir / "ocha.ini", "\xef\xbb\xbf" + manifest);
    {
        ocha::Engine eng(codeDir.string());
        std::string cat = eng.catalog();
        assert(cat.find("engines\tunity\tUnity\t") != std::string::npos);
        assert(cat.find("GPU=EGL/GLES3") != std::string::npos);
        assert(cat.find(pluginPath) != std::string::npos);
        std::string r1 = eng.analyze((workDir / "game_nested").string(), true);
        std::string r2 = eng.analyze((workDir / "game_nested").string(), true);
        assert(r1 == r2);

        // Verify native SDK input bindings directly on Engine.
        assert(eng.resolveAction("Enter", OCHA_DEV_KEY) == OCHA_ACT_NONE); // No game has started yet.
        assert(eng.bindInput(OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Enter", "Confirm") == 0);
        assert(eng.bindInput(OCHA_ACT_BACK, OCHA_DEV_GAMEPAD, "Enter", "Back") == 0);
        assert(eng.resolveAction("Enter", OCHA_DEV_KEY) == OCHA_ACT_CONFIRM);
        assert(eng.resolveAction("Enter", OCHA_DEV_GAMEPAD) == OCHA_ACT_BACK);
        assert(eng.resolveAction("Enter", 0) == OCHA_ACT_NONE);
        assert(!eng.dispatchInput("GamepadA", OCHA_PHASE_UP, 0, 0, 0));
        assert(!eng.dispatchInput("Enter", 0, 0, 0, OCHA_DEV_KEY));
        assert(!eng.dispatchInput("", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY));
        assert(eng.bindInput(OCHA_ACT_USER + 1, OCHA_DEV_KEY, "KeyX", "Custom") == 0);
        assert(eng.resolveAction("KeyX", OCHA_DEV_KEY) == OCHA_ACT_USER + 1);
        eng.unbindInput(OCHA_ACT_USER + 1);
        assert(eng.resolveAction("KeyX", OCHA_DEV_KEY) == OCHA_ACT_NONE);
        for (int i = 2; i < int(OCHA_MAX_CONTROLS); ++i)
            assert(!eng.bindInput(1000 + i, OCHA_DEV_KEY, "Key" + std::to_string(i)));
        assert(eng.bindInput(5000, OCHA_DEV_KEY, "Extra") < 0);
        eng.unbindInput(1042);
        assert(!eng.bindInput(5000, OCHA_DEV_KEY, "Extra"));
        assert(eng.resolveAction("Extra", OCHA_DEV_KEY) == 5000);
        for (int i = 2; i < int(OCHA_MAX_CONTROLS); ++i)
            assert(eng.resolveAction("Key" + std::to_string(i), OCHA_DEV_KEY) == (i == 42 ? 0 : 1000 + i));
        assert(eng.resolveAction("Enter", OCHA_DEV_KEY) == OCHA_ACT_CONFIRM);
        assert(eng.resolveAction("Enter", OCHA_DEV_GAMEPAD) == OCHA_ACT_BACK);
        assert(eng.viewWidth() == OCHA_LOGICAL_WIDTH && eng.viewHeight() == OCHA_LOGICAL_HEIGHT);
    }
    assert(fs::exists(pluginPath));
    std::cout << "Path-manifest catalog, repeated analyze & native input bindings OK.\n";

    // 5. Optional fixture regression test.
    if (argc >= 4) {
        fs::path fixture = argv[3];
        fs::path game = workDir / "fixture_game";
        fs::create_directories(game / "data");
        std::string idx;
        for (auto &entry : fs::recursive_directory_iterator(fixture)) {
            if (!entry.is_regular_file())
                continue;
            const auto rel = fs::relative(entry.path(), fixture);
            fs::path dst = game / "data" / rel;
            fs::create_directories(dst.parent_path());
            fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing);
            const auto utf8 = rel.generic_u8string();
            idx += std::to_string(entry.file_size()) + "\t";
            idx.append(reinterpret_cast<const char *>(utf8.data()), utf8.size());
            idx += '\n';
        }
        writeText(game / "title.txt", "fixture");
        writeText(game / "index.tsv", idx);

        // Disabled loader must throw.
        {
            std::string none;
            ocha::Engine disabled(codeDir.string(), &none);
            bool threw = false;
            try {
                disabled.open(game.string());
            } catch (const std::exception &) {
                threw = true;
            }
            assert(threw);
        }

        // Open, attach surface, render control response, detach surface, stop.
        {
            std::string enabled = "unity";
            ocha::Engine eng(codeDir.string(), &enabled);
            ocha::test::FrameSession session(eng);
            session.open(game.string());
            eng.setSurface(reinterpret_cast<void *>(0x1), 1920, 1080);
            std::string json = session.frame();
            assert(json.find("\"width\":1920") != std::string::npos);
            assert(json.find("\"height\":1080") != std::string::npos);
            eng.setSurface(nullptr, 0, 0);
            OchaEvent stopEv{};
            stopEv.type = OCHA_STOP;
            assert(!eng.dispatch(stopEv));
        }
        std::cout << "Fixture zero-copy surface open/attach/detach/stop OK.\n";
    }

    return 0;
}
