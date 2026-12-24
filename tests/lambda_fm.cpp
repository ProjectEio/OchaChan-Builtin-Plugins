// Exercise the publisher's MBT0 data and metadata in isolation. This sample
// is missing a voice package. The import path must still require every entry
// in BOOT.DAT. The original files and the patch remain separate.
#include "formats.hpp"
#include "../plugins/lambda/src/player.hpp"
#include "runtime/sound.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
namespace fs = std::filesystem;
using namespace lambda_cls;

static void media(const Program &p) {
    map<string, unsigned> counts;
    MessageLibrary library;
    map<unsigned, unsigned> headerFailures, pixelFailures;
    uint64_t pixels = 0, framesCount = 0;
    auto scan = [&](const Entry &entry) {
        auto bytes = entry.read(64u << 20);
        if (bytes.size() < 12) {
            ++counts["short"];
            return;
        }
        string_view sig(reinterpret_cast<const char *>(bytes.data()), 12);
        if (sig.starts_with("CLS_TEXFILE")) {
            ++counts["texture"];
            vector<Frame> info;
            if (!frames(bytes, info)) {
                ++headerFailures[le(bytes.data() + 16)];
                ++counts["invalid.header"];
                return;
            }
            for (auto &frame : info) {
                Image img;
                if (!decode(bytes, frame, img)) {
                    ++pixelFailures[bytes[frame.at + 49] + 10 * bytes[frame.at + 48]];
                    ++counts["invalid.frame"];
                    continue;
                }
                pixels += uint64_t(img.w) * img.h;
                ++framesCount;
            }
        } else if (sig.starts_with("RIFF")) {
            ++counts[waveExtent(bytes, true) ? "wave" : "invalid.wave"];
        } else if (sig.starts_with("OggS")) {
            ++counts[vorbisStream(bytes) ? "Ogg" : "invalid.ogg"];
        } else if (sig == "CLS_FILENAME") {
            string path;
            ++counts[!fileReference(bytes, path) ? "invalid.path"
                     : p.external.contains(path) ? "present"
                                                 : "unavailable"];
        } else if (sig.starts_with("MBT0")) {
            ++counts["messages"];
            Messages table;
            assert(table.parse(bytes) && library.add(std::move(table)));
        } else
            ++counts["other"];
    };
    for (auto &[key, item] : p.members)
        scan(item);
    for (auto &[key, items] : p.variants)
        for (auto &item : items)
            scan(item);
    unsigned calls = 0, remote = 0, tail = 0, expanded = 0;
    for (size_t scope = 0; scope < library.books.size(); ++scope) {
        auto &book = library.books[scope];
        for (size_t n = 0; n < book.groups.size(); ++n) {
            auto &g = book.groups[n];
            if (!g.count)
                continue;
            MessageLibrary::Expansion result;
            assert(library.append({scope, n}, result));
            expanded += unsigned(result.lines.size());
            for (auto &line : result.lines)
                assert(!line.starts_with("#MES_ADD:") && !line.starts_with("#NEXT_MES:"));
        }
        for (auto &line : book.lines) {
            if (!line.starts_with("#MES_ADD:") && !line.starts_with("#NEXT_MES:"))
                continue;
            auto symbol = library.resolve(scope, line.substr(line.find(':') + 1));
            assert(symbol);
            remote += symbol->first != scope;
            tail += line.starts_with("#NEXT_MES:");
            ++calls;
        }
    }
    cout << "Lambda links=" << calls << " remote=" << remote << " tail=" << tail
         << " expanded=" << expanded << endl;
    assert(calls == 46 && remote == 1 && tail == 2);
    assert(expanded == (p.recordCount == 2889 ? 21765u : 21813u));
    cout << "frames=" << framesCount << " pixels=" << pixels;
    for (auto &[key, n] : counts)
        cout << " " << key << '=' << n;
    for (auto &[key, n] : headerFailures)
        cout << " hd" << key << '=' << n;
    for (auto &[key, n] : pixelFailures)
        cout << " px" << key << '=' << n;
    cout << endl;
    assert(headerFailures.empty() && pixelFailures.empty());
    assert(counts["invalid.wave"] == 0 && counts["invalid.ogg"] == 0 &&
           counts["invalid.path"] == 0);
    assert(counts["present"] == 20 && counts["unavailable"] == 9 && counts["messages"] == 10);
    if (p.recordCount == 2889) {
        assert(framesCount == 2658 && pixels == 195048680 && counts["wave"] == 328);
    } else {
        assert(p.recordCount == 3243 && framesCount == 2774 && pixels == 183785976 &&
               counts["wave"] == 342 && counts["Ogg"] == 187);
    }
}

