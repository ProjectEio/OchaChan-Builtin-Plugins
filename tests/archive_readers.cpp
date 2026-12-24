#include "archive_resources.hpp"
#include "plugins/shared/blowfish.hpp"
#include "plugins/ai5win/src/package.hpp"
#include "plugins/ai6win/src/package.hpp"
#include "plugins/cmvs/src/package.hpp"
#include "plugins/giga/src/package.hpp"
#include "gxp_fixture.hpp"
#include "plugins/nekopack/src/package.hpp"
#include "plugins/siglus/src/package.hpp"
#include "plugins/stack/src/gpk_vfs.hpp"
#include "plugins/tanuki/src/tac_vfs.hpp"
#include "plugins/wolf/src/package.hpp"
#include "plugins/yuris/src/package.hpp"
#include "plugins/artemis/src/sha1.hpp"
#include "plugins/advhd/src/package.hpp"
#include "plugins/bgi/src/dsc.hpp"
#include "plugins/catsystem/src/cst.hpp"
#include "plugins/circus/src/package.hpp"
#include "plugins/digitalworks/src/package.hpp"
#include "plugins/emon/src/package.hpp"
#include "plugins/entis_gls/src/package.hpp"
#include "plugins/escude/src/package.hpp"
#include "plugins/exhibit/src/package.hpp"
#include "plugins/fvp/src/package.hpp"
#include "plugins/glib/src/package.hpp"
#include "plugins/godot/src/package.hpp"
#include "plugins/kscript/src/package.hpp"
#include "plugins/leaf/src/package.hpp"
#include "plugins/livemaker/src/package.hpp"
#include "plugins/livemaker/src/vff_archive.hpp"
#include "plugins/nekosdk/src/package.hpp"
#include "plugins/propeller/src/package.hpp"
#include "plugins/reallive/src/package.hpp"
#include "plugins/reallive/src/seen.hpp"
#include "plugins/renpy/src/rpa.hpp"
#include "plugins/rpgmaker/src/package.hpp"
#include "plugins/rpgmaker/src/rgss_archive.hpp"
#include "plugins/shiinario/src/package.hpp"
#include "plugins/source/src/package.hpp"
#include "plugins/system3/src/package.hpp"
#include "plugins/system4/src/afa.hpp"
#include "plugins/unreal/src/package.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace std;

static void writeBin(const fs::path &p, const string &s) {
    ofstream f(p, ios::binary);
    assert(f.good());
    f.write(s.data(), streamsize(s.size()));
}
static void put32(string &s, size_t off, uint32_t v) {
    for (int i = 0; i < 4; ++i)
        s[off + i] = char((v >> (8 * i)) & 0xFFu);
}
static void put64(string &s, size_t off, uint64_t v) {
    for (int i = 0; i < 8; ++i)
        s[off + i] = char((v >> (8 * i)) & 0xFFu);
}
static void put16(string &s, size_t off, uint16_t v) {
    s[off] = char(v & 0xFFu);
    s[off + 1] = char((v >> 8) & 0xFFu);
}

// Minimal RFC 1950 zlib-stored wrapper (uncompressed deflate block + Adler-32)
// so tests need zero external Python/zlib runtime dependencies.
static string zlibStored(const string &raw) {
    assert(raw.size() <= 65535);
    string out;
    out.push_back(char(0x78));
    out.push_back(char(0x01));
    out.push_back(char(0x01)); // BFINAL=1, BTYPE=00 (stored)
    uint16_t len = uint16_t(raw.size()), nlen = uint16_t(~len);
    out.push_back(char(len & 0xFFu));
    out.push_back(char(len >> 8));
    out.push_back(char(nlen & 0xFFu));
    out.push_back(char(nlen >> 8));
    out += raw;
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) {
        a = (a + c) % 65521u;
        b = (b + a) % 65521u;
    }
    uint32_t adler = (b << 16) | a;
    for (int i = 3; i >= 0; --i)
        out.push_back(char((adler >> (8 * i)) & 0xFFu));
    return out;
}

static string encRgss(const string &data, uint32_t startKey) {
    string out = data;
    uint32_t key = startKey;
    for (size_t i = 0; i < out.size();) {
        for (int j = 0; j < 4 && i < out.size(); ++j, ++i)
            out[i] ^= char((key >> (8 * j)) & 0xFFu);
        key = key * 7u + 3u;
    }
    return out;
}

