// Feed a UnityFS scenario bundle on stdin. Exercise the C++20 scenario player
// directly against liblzma.so / lzma.dll without modifying any save slot.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <dlfcn.h>
#endif
#include "scenario.hpp"

using namespace ocha::unity;

static Arena g_arena{};
static FileIndex g_files{};
static Project g_project{};
static ResourceTable g_res{};
static ScriptBook g_book{};
static LzmaLibrary g_lzma{};
static Bank g_bank{};
static ScenarioPlayer g_player{g_bank};
static u32 g_routes = 0, g_shortest = ~0u, g_longest = 0;

static void walk(u32 lines) {
    while (!g_player.story.ended && !g_player.story.choices) {
        assert(lines < static_cast<u32>(g_book.rowCount));
        assert(g_player.story.line && *g_player.story.line->text);
        ++lines;
        assert(g_player.advance(g_book, g_res));
    }
    if (g_player.story.ended) {
        ++g_routes;
        if (lines < g_shortest)
            g_shortest = lines;
        if (lines > g_longest)
            g_longest = lines;
        return;
    }
    if (!g_player.story.selection)
        std::printf("First choice after %u lines\n", lines);
    const Story split = g_player.story;
    for (int i = 0; i < split.choices; ++i) {
        g_player.story = split;
        assert(*g_book.rows[g_player.story.pc + i].text && g_player.choose(g_book, g_res, i));
        const auto bookmark = g_player.bookmark(g_book);
        const Row *expected = g_player.story.line;
        assert(g_player.restore(g_book, g_res, bookmark));
        assert(g_player.story.line == expected && g_player.story.pc == bookmark.line);
        assert(g_player.story.decisions == bookmark.decisions);
        walk(lines);
    }
}

int main(int argc, char **argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    assert(argc >= 2 && argv[1] && *argv[1]);
    const char *lzmaPath = argv[1];
    OchaHost stubHost{};
    stubHost.abi = OCHA_ABI;
    stubHost.size = sizeof(OchaHost);
    stubHost.context = const_cast<char *>(lzmaPath);
    stubHost.lib_path = [](void *ctx, const char *name) -> const char * {
        return (name && ocha_equal(name, "lzma")) ? static_cast<const char *>(ctx) : nullptr;
    };
    stubHost.lib_open = [](void *ctx, const char *name) -> void * {
        if (!name || !ocha_equal(name, "lzma"))
            return nullptr;
#ifdef _WIN32
        return static_cast<void *>(LoadLibraryA(static_cast<const char *>(ctx)));
#else
        return ::dlopen(static_cast<const char *>(ctx), RTLD_LAZY | RTLD_LOCAL);
#endif
    };
    stubHost.lib_sym = [](void *, void *handle, const char *sym) -> void * {
        if (!handle || !sym)
            return nullptr;
#ifdef _WIN32
        return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(handle), sym));
#else
        return ::dlsym(handle, sym);
#endif
    };
    stubHost.lib_close = [](void *, void *handle) {
        if (!handle)
            return;
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(handle));
#else
        ::dlclose(handle);
#endif
    };

    auto *input = static_cast<u8 *>(std::malloc(64u << 20));
    assert(input);
    const u32 length = static_cast<u32>(std::fread(input, 1, 64u << 20, stdin));
    const char *tmpPath = "build/routes-stdin.bundle";
    FILE *out = openBinary(tmpPath, "wb");
    assert(out);
    assert(std::fwrite(input, 1, length, out) == length);
    std::fclose(out);
    std::free(input);

    g_files.capacity = 1;
    g_files.count = 1;
    g_files.entries = static_cast<FileIndex::Entry *>(g_arena.alloc(sizeof(FileIndex::Entry)));
    g_files.entries[0] = {g_arena.dupStr("sample.scenarios.asset", 22),
                          g_arena.dupStr(tmpPath, ocha_len(tmpPath)), 22};
    g_project.managersRel = "sample.scenarios.asset";
    g_project.prefix = 0;
    g_res.table = static_cast<Ref *>(g_arena.alloc((ResourceTable::kMask + 1u) * sizeof(Ref)));
    assert(g_book.load(g_arena, g_files, g_project, g_res, g_lzma, &stubHost));
    assert(g_lzma.loaded());
    assert(g_player.begin(g_book, g_res));
    walk(0);
    std::printf("Utage C++20: %d sheets, %d rows, %u branch routes, %u-%u dialogue stops\n",
                g_book.sheetCount, g_book.rowCount, g_routes, g_shortest, g_longest);
    assert(g_routes == 36);
    g_lzma.unload();
    g_arena.reset();
    std::remove(tmpPath);
    return 0;
}