static void test(const fs::path &dir, const fs::path &update) {
    vector<string> boot;
    assert(Archive::manifest((dir / "BOOT.DAT").string(), boot) && boot.size() == 8);
    Program p;
    map<string, fs::path> paths;
    for (auto &d : {dir, update}) {
        if (d.empty())
            continue;
        for (auto &entry : fs::recursive_directory_iterator(d)) {
            if (!entry.is_regular_file())
                continue;
            auto file = entry.path();
            auto name = lower(fs::relative(file, d).generic_string());
            paths[name] = file;
            if (name.ends_with(".ogg"))
                p.addAudioPath(name, file.string());
        }
    }
    unsigned missing = 0;
    for (auto &key : boot) {
        if (!paths.contains(key)) {
            assert(key == "fm_voi_t.dat");
            ++missing;
            continue;
        }
        p.hash(key);
        if (!p.mount(paths.at(key).string())) {
            cerr << "pack " << key << " " << p.error.substr(0, 52) << endl;
            abort();
        }
    }
    assert(missing == 1);
    p.catalogs.push_back(paths.at("fm.exe").string());
    bool ok = p.compile();
    cout << "Lambda assets=" << p.recordCount << " members=" << p.members.size()
         << " variants=" << p.variants.size() << " symbols=" << p.dictionary.rows
         << " tracks=" << p.musicFiles.size() << " opening=" << p.introduction.size() << endl;
    if (!ok) {
        cerr << "Compile error " << p.error.substr(0, 28) << endl;
        abort();
    }
    assert(Player::verify(p));
    media(p);
    assert(p.dictionary.rows == 245 && p.musicFiles.size() == 29);
    assert(p.dictionary[MediaKind::Music].size() == 50);
    assert(p.dictionary[MediaKind::Effect].size() == 35);
    assert(p.dictionary[MediaKind::Picture].size() == 151);
    unsigned ambiguous = 0, found = 0;
    for (auto k : {MediaKind::Music, MediaKind::Picture, MediaKind::Effect}) {
        for (auto &[alias, id] : p.dictionary[k]) {
            string result;
            if (id.empty()) {
                ++ambiguous;
                assert(!p.lookup(k, alias, result));
                p.error.clear();
                continue;
            }
            assert(p.lookup(k, alias, result));
            if (k == MediaKind::Music)
                assert(p.musicFiles.at(id) == result);
            else
                assert(id == result);
            found += p.members.contains(result);
        }
    }
    cout << "aliases resolved=" << found << " ambiguous=" << ambiguous << endl;
    assert(ambiguous == 3 && found == (update.empty() ? 140u : 145u));
    Player player;
    player.begin(p);
    unsigned text = 0, fades = 0;
    while (player.step()) {
        assert(!player.scene.music.empty() && player.choices.empty());
        ++(player.timer ? fades : text);
        Player restored;
        assert(restored.restore(p, "", player.mark));
        assert(restored.scene.music == player.scene.music && restored.text == player.text &&
               restored.timer == player.timer);
    }
    assert(player.ended && player.error.empty() && text == 17 && fades == 1);
    Vorbis codec;
    codec.open = stb_vorbis_open_memory;
    codec.close = stb_vorbis_close;
    codec.samples = stb_vorbis_get_samples_float_interleaved;
    codec.info = stb_vorbis_get_info;
    codec.rewind = stb_vorbis_seek_start;
    Track track(codec);
    assert(track.open(p, player.scene.music, false) && track.ogg);
    unsigned samples = 0;
    float peak = 0;
    while (track.refill()) {
        for (unsigned i = 0; i < track.frames * track.channels; ++i) {
            assert(isfinite(track.pcm[i]));
            peak = max(peak, abs(track.pcm[i]));
        }
        samples += track.frames;
        track.cursor = track.frames;
    }
    cout << "Lambda opening pages=" << text << " fades=" << fades << " audio frames=" << samples
         << endl;
    assert(peak > 0 && samples == 4468800);
}
int main(int argc, char **argv) {
    assert(argc == 2);
    fs::path game(argv[1]);
    test(game, {});
    test(game, game.parent_path() / "fm-update");
    cout << "PASS Lambda original and updated opening without loading game code" << endl;
}
