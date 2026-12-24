#include "engine.hpp"
#include "frame_json.hpp"
#include <array>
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
    fs::create_directories(p.parent_path());
    ofstream f(p, ios::binary);
    assert(f.good());
    f.write(s.data(), streamsize(s.size()));
}
static void put32(string &s, size_t off, uint32_t v) {
    for (int i = 0; i < 4; ++i)
        s[off + i] = char((v >> (8 * i)) & 0xFFu);
}
static string zlibStored(const string &raw) {
    assert(raw.size() <= 65535);
    string out;
    out.push_back(char(0x78));
    out.push_back(char(0x01));
    out.push_back(char(0x01));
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

static void stage(const fs::path &dir, const vector<pair<string, string>> &files,
                  const string &title) {
    fs::remove_all(dir);
    string idx;
    for (auto &[rel, data] : files) {
        writeBin(dir / "data" / rel, data);
        idx += to_string(data.size()) + "\t" + rel + "\n";
    }
    writeBin(dir / "index.tsv", idx);
    writeBin(dir / "title.txt", title + "\n");
}

static void checkPlay(const fs::path &dllPath, const fs::path &dir, const string &id,
                      const string &expect1, const string &expect2) {
    string dll = dllPath.string();
    ocha::Engine host("", &dll);
    string rep = host.analyze(dir.string(), false);
    if (rep.find("engine_id\t" + id + "\n") == string::npos ||
        rep.find("playable\tyes\n") == string::npos) {
        cerr << "FAIL analyze " << id << ":\n" << rep << "\n";
        exit(1);
    }
    ocha::test::FrameSession session(host);
    session.open(dir.string());
    string f0 = session.frame(0.016f);
    assert(f0.find("开始游戏") != string::npos);
    host.dispatchInput("Enter", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    string f1 = session.frame(0.016f);
    if (f1.find(expect1) == string::npos) {
        cerr << "FAIL line1 " << id << ": want '" << expect1 << "' got:\n" << f1 << "\n";
        exit(1);
    }
    host.dispatchInput("Enter", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    string f2 = session.frame(0.016f);
    if (f2.find(expect2) == string::npos) {
        cerr << "FAIL line2 " << id << ": want '" << expect2 << "' got:\n" << f2 << "\n";
        exit(1);
    }
    host.dispatchInput("F5", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    session.frame(0.016f);
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);

    // A fresh session must replay the archived script to the saved second page.
    session.open(dir.string());
    assert(session.frame().find("开始游戏") != string::npos);
    assert(host.dispatchInput("F9", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY));
    assert(session.frame(0.016f).find(expect2) != string::npos);
    host.dispatch(stop);
}

// Minimal SHA-1 for building a real pf8 test fixture independently of plugin source.
static array<uint8_t, 20> sha1(const string &msg) {
    auto rotl = [](uint32_t v, unsigned n) { return (v << n) | (v >> (32 - n)); };
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    string data = msg;
    uint64_t bits = uint64_t(data.size()) * 8ull;
    data.push_back(char(0x80));
    while ((data.size() % 64) != 56)
        data.push_back('\0');
    for (int i = 7; i >= 0; --i)
        data.push_back(char((bits >> (8 * i)) & 0xFFu));
    for (size_t off = 0; off < data.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(uint8_t(data[off + i * 4])) << 24) |
                   (uint32_t(uint8_t(data[off + i * 4 + 1])) << 16) |
                   (uint32_t(uint8_t(data[off + i * 4 + 2])) << 8) |
                   uint32_t(uint8_t(data[off + i * 4 + 3]));
        for (int i = 16; i < 80; ++i)
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f = i < 20   ? ((b & c) | ((~b) & d))
                         : i < 40 ? (b ^ c ^ d)
                         : i < 60 ? ((b & c) | (b & d) | (c & d))
                                  : (b ^ c ^ d);
            uint32_t k = i < 20   ? 0x5A827999u
                         : i < 40 ? 0x6ED9EBA1u
                         : i < 60 ? 0x8F1BBCDCu
                                  : 0xCA62C1D6u;
            uint32_t t = rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    array<uint8_t, 20> out{};
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j)
            out[i * 4 + j] = uint8_t(h[i] >> (8 * (3 - j)));
    return out;
}

static string buildKifCst() {
    vector<pair<uint8_t, string>> es = {
        {0x21, "Alice"},
        {0x20, "Hello CatSystem!"},
        {0x02, ""},
        {0x20, "Second Cat line!"},
        {0x02, ""},
    };
    string blob, offTbl(es.size() * 4, '\0');
    for (size_t i = 0; i < es.size(); ++i) {
        put32(offTbl, i * 4, uint32_t(blob.size()));
        blob.push_back(1);
        blob.push_back(char(es[i].first));
        blob += es[i].second;
        blob.push_back('\0');
    }
    string body(16, '\0');
    put32(body, 0, uint32_t(offTbl.size() + blob.size()));
    put32(body, 4, uint32_t(es.size()));
    put32(body, 8, 0);
    put32(body, 12, uint32_t(offTbl.size()));
    body += offTbl + blob;
    string z = zlibStored(body);
    string cst = "CatScene"s + string(8, '\0') + z;
    put32(cst, 8, uint32_t(z.size()));
    put32(cst, 12, uint32_t(body.size()));
    string kif = "KIF\0"s + string(4 + 40, '\0') + cst;
    put32(kif, 4, 1);
    kif.replace(8, 9, "start.cst");
    put32(kif, 8 + 32, 48);
    put32(kif, 8 + 36, uint32_t(cst.size()));
    return kif;
}

static string buildPfs(bool encrypt, const string &ast) {
    string name = "script/start.ast";
    string idxBody(4, '\0');
    put32(idxBody, 0, uint32_t(name.size()));
    idxBody += name;
    idxBody.append(12, '\0');
    uint32_t idxSize = uint32_t(4 + idxBody.size());
    uint32_t base = 7 + idxSize;
    put32(idxBody, 4 + name.size() + 4, base);
    put32(idxBody, 4 + name.size() + 8, uint32_t(ast.size()));
    string fullIdx(4, '\0');
    put32(fullIdx, 0, 1);
    fullIdx += idxBody;
    string payload = ast;
    if (encrypt) {
        auto key = sha1(fullIdx);
        for (size_t i = 0; i < payload.size(); ++i)
            payload[i] ^= char(key[i % 20]);
    }
    string out = (encrypt ? "pf8"s : "pf6"s) + string(4, '\0') + fullIdx + payload;
    put32(out, 3, idxSize);
    return out;
}

static string buildBgiArc() {
    string hdr(0x28, '\0');
    hdr.replace(0, 28, "BurikoCompiledScriptVer1.00\0"s);
    put32(hdr, 0x1C, 0x0Cu);
    string code, strs;
    vector<pair<size_t, size_t>> patches;
    auto pushStr = [&](const string &s) {
        string op(8, '\0');
        put32(op, 0, 3);
        patches.push_back({code.size() + 4, strs.size()});
        code += op;
        strs += s + '\0';
    };
    auto pushOp = [&](uint32_t v) {
        string op(4, '\0');
        put32(op, 0, v);
        code += op;
    };
    pushStr("Alice");
    pushStr("Hello BGI!");
    pushOp(0x140);
    pushStr("Second BGI line!");
    pushOp(0x140);
    pushOp(0xF4);
    for (auto [co, so] : patches)
        put32(code, co, uint32_t(code.size() + so));
    string plain = hdr + code + strs;

    // Wrap in DSC FORMAT 1.00 (8-bit complete literal tree) + BSE 1.0
    uint32_t dkey = 0x11223344u;
    auto nextDsc = [&]() -> uint8_t {
        uint32_t t1 = 0x4E35u * (dkey & 0xFFFFu), t2 = 0x4E35u * (dkey >> 16);
        uint32_t t = 0x15Au * dkey + t2 + (t1 >> 16);
        dkey = (t << 16) + (t1 & 0xFFFFu) + 1u;
        return uint8_t(t & 0x7FFFu);
    };
    string dsc = "DSC FORMAT 1.00\0"s + string(16 + 512, '\0') + plain;
    put32(dsc, 16, 0x11223344u);
    put32(dsc, 20, uint32_t(plain.size()));
    for (int n = 0; n < 512; ++n)
        dsc[32 + n] = char(uint8_t((n < 256 ? 8 : 0) + nextDsc()));

    uint32_t seed = 0x24681357u;
    auto nextBse = [&]() -> int32_t {
        uint32_t tmp = uint32_t(((int64_t(int32_t(seed)) * 257 >> 8) +
                                 int64_t(int32_t(seed)) * 97) +
                                23) ^
                       0xA6CD9B75u;
        seed = (tmp >> 16) | (tmp << 16);
        return int32_t(seed & 0x7FFFu);
    };
    uint8_t sum = 0, xr = 0;
    string enc = dsc;
    for (int i = 0; i < 64; ++i) {
        sum = uint8_t(sum + uint8_t(dsc[i]));
        xr ^= uint8_t(dsc[i]);
    }
    bool used[64]{};
    for (int step = 0; step < 64; ++step) {
        int i = nextBse() % 64;
        while (used[i])
            i = (i + 1) % 64;
        uint32_t sh = uint32_t(nextBse() % 8);
        int32_t key = nextBse();
        uint8_t addk = uint8_t(nextBse());
        uint8_t v = uint8_t(enc[i]);
        v = (key & 1) ? uint8_t((v >> sh) | (v << ((8 - sh) & 7)))
                      : uint8_t((v << sh) | (v >> ((8 - sh) & 7)));
        enc[i] = char(uint8_t(v + addk));
        used[i] = true;
    }
    string bse = "BSE 1.0\0\0\0"s + char(sum) + char(xr) + string(4, '\0') + enc;
    put32(bse, 12, 0x24681357u);

    string arc = "BURIKO ARC20"s + string(4 + 128, '\0') + bse;
    put32(arc, 12, 1);
    arc.replace(16, 5, "start");
    put32(arc, 16 + 96, 0);
    put32(arc, 16 + 100, uint32_t(bse.size()));
    return arc;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    fs::path pluginDir(argv[1]), work(argv[2]);

    // 1. CatSystem2: KIF + zlib CatScene (.cst)
    stage(work / "cat", {{"scene.int", buildKifCst()}}, "CatDemo");
    checkPlay(pluginDir / "catsystem.dll", work / "cat", "catsystem", "Hello CatSystem!",
              "Second Cat line!");
    cout << "PASS playable archive: catsystem (KIF + zlib CatScene)\n";

    // 2. Artemis: loose .ast, pf6 .pfs, and SHA-1 encrypted pf8 .pfs
    string ast = "ast = {\n  block_00000 = {\n"
                 "    {\"text\", name=\"Bob\", ja={\"Hello Artemis!\"}},\n"
                 "    {\"text\", ja={\"Second Artemis line!\"}},\n  },\n}\n";
    stage(work / "art_loose", {{"script/start.ast", ast}}, "ArtLoose");
    checkPlay(pluginDir / "artemis.dll", work / "art_loose", "artemis", "Hello Artemis!",
              "Second Artemis line!");
    stage(work / "art_pf6", {{"root.pfs", buildPfs(false, ast)}}, "ArtPf6");
    checkPlay(pluginDir / "artemis.dll", work / "art_pf6", "artemis", "Hello Artemis!",
              "Second Artemis line!");
    stage(work / "art_pf8", {{"root.pfs", buildPfs(true, ast)}}, "ArtPf8");
    checkPlay(pluginDir / "artemis.dll", work / "art_pf8", "artemis", "Hello Artemis!",
              "Second Artemis line!");
    cout << "PASS playable archive: artemis (loose .ast, pf6, SHA-1 encrypted pf8)\n";

    // 3. BGI / Ethornell: BURIKO ARC20 + BSE 1.0 + DSC 1.00 + BurikoCompiledScriptVer1.00
    stage(work / "bgi", {{"scenario.arc", buildBgiArc()}}, "BgiDemo");
    checkPlay(pluginDir / "bgi.dll", work / "bgi", "bgi", "Hello BGI!", "Second BGI line!");
    cout << "PASS playable archive: bgi (ARC20 + BSE 1.0 + DSC 1.00 + Buriko)\n";
    return 0;
}
