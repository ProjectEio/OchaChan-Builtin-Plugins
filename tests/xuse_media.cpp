// Counts only. Never starts a game or opens a playback device.
#include "formats.hpp"
#include "../plugins/xuse/src/package.hpp"
#include "../plugins/xuse/src/banks.hpp"
#include "runtime/sound.hpp"
#include "runtime/bitmap.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <filesystem>
#include <iostream>
namespace fs = std::filesystem;

int main(int argc, char **argv) {
    using namespace xuse;
    assert(argc >= 2);
    Vorbis codec;
    codec.open = stb_vorbis_open_memory;
    codec.close = stb_vorbis_close;
    codec.samples = stb_vorbis_get_samples_float_interleaved;
    codec.info = stb_vorbis_get_info;
    codec.rewind = stb_vorbis_seek_start;
    size_t kotori = 0, graphics = 0, archiveOgg = 0, nori = 0, count = 0, archives = 0, members = 0,
           smk = 0, banks = 0, invalid = 0;
    u64 frames = 0, samples = 0;
    size_t effects = 0;
    for (int i = 1; i < argc; ++i) {
        Resources game;
        Banks audio;
        for (const auto &item : fs::recursive_directory_iterator(argv[i])) {
            if (!item.is_regular_file())
                continue;
            string path = item.path().string(), name = lower(item.path().filename().string());
            if (name.ends_with(".bin") || name == "v0000") {
                u8 magic[8]{};
                if (ocha::runtime::readFileAt(path.c_str(), 0, magic, 8) == 8 &&
                    !memcmp(magic, "KOTOR", 5) && (magic[5] == 'I' || magic[5] == 'i') &&
                    !magic[6] && magic[7] == 0x1a) {
                    Kotori k;
                    if (!k.read(path)) {
                        cerr << "index error " << name << endl;
                        ++invalid;
                    }
                    kotori += k.items.size();
                    continue;
                }
            }
            if (name.starts_with("bv") || name.starts_with("silent.") ||
                (name.starts_with("k0") &&
                 (name.size() == 5 || name.ends_with(".xs2") || name.ends_with(".bin")))) {
                if (!audio.mount(game, name, path)) {
                    cerr << "bank error " << name << endl;
                    ++invalid;
                } else
                    ++banks;
            }
            if (!name.ends_with(".arc") && !name.ends_with(".xarc"))
                continue;
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(path.c_str(), pack)) {
                cerr << "XARC error " << name << endl;
                ++invalid;
                continue;
            }
            ++archives;
            for (auto &file : pack.entries) {
                ++members;
                auto raw = Entry{path, u32(file.offset), u32(file.size)}.read();
                if (raw.size() < 4)
                    continue;
                if (raw.size() >= 42 && !memcmp(raw.data(), "SMK ", 4))
                    ++smk;
                if (raw.size() >= 42 && !memcmp(raw.data(), "NORI", 4))
                    ++nori;
                if (!memcmp(raw.data(), "OggS", 4)) {
                    game.put(name + "/" + file.name + ".ogg",
                             Entry{path, u32(file.offset), u32(file.size)});
                    ++archiveOgg;
                } else if (!memcmp(raw.data(), "\x89PNG", 4)) {
                    ocha::runtime::Bitmap bitmap;
                    size_t budget = 8u << 20;
                    if (!bitmap.decode(raw, budget))
                        ++invalid;
                    else
                        ++graphics;
                }
            }
        }
        for (auto &[key, member] : game.files) {
            Track track(codec);
            auto stem = key.substr(0, key.size() - 4);
            if (!track.open(game, stem, false)) {
                ++invalid;
                continue;
            }
            if (key.ends_with(".wav")) {
                if (track.ogg || track.rate != 44100 || track.channels != 1 || !track.refill() ||
                    track.frames != audio.sampleCounts.at(stem))
                    ++invalid;
                ++effects;
                samples += track.frames;
                continue;
            }
            if (!track.ogg) {
                ++invalid;
                continue;
            }
            u64 length = 0;
            while (track.refill()) {
                assert(track.frames && length < 500000000);
                length += track.frames;
            }
            if (!length)
                ++invalid;
            frames += length;
            ++count;
        }
        cout << "bank entries=" << audio.records.size() << " clips=" << audio.clips
             << " markers=" << audio.sampleCounts.size() << endl;
    }
    cout << "XARC=" << archives << " members=" << members << " SMK=" << smk << " NORI=" << nori
         << " PNG=" << graphics << " archiveOgg=" << archiveOgg << " XS2=" << banks
         << " Ogg=" << count << " frames=" << frames << " ADPCM=" << effects
         << " samples=" << samples << " unsupported_KOTORI=" << kotori << " invalid=" << invalid
         << endl;
    assert(!invalid && count);
}