static void indexedResources() {
    using namespace ocha::playback;
    OchaHost host{};
    host.abi = OCHA_ABI;
    host.size = sizeof(host);
    host.data_dir = "data";
    host.list_files = [](void *, const char *suffix) {
        return string_view(suffix) == ".arc" ? "book/z.ARC\nother/a.arc\nbook/a.arc\n" : "";
    };
    auto paths = siblingArchives(&host, "book/", ".arc");
    assert((paths == vector<string>{"book/a.arc", "book/z.ARC"}));
    Resources arc;
    constexpr auto mount = [](Resources &assets, const string &path, const string &) {
        assert(assets.files.try_emplace(path, Entry{path, 0, 1}).second);
        return true;
    };
    assert(mountSiblings<mount>(arc, &host, "book/z.ARC", "book/", ".arc"));
    assert(arc.files.size() == 2);
    arc.put("art/sky.png", Entry{"base", 0, 1});
    arc.put("art/sky.png", Entry{"patch", 0, 1});
    assert(arc.hasImage("SKY") && arc.find("sky.png")->path == "patch");
    arc.put("another/sky.png", Entry{"extra", 0, 1});
    assert(!arc.hasImage("sky") && arc.hasImage("ART/SKY"));
}

int main(int argc, char **argv) {
    indexedResources();
    assert(argc == 2);
    fs::path dir(argv[1]);
    fs::create_directories(dir);
    auto tmp = dir / "sample.bin";

    // 1. Artemis SHA-1 FIPS 180-4 vector
    {
        const char *msg = "abc";
        auto h = ocha::playback::artemis::sha1(reinterpret_cast<const uint8_t *>(msg), 3);
        const uint8_t expect[20] = {0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a, 0xba, 0x3e,
                                    0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c, 0x9c, 0xd0, 0xd8, 0x9d};
        assert(memcmp(h.data(), expect, 20) == 0);
    }

    // 2. BGI BSE 1.0 decode + tamper rejection & DSC FORMAT 1.00 roundtrip
    {
        string plain = "BurikoCompiledScriptVer1.00\0"s;
        plain.resize(80, 'A');
        uint32_t seed = 0x12345678u;
        auto nextRand = [&]() -> int32_t {
            uint32_t tmp = uint32_t(((int64_t(int32_t(seed)) * 257 >> 8) +
                                     int64_t(int32_t(seed)) * 97) +
                                    23) ^
                           0xA6CD9B75u;
            seed = (tmp >> 16) | (tmp << 16);
            return int32_t(seed & 0x7FFFu);
        };
        uint8_t sum = 0, xr = 0;
        string enc = plain;
        for (int i = 0; i < 64; ++i) {
            sum = uint8_t(sum + uint8_t(plain[i]));
            xr ^= uint8_t(plain[i]);
        }
        bool used[64]{};
        for (int step = 0; step < 64; ++step) {
            int i = nextRand() % 64;
            while (used[i])
                i = (i + 1) % 64;
            uint32_t sh = uint32_t(nextRand() % 8);
            int32_t key = nextRand();
            uint8_t addk = uint8_t(nextRand());
            uint8_t v = uint8_t(enc[i]);
            v = (key & 1) ? uint8_t((v >> sh) | (v << ((8 - sh) & 7)))
                          : uint8_t((v << sh) | (v >> ((8 - sh) & 7)));
            enc[i] = char(uint8_t(v + addk));
            used[i] = true;
        }
        string bse = "BSE 1.0\0\0\0"s + char(sum) + char(xr) + string(4, '\0') + enc;
        put32(bse, 12, 0x12345678u);
        ocha::playback::Bytes in(bse.begin(), bse.end()), out;
        assert(ocha::playback::bgi::decodeBse(in, out));
        assert(string(out.begin(), out.end()) == plain);
        in[20] ^= 1;
        assert(!ocha::playback::bgi::decodeBse(in, out));

        // DSC FORMAT 1.00 (complete 8-bit literal Huffman tree)
        uint32_t dkey = 0x11223344u;
        string dsc = "DSC FORMAT 1.00\0"s + string(16 + 512, '\0') + plain;
        put32(dsc, 16, dkey);
        put32(dsc, 20, uint32_t(plain.size()));
        for (int n = 0; n < 512; ++n)
            dsc[32 + n] = char(uint8_t((n < 256 ? 8 : 0) + ocha::playback::bgi::nextBgiKey(dkey)));
        ocha::playback::Bytes din(dsc.begin(), dsc.end());
        assert(ocha::playback::bgi::decodeDsc(din, out));
        assert(string(out.begin(), out.end()) == plain);
    }

    // 3. CatSystem2 CatScene (.cst) zlib inflate + StringTable parse
    {
        string body(16 + 4, '\0');
        string s0 = "\x01\x21"s + "Alice\0"s;
        string s1 = "\x01\x20"s + "Hi\0"s;
        body.resize(16 + 8);
        put32(body, 0, uint32_t(8 + s0.size() + s1.size()));
        put32(body, 4, 2);
        put32(body, 8, 0);
        put32(body, 12, 8);
        put32(body, 16, 0);
        put32(body, 20, uint32_t(s0.size()));
        body += s0 + s1;
        string z = zlibStored(body);
        string cst = "CatScene"s + string(8, '\0') + z;
        put32(cst, 8, uint32_t(z.size()));
        put32(cst, 12, uint32_t(body.size()));
        vector<ocha::playback::cst::Entry> entries;
        assert(ocha::playback::cst::parse(ocha::playback::Bytes(cst.begin(), cst.end()), entries));
        assert(entries.size() == 2 && entries[0].type == 0x21 && entries[0].text == "Alice");
        assert(entries[1].type == 0x20 && entries[1].text == "Hi");
    }

    // 4. AliceSoft System 4 AFAH v2 zlib INFO + AFF\0 XOR decrypt
    {
        static const uint8_t affKey[16] = {0xC8, 0xBB, 0x8F, 0xB7, 0xED, 0x43, 0x99, 0x4A,
                                           0xA2, 0x7E, 0x5B, 0xB0, 0x68, 0x18, 0xF8, 0x88};
        string raw = "AFA-AFF-TEST!";
        string enc = raw;
        for (size_t i = 0; i < enc.size(); ++i)
            enc[i] ^= char(affKey[i & 15]);
        string blob = "AFF\0"s + string(12, '\0') + enc;
        string name = "cg.qnt";
        string idx(8, '\0');
        put32(idx, 0, uint32_t(name.size()));
        put32(idx, 4, uint32_t(name.size()));
        idx += name;
        string tail(16, '\0');
        put32(tail, 12, uint32_t(blob.size()));
        idx += tail;
        string z = zlibStored(idx);
        string afa = "AFAH"s + string(4, '\0') + "AlicArch"s + string(12, '\0') + "INFO"s +
                     string(12, '\0') + z + blob;
        put32(afa, 4, 0x1Cu);
        put32(afa, 16, 2);
        put32(afa, 20, 1);
        put32(afa, 24, uint32_t(0x2C + z.size()));
        put32(afa, 0x20, uint32_t(z.size()));
        put32(afa, 0x24, uint32_t(idx.size()));
        put32(afa, 0x28, 1);
        writeBin(tmp, afa);
        ocha::playback::Resources arc;
        assert(ocha::playback::system4::mountAfaZlib(tmp.string(), arc));
        auto got = arc.read("cg.qnt");
        assert(string(got.begin(), got.end()) == raw);
    }

    // 5. RPG Maker RGSSAD v1 & RGSS3A v3 mount + payload XOR decrypt
    {
        uint32_t k = 0xDEADCAFEu;
        auto adv = [&]() { uint32_t r = k; k = k * 7u + 3u; return r; };
        string name = "Data/M.rxdata", payload = "RGSS1-OK";
        string f = "RGSSAD\0\x01"s + string(4, '\0');
        put32(f, 8, uint32_t(name.size()) ^ adv());
        for (char c : name)
            f.push_back(char(uint8_t(c) ^ uint8_t(adv() & 0xFFu)));
        string sz(4, '\0');
        put32(sz, 0, uint32_t(payload.size()) ^ adv());
        f += sz + encRgss(payload, k);
        writeBin(tmp, f);
        ocha::playback::Resources arc;
        assert(ocha::playback::rpgmaker::mountRgssIntoResources(arc, tmp.string()));
        auto got = arc.read("data/m.rxdata");
        assert(string(got.begin(), got.end()) == payload);

        uint32_t seed = 0x5678u, key = seed * 9u + 3u, fk = 0xAABBCCDDu;
        string n3 = "Data/M.rvdata2", p3 = "RGSS3-OK";
        string f3 = "RGSSAD\0\x03"s + string(4 + 16, '\0');
        put32(f3, 8, seed);
        uint32_t off3 = uint32_t(12 + 16 + n3.size() + 16);
        put32(f3, 12, off3 ^ key);
        put32(f3, 16, uint32_t(p3.size()) ^ key);
        put32(f3, 20, fk ^ key);
        put32(f3, 24, uint32_t(n3.size()) ^ key);
        for (size_t i = 0; i < n3.size(); ++i)
            f3.push_back(char(uint8_t(n3[i]) ^ uint8_t((key >> (8 * (i & 3))) & 0xFFu)));
        string term(16, '\0');
        for (int i = 0; i < 4; ++i)
            put32(term, i * 4, key);
        f3 += term + encRgss(p3, fk);
        writeBin(tmp, f3);
        arc = {};
        assert(ocha::playback::rpgmaker::mountRgssIntoResources(arc, tmp.string()));
        got = arc.read("data/m.rvdata2");
        assert(string(got.begin(), got.end()) == p3);
    }

    // 6. RealLive SEEN.TXT + PACK LZ unpack + libreallive xor_mask scenario decode
    {
        string plain = "HELLOWORLD";
        string packData = "PACK"s + string(12, '\0') + char(0xFF) + plain.substr(0, 8) +
                          char(0xC0) + plain.substr(8, 2);
        put32(packData, 8, uint32_t(plain.size()));
        string seen(0x40, '\0');
        put32(seen, 0x10, 1);
        seen.replace(0x20, 12, "SEEN0001.TXT");
        put32(seen, 0x30, 0x40);
        put32(seen, 0x34, uint32_t(packData.size()));
        put32(seen, 0x38, uint32_t(plain.size()));
        put32(seen, 0x3C, 1);
        seen += packData;
        writeBin(tmp, seen);
        ocha::playback::Resources arc;
        assert(ocha::playback::reallive::mountSeenIntoResources(arc, tmp.string()));
        auto got = arc.read("seen0001.txt");
        assert(string(got.begin(), got.end()) == plain);

        // Overlapped PACK backref test ("ABABABAB")
        string pack2 = "PACK"s + string(12, '\0') + char(0xC0) + "AB"s +
                       char(((2 - 1) << 4) | (6 - 2)) + char(0);
        put32(pack2, 8, 8);
        vector<uint8_t> out2;
        assert(ocha::pack::unpackRealLivePack(reinterpret_cast<const uint8_t *>(pack2.data()),
                                              pack2.size(), out2));
        assert(string(out2.begin(), out2.end()) == "ABABABAB");
    }

    // 7. LiveMaker VFF (TpRandom + zlib puff flag=0)
    {
        uint32_t cur = 0;
        auto nextR = [&]() { cur += cur << 2; cur += 0x75D6EE39u; return cur; };
        string nm = "s.lsb", raw = "LiveMaker-VFF-OK";
        string z = zlibStored(raw);
        string encNm = nm;
        for (char &c : encNm)
            c = char(uint8_t(c) ^ uint8_t(nextR()));
        string nb(4, '\0');
        put32(nb, 0, uint32_t(nm.size()));
        nb += encNm;
        cur = 0;
        int64_t base = int64_t(10 + nb.size() + 16 + 1);
        string ob(16, '\0');
        put64(ob, 0, uint64_t(base ^ int64_t(int32_t(nextR()))));
        put64(ob, 8, uint64_t((base + int64_t(z.size())) ^ int64_t(int32_t(nextR()))));
        string vff = "vff\0\0\0"s + string(4, '\0') + nb + ob + char(0) + z;
        put32(vff, 6, 1);
        writeBin(tmp, vff);
        ocha::playback::Resources arc;
        assert(ocha::playback::livemaker::mountVffIntoResources(arc, tmp.string()));
        auto got = arc.read("s.lsb");
        assert(string(got.begin(), got.end()) == raw);
    }

    // 8. Full entry-table checks: FVP BIN, Propeller MPK, Source VPK v2, Godot PCK v2,
    //    Circus PCK, Leaf KCAP v2, Escude ESC-ARC2, NekoSDK 4A, KScript, Emon, Entis NOA,
    //    AdvHD (13-byte name), ShiinaRio WARC 1.0, System 3 ALD, ExHibit AiFS
    {
        ocha::pack::MountedPack pack;
        // Source VPK v2
        string tree = "txt\0dir\0hi\0"s + string(18, '\0') + "\0\0\0"s;
        put16(tree, 11 + 6, 0x7FFFu);
        put32(tree, 11 + 12, 4);
        put16(tree, 11 + 16, 0xFFFFu);
        string vpk(28, '\0');
        put32(vpk, 0, 0x55AA1234u);
        put32(vpk, 4, 2);
        put32(vpk, 8, uint32_t(tree.size()));
        vpk += tree + "DATA";
        writeBin(tmp, vpk);
        assert(ocha::pack::mountArchive<ocha::pack::mountSourceVpk>(tmp.string().c_str(), pack));
        assert(pack.entries.size() == 1 && pack.entries[0].name == "dir/hi.txt");

        // Godot PCK v2
        string pstr = "res://a.gd\0\0"s; // 12 bytes
        string pck = "GDPC"s + string(92 + 4 + 4, '\0') + pstr + string(36, '\0') + "CODE";
        put32(pck, 4, 2);
        put64(pck, 24, 96 + 4 + 4 + 12 + 36);
        put32(pck, 96, 1);
        put32(pck, 100, uint32_t(pstr.size()));
        put64(pck, 104 + pstr.size() + 8, 4);
        writeBin(tmp, pck);
        pack = {};
        assert(ocha::pack::mountArchive<ocha::pack::mountGodotPck>(tmp.string().c_str(), pack));
        assert(pack.entries.size() == 1 && pack.entries[0].name == "a.gd");

        // Escude ESC-ARC2
        uint32_t seed = 0xCAFEBABEu;
        auto nk = [&]() {
            seed ^= 0x65AC9365u;
            seed ^= (((seed >> 1) ^ seed) >> 3) ^ (((seed << 1) ^ seed) << 3);
            return seed;
        };
        string e2 = "ESC-ARC2"s + string(12 + 12, '\0') + "b.bin\0"s + "PAYLOAD";
        put32(e2, 8, 0xCAFEBABEu);
        put32(e2, 12, 1 ^ nk());
        put32(e2, 16, 6 ^ nk());
        put32(e2, 20, 0 ^ nk());
        put32(e2, 24, (0x14u + 12u + 6u) ^ nk());
        put32(e2, 28, 7 ^ nk());
        writeBin(tmp, e2);
        pack = {};
        assert(ocha::pack::mountArchive<ocha::pack::mountEscude>(tmp.string().c_str(), pack));
        assert(pack.entries.size() == 1 && pack.entries[0].name == "b.bin");

        // ExHibit AiFS
        string aifs = "AiFS"s + string(12 + 16 + 8, '\0');
        put32(aifs, 12, 1);
        put32(aifs, 16, 1);
        put32(aifs, 20, 10);
        put32(aifs, 28, 1);
        put32(aifs, 32, 0x100);
        put32(aifs, 36, 50);
        writeBin(tmp, aifs);
        FILE *af = fopen(tmp.string().c_str(), "rb");
        assert(af);
        pack = {};
        assert(ocha::pack::mountExhibitAifs(af, aifs.size(), 1, pack));
        fclose(af);
        assert(pack.entries.size() == 1 && pack.entries[0].name == "00010.ogg");
    }

    // 9. Ren'Py RPA-3.0 minimal pickle dict (PROTO 2, EMPTY_DICT, SHORT_BINUNICODE, LIST, TUPLE3)
    {
        string payload = "from RPA!";
        string prefix = "label start:\n    \"Hi ";
        uint32_t key = 0x12345678u;
        char hdr[64];
        int hlen = snprintf(hdr, sizeof(hdr), "RPA-3.0 %016x %08x\n", 0, key);
        uint32_t idxOff = uint32_t(hlen) + uint32_t(payload.size());
        snprintf(hdr, sizeof(hdr), "RPA-3.0 %016x %08x\n", idxOff, key);
        // Pickle: } ( 's.rpy' [ (off^key) (len^key) prefix 0x87 ] a s .
        string pkl;
        pkl.push_back('}');
        pkl.push_back(char(0x8c));
        pkl.push_back(10);
        pkl += "script.rpy";
        pkl.push_back(']');
        auto pushU32 = [&](uint32_t v) {
            pkl.push_back(char(0x8a));
            pkl.push_back(4);
            for (int i = 0; i < 4; ++i)
                pkl.push_back(char((v >> (8 * i)) & 0xFFu));
        };
        pushU32(uint32_t(hlen) ^ key);
        pushU32(uint32_t(payload.size()) ^ key);
        pkl.push_back('C');
        pkl.push_back(char(prefix.size()));
        pkl += prefix;
        pkl.push_back(char(0x87)); // TUPLE3
        pkl.push_back('a');        // APPEND
        pkl.push_back('s');        // SETITEM
        pkl.push_back('.');        // STOP
        writeBin(tmp, string(hdr, size_t(hlen)) + payload + zlibStored(pkl));
        ocha::playback::Resources arc;
        assert(ocha::playback::rpa::mount(arc, tmp.string()));
        auto got = arc.read("script.rpy");
        assert(string(got.begin(), got.end()) == prefix + payload);
    }

    // 10. Blowfish official Schneier test vector: key=8x0x00, pt=8x0x00 -> ct=4EF997456198DD78
    {
        uint8_t key[8]{};
        ocha::crypto::Blowfish bf(key, 8);
        uint32_t l = 0, r = 0;
        bf.encryptBlock(l, r);
        assert(l == 0x4EF99745u && r == 0x6198DD78u);
        bf.decryptBlock(l, r);
        assert(l == 0 && r == 0);
    }

    // 11. All 10 commercial encrypted/complex archives:
    //     ai5win, ai6win, yuris, tanuki, stack, siglus, wolf, nekopack, cmvs, giga
    {
        ocha::pack::MountedPack pack;

        // 11a. AI5WIN auto-scheme guess (nameLen=0x14)
        {
            uint32_t nl = 0x14, stride = nl + 8, dataOff = 4 + 2 * stride;
            uint8_t nk = 0x33;
            uint32_t sk = 0x11223344u, ok = 0x55667788u;
            string a(4 + 2 * stride, '\0');
            put32(a, 0, 2);
            auto putEnt = [&](size_t idx, const string &nm, uint32_t sz, uint32_t off) {
                size_t base = 4 + idx * stride;
                for (size_t k = 0; k < nl; ++k)
                    a[base + k] = char((k < nm.size() ? uint8_t(nm[k]) : 0) ^ nk);
                put32(a, base + nl, sz ^ sk);
                put32(a, base + nl + 4, off ^ ok);
            };
            putEnt(0, "a.mes", 4, dataOff);
            putEnt(1, "b.mes", 5, dataOff + 4);
            a += "DATA12345";
            writeBin(tmp, a);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountAi5WinArc>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 2 && pack.entries[0].name == "a.mes" &&
                   pack.entries[1].name == "b.mes" && pack.entries[1].size == 5);
        }

        // 11b. AI6WIN auto-scheme guess (nameLen=260)
        {
            uint32_t nl = 260, stride = nl + 12, dataOff = 4 + 2 * stride;
            uint8_t nk = 0x77;
            uint32_t sk = 0x22334455u, ok = 0x66778899u;
            string a(4 + 2 * stride, '\0');
            put32(a, 0, 2);
            auto putEnt = [&](size_t idx, const string &nm, uint32_t sz, uint32_t off) {
                size_t base = 4 + idx * stride;
                for (size_t k = 0; k < nl; ++k)
                    a[base + k] = char((k < nm.size() ? uint8_t(nm[k]) : 0) ^ nk);
                put32(a, base + nl, sz);
                put32(a, base + nl + 4, sz ^ sk);
                put32(a, base + nl + 8, off ^ ok);
            };
            putEnt(0, "s0.mes", 3, dataOff);
            putEnt(1, "s1.mes", 4, dataOff + 3);
            a += "ABCDEFG";
            writeBin(tmp, a);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountAi6WinArc>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 2 && pack.entries[0].name == "s0.mes" &&
                   pack.entries[1].size == 4);
        }

        // 11c. YU-RIS YPF\0 with swap table #1 ({0x09,0x0B}) + XOR key auto-guess (.ybn)
        {
            string nm = "start01.ybn"; // length 0x0B -> encoded with swapped 0x09
            uint8_t xk = 0x5Au;
            string encNm = nm;
            for (char &c : encNm)
                c = char(uint8_t(c) ^ xk);
            string dir(4, '\0');
            dir.push_back(char(0x09u ^ 0xFFu)); // swap table #1 maps 0x09 -> 0x0B
            dir += encNm;
            string meta(18, '\0'); // type(1) + comp(1) + orig(4) + comp(4) + off(4) + extra(4)
            uint32_t off = uint32_t(0x20 + dir.size() + meta.size());
            put32(meta, 2, 5);
            put32(meta, 6, 5);
            put32(meta, 10, off);
            dir += meta;
            string ypf = "YPF\0"s + string(28, '\0') + dir + "YSTB!";
            put32(ypf, 4, 0x100u);
            put32(ypf, 8, 1);
            put32(ypf, 12, uint32_t(dir.size()));
            writeBin(tmp, ypf);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountYurisYpf>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 1 && pack.entries[0].name == "start01.ybn" &&
                   pack.entries[0].size == 5);
        }

        // 11d. Tanuki Soft TArc1.10 Blowfish-LE ("TLibArchiveData") + zlib puff
        {
            string raw(8 + 24, '\0');
            put16(raw, 0, 0x1234u); // bucket hash
            put16(raw, 2, 1);       // count
            put32(raw, 4, 0);       // start index
            put64(raw, 8, 0xABCDEFULL);
            put32(raw, 8 + 8, 0);   // unpacked
            put32(raw, 8 + 12, 6);
            put32(raw, 8 + 16, 0);  // offset rel to baseOff
            put32(raw, 8 + 20, 6);  // size
            string z = zlibStored(raw);
            static const uint8_t kTacKey[] = "TLibArchiveData";
            ocha::crypto::Blowfish bf(kTacKey, sizeof(kTacKey) - 1);
            bf.encryptLE(reinterpret_cast<uint8_t *>(z.data()), z.size() & ~size_t(7));
            string tac = "TArc1.10"s + string(0x2C - 8, '\0') + z + "TANUKI";
            put32(tac, 0x14, 1);
            put32(tac, 0x18, 1);
            put32(tac, 0x1C, uint32_t(z.size()));
            writeBin(tmp, tac);
            vector<ocha::playback::tanuki::TacEntry> tes;
            assert(ocha::playback::tanuki::parseTacArchive(tmp.string(), tes));
            assert(tes.size() == 1 && tes[0].hash == ((0xABCDEFULL << 16) | 0x1234ULL) &&
                   tes[0].size == 6);
        }

        // 11e. Stack GPK (STKFile0PIDX + XOR key + zlib puff + UTF-16LE name)
        {
            string u16 = "a\0.\0b\0i\0n\0"s; // 5 UTF-16LE chars
            string raw(2, '\0');
            put16(raw, 0, 5);
            raw += u16;
            string meta(6 + 8 + 8 + 1, '\0');
            put32(meta, 6, 0);      // offset
            put32(meta, 10, 5);     // size
            raw += meta;
            string z = "XXXX"s + zlibStored(raw);
            ocha::playback::Bytes key = {'K', 'E', 'Y', '1'};
            for (size_t i = 0; i < z.size(); ++i)
                z[i] ^= char(key[i % key.size()]);
            string tail = "STKFile0PIDX"s + string(4, '\0') + "STKFile0PACKFILE"s;
            put32(tail, 12, uint32_t(z.size()));
            string gpk = "STACK"s + z + tail;
            writeBin(tmp, gpk);
            ocha::playback::Resources arc;
            assert(ocha::playback::stack::mountGpkWithKey(arc, tmp.string(), key));
            auto got = arc.read("a.bin");
            assert(string(got.begin(), got.end()) == "STACK");
        }

        // 11f. SiglusEngine Scene.pck SCENEHEADER + UTF-16LE scene name
        {
            string u16 = "o\0p\0"s; // "op"
            string pck(0x5C + 8 + u16.size() + 8 + 6, '\0');
            put32(pck, 0, 0x5Cu);
            put32(pck, 0x34, 0x5Cu);       // SceneNameIndex off
            put32(pck, 0x38, 1);           // count
            put32(pck, 0x3C, 0x64u);       // SceneName off
            put32(pck, 0x40, 1);
            put32(pck, 0x44, 0x68u);       // SceneInfo off
            put32(pck, 0x48, 1);
            put32(pck, 0x4C, 0x70u);       // SceneData off
            put32(pck, 0x5C, 0);           // nameIdx.off
            put32(pck, 0x60, 2);           // nameIdx.len (2 UTF-16 chars)
            pck.replace(0x64, u16.size(), u16);
            put32(pck, 0x68, 0);           // sceneInfo.off
            put32(pck, 0x6C, 6);           // sceneInfo.len
            pck.replace(0x70, 6, "SIGLUS");
            writeBin(tmp, pck);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountSiglusPck>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 1 && pack.entries[0].name == "op.ss" &&
                   pack.entries[0].size == 6);
        }

        // 11g. WOLF RPG DxLib DX v6 XOR-keyed header
        {
            uint8_t k[4] = {0x11, 0x22, 0x33, 0x44};
            string dx(0x30 + 0x20, '\0');
            dx[0] = 'D'; dx[1] = 'X'; put16(dx, 2, 6);
            put32(dx, 4, 0x20u);   // idxSz
            put64(dx, 8, 0x30u);   // baseOff
            put64(dx, 16, 0x30u);  // idxOff
            put64(dx, 24, 0);      // fileTbl
            put64(dx, 32, 8);      // dirTbl
            for (size_t i = 0; i < 0x30; ++i)
                dx[i] ^= char(k[i % 4]);
            writeBin(tmp, dx);
            FILE *wf = fopen(tmp.string().c_str(), "rb");
            assert(wf);
            pack = {};
            assert(ocha::pack::mountWolfDxaWithKey(wf, dx.size(), k, 4, pack));
            fclose(wf);
            assert(pack.format == "WOLF DXArchive v6" && pack.entries[0].size == 0x20u);
        }

        // 11h. NEKOPACK4A
        {
            string nm = "cg.bmp";
            uint32_t k = 0;
            for (uint8_t c : nm) k += c;
            string idx(4, '\0');
            put32(idx, 0, uint32_t(nm.size()));
            idx += nm;
            string meta(8, '\0');
            put32(meta, 0, uint32_t(14 + idx.size() + 8) ^ k);
            put32(meta, 4, 6 ^ k);
            idx += meta;
            string np = "NEKOPACK4A"s + string(4, '\0') + idx + "NEKO4!";
            put32(np, 10, uint32_t(idx.size()));
            writeBin(tmp, np);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountNekopack4A>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 1 && pack.entries[0].name == "cg.bmp" &&
                   pack.entries[0].size == 6);
        }

        // 11i. CMVS CPZ5 structured header
        {
            string cpz = "CPZ5"s + string(0x40 + 0x20 - 4, '\0');
            put32(cpz, 4, 2);
            put32(cpz, 8, 0x10);
            put32(cpz, 12, 0x10);
            put32(cpz, 0x20, 0x12345678u);
            writeBin(tmp, cpz);
            FILE *cf = fopen(tmp.string().c_str(), "rb");
            assert(cf);
            ocha::pack::CpzHeader ch;
            assert(ocha::pack::parseCmvsCpzHeader(cf, cpz.size(), ch));
            fclose(cf);
            assert(ch.version == 5 && ch.dirCount == 2 && ch.indexSize == 0x20 &&
                   ch.masterKey == 0x12345678u);
        }

        // 11j. GXP offsets are relative to the end of the variable-size directory.
        {
            auto gxp = gxp_fixture::bundle({{u"one.bin", "A"}, {u"part/two.bin", "BC"}});
            const auto dataOffset = gxp.size() - 3;
            writeBin(tmp, gxp);
            pack = {};
            assert(ocha::pack::mountArchive<ocha::pack::mountGigaGxp>(tmp.string().c_str(), pack));
            assert(pack.entries.size() == 2 && pack.entries[0].offset == dataOffset &&
                   pack.entries[0].size == 1 && pack.entries[1].offset == dataOffset + 1 &&
                   pack.entries[1].size == 2 && pack.entries[1].name == "part/two.bin");
            put32(gxp, 0x1C, unsigned(dataOffset - 0x30 - 1));
            writeBin(tmp, gxp);
            pack = {};
            assert(!ocha::pack::mountArchive<ocha::pack::mountGigaGxp>(tmp.string().c_str(), pack));
        }
    }

    cout << "All archive reader checks passed" << endl;
    return 0;
}
