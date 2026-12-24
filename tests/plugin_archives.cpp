#include "../plugins/activesoft/src/package.hpp"
#include "../plugins/cryengine/src/package.hpp"
#include "../plugins/electron/src/package.hpp"
#include "../plugins/lightvn/src/package.hpp"
#include "../plugins/monogatari/src/package.hpp"
#include "../plugins/nwjs/src/package.hpp"
#include "../plugins/pygame/src/package.hpp"
#include "../plugins/srpgstudio/src/package.hpp"
#include "../plugins/vnmaker/src/package.hpp"
#include "../plugins/advhd/src/package.hpp"
#include "../plugins/ai5win/src/package.hpp"
#include "../plugins/ai6win/src/package.hpp"
#include "../plugins/bitsy/src/package.hpp"
#include "../plugins/circus/src/package.hpp"
#include "../plugins/cocos2d/src/package.hpp"
#include "../plugins/construct/src/package.hpp"
#include "../plugins/defold/src/package.hpp"
#include "../plugins/fvp/src/package.hpp"
#include "../plugins/gbstudio/src/package.hpp"
#include "../plugins/reallive/src/package.hpp"
#include "../plugins/siglus/src/package.hpp"
#include "../plugins/system3/src/package.hpp"
#include "../plugins/tanuki/src/package.hpp"
#include "../plugins/wolf/src/package.hpp"
#include "../plugins/artemis/src/package.hpp"
#include "../plugins/bgi/src/package.hpp"
#include "../plugins/bink/src/package.hpp"
#include "../plugins/caramelbox/src/package.hpp"
#include "../plugins/catsystem/src/package.hpp"
#include "../plugins/cherry/src/package.hpp"
#include "../plugins/cmvs/src/package.hpp"
#include "../plugins/criware/src/package.hpp"
#include "../plugins/ddsystem/src/package.hpp"
#include "../plugins/den/src/package.hpp"
#include "../plugins/digitalworks/src/package.hpp"
#include "../plugins/djsystem/src/package.hpp"
#include "../plugins/e3/src/package.hpp"
#include "../plugins/emon/src/package.hpp"
#include "../plugins/entis_gls/src/package.hpp"
#include "../plugins/escude/src/package.hpp"
#include "../plugins/exhibit/src/package.hpp"
#include "../plugins/flash/src/package.hpp"
#include "../plugins/flyingshine/src/package.hpp"
#include "../plugins/gamemaker/src/package.hpp"
#include "../plugins/gem/src/package.hpp"
#include "../plugins/giga/src/package.hpp"
#include "gxp_fixture.hpp"
#include "../plugins/glib/src/package.hpp"
#include "../plugins/godot/src/package.hpp"
#include "../plugins/goldsrc/src/package.hpp"
#include "../plugins/ism/src/package.hpp"
#include "../plugins/kscript/src/package.hpp"
#include "../plugins/lambda/src/package.hpp"
#include "../plugins/leaf/src/package.hpp"
#include "../plugins/liarsoft/src/package.hpp"
#include "../plugins/livemaker/src/package.hpp"
#include "../plugins/love2d/src/package.hpp"
#include "../plugins/maika/src/package.hpp"
#include "../plugins/malie/src/package.hpp"
#include "../plugins/nekopack/src/package.hpp"
#include "../plugins/nekosdk/src/package.hpp"
#include "../plugins/nitroplus/src/package.hpp"
#include "../plugins/noesis/src/package.hpp"
#include "../plugins/nscripter/src/package.hpp"
#include "../plugins/pico8/src/package.hpp"
#include "../plugins/propeller/src/package.hpp"
#include "../plugins/qlie/src/package.hpp"
#include "../plugins/rpgmaker/src/package.hpp"
#include "../plugins/shiinario/src/package.hpp"
#include "../plugins/shsystem/src/package.hpp"
#include "../plugins/silkys/src/package.hpp"
#include "../plugins/slg/src/package.hpp"
#include "../plugins/smacker/src/package.hpp"
#include "../plugins/softpal/src/package.hpp"
#include "../plugins/source/src/package.hpp"
#include "../plugins/stack/src/package.hpp"
#include "../plugins/supernekox/src/package.hpp"
#include "../plugins/system4/src/package.hpp"
#include "../plugins/taskforce/src/package.hpp"
#include "../plugins/tic80/src/package.hpp"
#include "../plugins/unreal/src/package.hpp"
#include "../plugins/winters/src/package.hpp"
#include "../plugins/xuse/src/package.hpp"
#include "../plugins/yuris/src/package.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

using namespace ocha::pack;
using namespace std::string_literals;

static void put(string &data, size_t pos, unsigned value, bool big = false) {
    for (int n = 0; n < 4; ++n)
        data.at(pos + (big ? 3 - n : n)) = char(value >> (8 * n));
}

static void put64(string &data, size_t pos, uint64_t value) {
    for (int n = 0; n < 8; ++n)
        data.at(pos + n) = char((value >> (8 * n)) & 0xff);
}

static void put16(string &data, size_t pos, unsigned value) {
    data.at(pos) = char(value & 0xff);
    data.at(pos + 1) = char((value >> 8) & 0xff);
}

template <auto parser> void check(const char *file, const string &header) {
    MountedPack pack;
    ofstream(file, ios::binary) << header << 'X';
    assert(mountArchive<parser>(file, pack));
    assert(pack.entries.size() == 1 && pack.entries[0].offset == header.size());
    assert(pack.entries[0].size == 1);
    // A directory pointing past EOF must be rejected by this same parser.
    ofstream(file, ios::binary) << header;
    assert(!mountArchive<parser>(file, pack));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    string a = "BURIKO ARC20";
    a.resize(144);
    a[16] = 'a';
    put(a, 12, 1);
    put(a, 116, 1);
    check<mountBgi>(argv[1], a);

    a = "KIF\0"s;
    a.resize(80);
    a[8] = 'a';
    put(a, 4, 1);
    put(a, 72, 80);
    put(a, 76, 1);
    check<mountKif>(argv[1], a);

    a = "pf8";
    a.resize(28);
    put(a, 3, 21);
    put(a, 7, 1);
    put(a, 11, 1);
    a[15] = 'a';
    put(a, 20, 28);
    put(a, 24, 1);
    check<mountPfs>(argv[1], a);

    a = "AFS\0"s;
    a.resize(16);
    put(a, 4, 1);
    put(a, 8, 16);
    put(a, 12, 1);
    check<mountAfs>(argv[1], a);

    a = "\0\1"s;
    a.resize(21);
    put(a, 2, 21, true);
    a[6] = 'a';
    put(a, 13, 1, true);
    put(a, 17, 1, true);
    check<mountNsa>(argv[1], a);

    a = "LB\1\0"s;
    a.resize(52);
    put(a, 4, 40);
    put(a, 8, 1);
    a[12] = 'a';
    put(a, 48, 1);
    check<mountLiarXfl>(argv[1], a);

    // ActiveSoft ADPACK32: 1 file + 1 sentinel entry
    a = "ADPACK32";
    a.resize(16 + 2 * 32);
    put(a, 12, 2);
    a[16] = 'a';
    put(a, 16 + 0x1c, 80);
    put(a, 16 + 32 + 0x1c, 81);
    check<mountAdpack32>(argv[1], a);

    // ISM ARCHIVED: version 0, 1 entry (12-byte name + 20-byte metadata)
    a = "ISM ARCHIVED";
    a.resize(16 + 32);
    put16(a, 12, 1);
    put16(a, 14, 0);
    a[16] = 'a';
    put(a, 16 + 12 + 4, 48);
    put(a, 16 + 12 + 8, 1);
    check<mountIsmIsa>(argv[1], a);

    // Nitroplus NPA\x01: 1 file entry
    a = "NPA\x01"s;
    a.resize(41 + 22);
    put(a, 17, 1); // total_count
    put(a, 21, 0); // folder_count
    put(a, 25, 1); // file_count
    put(a, 37, 22); // dir_size
    put(a, 41, 1); // nameLen
    a[45] = 'a';
    a[46] = 2; // file kind
    put(a, 47 + 4, 0); // offset relative to dataBase (63)
    put(a, 47 + 8, 1); // size
    check<mountNitroNpa>(argv[1], a);

    // QLIE FilePackVer3.0: payload(1) + index(31) + trailer(28)
    {
        MountedPack pack;
        string q(1, 'X');
        string idx;
        idx.resize(31);
        put16(idx, 0, 1);
        idx[2] = 'a';
        put64(idx, 3, 0);
        put(idx, 11, 1);
        string tr = "FilePackVer3.0";
        tr.resize(28);
        put(tr, 0x10, 1);
        put64(tr, 0x14, 1);
        ofstream(argv[1], ios::binary) << q << idx << tr;
        assert(mountArchive<mountQlie>(argv[1], pack) && pack.entries.size() == 1);
        assert(pack.entries[0].name == "a" && pack.entries[0].offset == 0 && pack.entries[0].size == 1);
        ofstream(argv[1], ios::binary) << idx << tr;
        assert(!mountArchive<mountQlie>(argv[1], pack));
    }

    // YU-RIS YPF header validator
    {
        MountedPack pack;
        string y = "YPF\0"s;
        y.resize(32 + 24);
        put(y, 8, 1);
        put(y, 12, 24);
        ofstream(argv[1], ios::binary) << y;
        assert(mountArchive<mountYurisYpfHeader>(argv[1], pack));
        y.resize(32);
        ofstream(argv[1], ios::binary) << y;
        assert(!mountArchive<mountYurisYpfHeader>(argv[1], pack));
    }

    // AliceSoft System 4 AFAH header validator
    {
        MountedPack pack;
        string s = "AFAH";
        s.resize(44 + 4);
        s.replace(8, 8, "AlicArch");
        put(s, 0x18, 44);
        s.replace(0x1c, 4, "INFO");
        put(s, 0x20, 4);
        put(s, 0x28, 1);
        ofstream(argv[1], ios::binary) << s;
        assert(mountArchive<mountAliceAfaHeader>(argv[1], pack));
        s.resize(44);
        ofstream(argv[1], ios::binary) << s;
        assert(!mountArchive<mountAliceAfaHeader>(argv[1], pack));
    }

    // Softpal VAFS: 1 entry starting at 0x14
    a = "VAFS";
    a.resize(0x14);
    put(a, 0x10, 0x14);
    check<mountSoftpalVafs>(argv[1], a);

    // FlyingShine PD: 1 entry (0x48 header + 0x90 entry)
    a = "PackOnly";
    a.resize(0x48 + 0x90);
    put(a, 0x40, 1);
    a[0x48] = 'a';
    put64(a, 0x48 + 0x80, 0x48 + 0x90);
    put(a, 0x48 + 0x88, 1);
    check<mountFlyingShinePd>(argv[1], a);

    // DDSystem DDP2: 1 entry (0x20 header + 0x10 entry)
    a = "DDP2";
    a.resize(0x30);
    put(a, 4, 1);
    put(a, 0x20, 0x30);
    put(a, 0x24, 1);
    check<mountDdSystemDdp2>(argv[1], a);

    // Winters IFP: 1 entry (0x20 header + 0x10 entry)
    a = "IAGS_IFP_01     ";
    a.resize(0x30);
    put(a, 0x10, 1);
    put(a, 0x18, 0x20); // count = 0x20 / 0x10 - 1 = 1
    put16(a, 0x20, 0x15);
    put(a, 0x24, 0x30);
    put(a, 0x28, 1);
    check<mountWintersIfp>(argv[1], a);

    // Lambda CLS_FILELINK: 1 entry (0x20 header + 0x40 entry)
    a = "CLS_FILELINK";
    a.resize(0x60);
    put(a, 0x10, 1);
    put(a, 0x18, 0x20);
    a[0x20] = 'a';
    put(a, 0x20 + 0x2c, 0x60);
    put(a, 0x20 + 0x30, 1);
    check<mountLambdaCls>(argv[1], a);

    // DenSDK DAF1: 1 entry (0x18 header + 0x1a entry)
    a = "DAF1";
    a.resize(0x18 + 0x1a);
    put(a, 4, 0x18);
    put(a, 8, 1);
    put(a, 0x10, 0x18 + 0x1a);
    put(a, 0x18, 0x1a);
    put(a, 0x18 + 4, 0x18 + 0x1a);
    put(a, 0x18 + 8, 1);
    a[0x18 + 0x18] = 'a';
    check<mountDenDaf1>(argv[1], a);

    // Malie unencrypted LIB\0: 1 entry (0x10 header + 0x30 entry)
    a = "LIB\0"s;
    a.resize(0x40);
    put16(a, 8, 1);
    a[0x10] = 'a';
    put(a, 0x10 + 0x24, 1);
    put(a, 0x10 + 0x28, 0x40);
    check<mountMalieLib>(argv[1], a);

    // A directory pointing into its own table is not a valid SCRPACK1 package.
    a = "SCRPACK1";
    a.resize(64);
    put(a,8,1);
    put(a,12,32);
    a[32]='a';
    put(a,56,64);
    put(a,60,1);
    for(size_t i=32;i<a.size();++i) a[i]^=0x45;
    check<mountKscript>(argv[1],a);
    a[56]=char(32^0x45);
    ofstream(argv[1],ios::binary)<<a<<'X';
    MountedPack invalidKpc;
    assert(!mountArchive<mountKscript>(argv[1],invalidKpc));

    // Noesis IGA0: 1 entry encoded with 7-bit packed uints ((v<<1)|1)
    {
        MountedPack pack;
        auto enc = [](unsigned v) { return char((v << 1) | 1); };
        string iga = "IGA0";
        iga.resize(16);
        iga += enc(3);      // indexLen = 3 bytes
        iga += enc(0);      // nameOff = 0
        iga += enc(0);      // offset = 0
        iga += enc(1);      // size = 1
        iga += enc(1);      // namesLen = 1 byte
        iga += enc('a');    // filename "a"
        ofstream(argv[1], ios::binary) << iga << 'X';
        assert(mountArchive<mountNoesisIga0>(argv[1], pack) && pack.entries.size() == 1);
        assert(pack.entries[0].name == "a" && pack.entries[0].size == 1);
        ofstream(argv[1], ios::binary) << iga;
        assert(!mountArchive<mountNoesisIga0>(argv[1], pack));
    }

    // DJSYSTEM FILECMB-DATA-LIST-IN
    {
        MountedPack pack;
        string dj = "FILECMB-DATA-LIST-IN\na.dat\t48\t49\nLIST-END\n";
        dj.resize(49, 'X');
        ofstream(argv[1], ios::binary) << dj;
        assert(mountArchive<mountDjSystemDat>(argv[1], pack) && pack.entries.size() == 1);
        assert(pack.entries[0].name == "a.dat" && pack.entries[0].offset == 48 && pack.entries[0].size == 1);
        string bad = "FILECMB-DATA-LIST-IN\na.dat 48 999\nLIST-END\n";
        ofstream(argv[1], ios::binary) << bad;
        assert(!mountArchive<mountDjSystemDat>(argv[1], pack));
    }

    // Stack GPK trailer validator
    {
        MountedPack pack;
        string st(8, 'x');
        string tail = "STKFile0PIDX";
        tail.resize(32);
        put(tail, 12, 8);
        tail.replace(16, 16, "STKFile0PACKFILE");
        ofstream(argv[1], ios::binary) << st << tail;
        assert(mountArchive<mountStackGpkHeader>(argv[1], pack));
        ofstream(argv[1], ios::binary) << tail;
        assert(!mountArchive<mountStackGpkHeader>(argv[1], pack));
    }

    // Shiina Rio WARC 1.7 header validator
    {
        MountedPack pack;
        string w = "WARC 1.7";
        w.resize(20);
        put(w, 8, 0xf182ad82u ^ 16u);
        ofstream(argv[1], ios::binary) << w;
        assert(mountArchive<mountShiinaWarcHeader>(argv[1], pack));
        put(w, 8, 0xf182ad82u ^ 999u);
        ofstream(argv[1], ios::binary) << w;
        assert(!mountArchive<mountShiinaWarcHeader>(argv[1], pack));
    }

    // NekoSDK NEKOPACK4A header validator
    {
        MountedPack pack;
        string nk = "NEKOPACK4A";
        nk.resize(0x0e + 4);
        put(nk, 0x0a, 4);
        ofstream(argv[1], ios::binary) << nk;
        assert(mountArchive<mountNekoSdkHeader>(argv[1], pack));
        nk.resize(0x0e);
        ofstream(argv[1], ios::binary) << nk;
        assert(!mountArchive<mountNekoSdkHeader>(argv[1], pack));
    }

    // Escu:de ESC-ARC header validator
    {
        MountedPack pack;
        string es = "ESC-ARC";
        es.resize(20);
        ofstream(argv[1], ios::binary) << es;
        assert(mountArchive<mountEscudeHeader>(argv[1], pack));
        es.resize(12);
        ofstream(argv[1], ios::binary) << es;
        assert(!mountArchive<mountEscudeHeader>(argv[1], pack));
    }

    // Cherry Pack 2.0 uncompressed: 0x1c header + 0x18 entry
    a = "CHERRY PACK 2.0\0"s;
    a.resize(0x1c + 0x18);
    put(a, 0x14, 1);
    put(a, 0x18, 0x1c + 0x18);
    a[0x1c] = 'a';
    put(a, 0x1c + 0x14, 1);
    check<mountCherryPak>(argv[1], a);

    // DigitalWorks PPAC-PAC header validator
    {
        MountedPack pack;
        string dw = "PPAC-PAC";
        dw.resize(20);
        ofstream(argv[1], ios::binary) << dw;
        assert(mountArchive<mountDigitalWorksHeader>(argv[1], pack));
        dw.resize(12);
        ofstream(argv[1], ios::binary) << dw;
        assert(!mountArchive<mountDigitalWorksHeader>(argv[1], pack));
    }

    // MAIKA MIK01: header(14) + payload(1) + entry(16)
    {
        MountedPack pack;
        string mk = "MIK01\x1a\0"s;
        mk.resize(14);
        put16(mk, 8, 1);
        put(mk, 10, 15);
        mk += 'X';
        string ent(16, '\0');
        ent[0] = 'a';
        put(ent, 12, 1);
        ofstream(argv[1], ios::binary) << mk << ent;
        assert(mountArchive<mountMaikaMik01>(argv[1], pack) && pack.entries.size() == 1);
        assert(pack.entries[0].name == "a" && pack.entries[0].offset == 14 && pack.entries[0].size == 1);
        ofstream(argv[1], ios::binary) << mk;
        assert(!mountArchive<mountMaikaMik01>(argv[1], pack));
    }

    // SLG SZS100__: 0x10 header + 0x110 entry
    a = "SZS100__";
    a.resize(0x10 + 0x110);
    put(a, 0x0c, 1);
    a[0x10] = 'a';
    put64(a, 0x10 + 0x100, 0x120);
    put(a, 0x10 + 0x108, 1);
    check<mountSlgSzs>(argv[1], a);

    // Taskforce tskforce: 0x0c header + 0x10c entry
    a = "tskforce";
    a.resize(0x0c + 0x10c);
    put(a, 8, 1);
    a[0x0c] = 'a';
    put(a, 0x0c + 0x100, 0x118);
    put(a, 0x0c + 0x104, 1);
    put(a, 0x0c + 0x108, 1);
    check<mountTaskforceDat>(argv[1], a);

    // Xuse XARC: count=1, firstOff=14, DATA chunk header(32) + name(1) + pad(2)
    a = "XARC";
    a.resize(14 + 0x20 + 3);
    put(a, 4, 1);
    put(a, 8, 14);
    a.replace(14, 4, "DATA");
    put16(a, 14 + 0x18, 1);
    put(a, 14 + 0x1c, 1);
    a[14 + 0x20] = 'a';
    check<mountXuseXarc>(argv[1], a);

    // SH System Him4: 8 header + 4 offset
    a = "Him4";
    a.resize(12);
    put(a, 4, 1);
    put(a, 8, 12);
    check<mountShSystemHxp>(argv[1], a);

    // Super NekoX Gpc7: one uncompressed slot with a one-byte payload.
    a = "Gpc7";
    a.resize(20);
    put(a, 4, 1);
    put(a, 8, 12);
    put(a, 16, 1);
    check<mountSuperNekoXGpc7>(argv[1], a);

    // Godot PCK v2 header validator
    {
        MountedPack pack;
        string g = "GDPC";
        g.resize(40);
        put(g, 4, 2);
        ofstream(argv[1], ios::binary) << g;
        assert(mountArchive<mountGodotPckHeader>(argv[1], pack));
        put(g, 4, 99);
        ofstream(argv[1], ios::binary) << g;
        assert(!mountArchive<mountGodotPckHeader>(argv[1], pack));
    }

    // GameMaker IFF FORM/GEN8 container parser
    {
        MountedPack pack;
        string gm = "FORM";
        gm.resize(20);
        put(gm, 4, 12);
        gm.replace(8, 4, "GEN8");
        put(gm, 12, 4);
        ofstream(argv[1], ios::binary) << gm;
        assert(mountArchive<mountGameMakerWin>(argv[1], pack) && pack.entries.size() == 1);
        put(gm, 12, 999);
        ofstream(argv[1], ios::binary) << gm;
        assert(!mountArchive<mountGameMakerWin>(argv[1], pack));
    }

    // Valve Source VPK v2 header validator
    {
        MountedPack pack;
        string vpk(36, '\0');
        put(vpk, 0, 0x55aa1234u);
        put(vpk, 4, 2);
        put(vpk, 8, 8);
        ofstream(argv[1], ios::binary) << vpk;
        assert(mountArchive<mountSourceVpkHeader>(argv[1], pack));
        vpk.resize(20);
        ofstream(argv[1], ios::binary) << vpk;
        assert(!mountArchive<mountSourceVpkHeader>(argv[1], pack));
    }

    // Adobe SWF FWS header validator
    {
        MountedPack pack;
        string swf = "FWS\x0a";
        swf.resize(16);
        put(swf, 4, 16);
        ofstream(argv[1], ios::binary) << swf;
        assert(mountArchive<mountFlashSwfHeader>(argv[1], pack));
        put(swf, 4, 99);
        ofstream(argv[1], ios::binary) << swf;
        assert(!mountArchive<mountFlashSwfHeader>(argv[1], pack));
    }

    // Entis GLS NOA header validator
    {
        MountedPack pack;
        string noa = "Entis\x1a";
        noa.resize(20);
        ofstream(argv[1], ios::binary) << noa;
        assert(mountArchive<mountEntisNoaHeader>(argv[1], pack));
        noa.resize(12);
        ofstream(argv[1], ios::binary) << noa;
        assert(!mountArchive<mountEntisNoaHeader>(argv[1], pack));
    }

    // Emon RREDATA trailer index validator
    {
        MountedPack pack;
        string em = "RREDATA ";
        em.resize(8 + 40 + 0x60 + 4);
        put(em, em.size() - 4, 1);
        ofstream(argv[1], ios::binary) << em;
        assert(mountArchive<mountEmonEmeHeader>(argv[1], pack));
        put(em, em.size() - 4, 99);
        ofstream(argv[1], ios::binary) << em;
        assert(!mountArchive<mountEmonEmeHeader>(argv[1], pack));
    }

    // GLib GML_ARC header validator
    {
        MountedPack pack;
        string gl = "GML_ARC\0"s;
        gl.resize(0x14 + 4);
        put(gl, 8, 0x18);
        put(gl, 0x10, 4);
        ofstream(argv[1], ios::binary) << gl;
        assert(mountArchive<mountGlibGHeader>(argv[1], pack));
        put(gl, 0x10, 99);
        ofstream(argv[1], ios::binary) << gl;
        assert(!mountArchive<mountGlibGHeader>(argv[1], pack));
    }

    // Caramel BOX ARC4 header validator
    {
        auto valid = [&](const string &bytes) {
            ofstream(argv[1], ios::binary) << bytes;
            FILE *f = fopen(argv[1], "rb");
            assert(f);
            caramel::Header header;
            bool ok = header.read(f, bytes.size()) && header.arc4 && header.offset == 48 &&
                      header.count == 1 && header.size == 8;
            fclose(f);
            return ok;
        };
        string cb = "ARC4";
        cb.resize(0x30 + 8);
        put(cb, 4, 0x010000u);
        put(cb, 8, 8);
        put(cb, 0x0c, 16);
        put(cb, 0x10, 1);
        put(cb, 0x14, 0x30);
        put(cb, 0x1c, 0x34);
        put(cb, 0x24, 0x36);
        assert(valid(cb));
        cb.resize(0x30);
        assert(!valid(cb));
    }

    // Silkys / Pajamas GAMEDAT PAC2: 16 header + 32 name + 8 offset/size
    a = "GAMEDAT PAC2";
    a.resize(16 + 32 + 8);
    put(a, 12, 1);
    a[16] = 'a';
    put(a, 16 + 32, 0);
    put(a, 16 + 32 + 4, 1);
    check<mountSilkysGameDat>(argv[1], a);

    // RPG Maker RGSS3A header validator
    {
        MountedPack pack;
        string rg = "RGSSAD\0\x03"s;
        rg.resize(16);
        ofstream(argv[1], ios::binary) << rg;
        assert(mountArchive<mountRpgMakerRgssadHeader>(argv[1], pack));
        rg[7] = 99;
        ofstream(argv[1], ios::binary) << rg;
        assert(!mountArchive<mountRpgMakerRgssadHeader>(argv[1], pack));
    }

    // Unreal Engine .uasset header validator
    {
        MountedPack pack;
        string ue(40, '\0');
        put(ue, 0, 0x9e2a83c1u);
        ofstream(argv[1], ios::binary) << ue;
        assert(mountArchive<mountUnrealHeader>(argv[1], pack));
        ue.resize(16);
        ofstream(argv[1], ios::binary) << ue;
        assert(!mountArchive<mountUnrealHeader>(argv[1], pack));
    }

    // RAD Bink video header validator
    {
        MountedPack pack;
        string bk = "BIKi";
        bk.resize(48);
        put(bk, 4, 40);
        ofstream(argv[1], ios::binary) << bk;
        assert(mountArchive<mountBinkHeader>(argv[1], pack));
        put(bk, 4, 999);
        ofstream(argv[1], ios::binary) << bk;
        assert(!mountArchive<mountBinkHeader>(argv[1], pack));
    }

    // RAD Smacker video header validator
    {
        MountedPack pack;
        string sm = "SMK2";
        sm.resize(108);
        put(sm, 4, 640);
        put(sm, 8, 480);
        put(sm, 12, 10);
        ofstream(argv[1], ios::binary) << sm;
        assert(mountArchive<mountSmackerHeader>(argv[1], pack));
        sm.resize(64);
        ofstream(argv[1], ios::binary) << sm;
        assert(!mountArchive<mountSmackerHeader>(argv[1], pack));
    }

    // Valve GoldSrc WAD3 lump directory parser
    {
        MountedPack pack;
        string wad = "WAD3";
        wad.resize(12 + 1 + 32);
        put(wad, 4, 1);
        put(wad, 8, 13);
        wad[12] = 'X';
        put(wad, 13, 12);
        put(wad, 13 + 4, 1);
        wad[13 + 16] = 'a';
        ofstream(argv[1], ios::binary) << wad;
        assert(mountArchive<mountGoldSrcWad>(argv[1], pack) && pack.entries.size() == 1);
        assert(pack.entries[0].name == "a" && pack.entries[0].size == 1);
        put(wad, 13 + 4, 999);
        ofstream(argv[1], ios::binary) << wad;
        assert(!mountArchive<mountGoldSrcWad>(argv[1], pack));
    }

    // Propeller PAK0 header validator
    {
        MountedPack pack;
        string pr = "PAK0";
        pr.resize(20);
        ofstream(argv[1], ios::binary) << pr;
        assert(mountArchive<mountPropellerPak0Header>(argv[1], pack));
        pr.resize(8);
        ofstream(argv[1], ios::binary) << pr;
        assert(!mountArchive<mountPropellerPak0Header>(argv[1], pack));
    }

    // Leaf KCAP v0 header validator
    {
        MountedPack pack;
        string lf = "KCAP";
        lf.resize(0x28);
        put(lf, 4, 1);
        put(lf, 0x20, 0x28);
        ofstream(argv[1], ios::binary) << lf;
        assert(mountArchive<mountLeafKcapHeader>(argv[1], pack));
        put(lf, 0x20, 0x99);
        ofstream(argv[1], ios::binary) << lf;
        assert(!mountArchive<mountLeafKcapHeader>(argv[1], pack));
    }

    // ExHIBIT GYU\x1a 36-byte header validator
    {
        MountedPack pack;
        string g = "GYU\x1a";
        g.resize(40);
        put(g, 12, 24);
        put(g, 16, 64);
        put(g, 20, 64);
        put(g, 24, 4);
        ofstream(argv[1], ios::binary) << g;
        assert(mountArchive<mountExhibitGyuHeader>(argv[1], pack));
        put(g, 24, 999);
        ofstream(argv[1], ios::binary) << g;
        assert(!mountArchive<mountExhibitGyuHeader>(argv[1], pack));
    }

    // NEKOPACK header validator
    {
        MountedPack pack;
        string nk = "NEKOPACK";
        nk.resize(0x18 + 8);
        put(nk, 0x14, 8);
        ofstream(argv[1], ios::binary) << nk;
        assert(mountArchive<mountNekopackHeader>(argv[1], pack));
        put(nk, 0x14, 999);
        ofstream(argv[1], ios::binary) << nk;
        assert(!mountArchive<mountNekopackHeader>(argv[1], pack));
    }

    // CMVS CPZ6 header validator
    {
        MountedPack pack;
        string c = "CPZ6";
        c.resize(36);
        ofstream(argv[1], ios::binary) << c;
        assert(mountArchive<mountCmvsCpzHeader>(argv[1], pack));
        c[3] = '9';
        ofstream(argv[1], ios::binary) << c;
        assert(!mountArchive<mountCmvsCpzHeader>(argv[1], pack));
    }

    // Plain GXP directory and file bounds.
    {
        auto gx = gxp_fixture::bundle({{u"assets\\朝.txt", "abc"}});
        MountedPack pack;
        ofstream(argv[1], ios::binary) << gx;
        assert(mountArchive<mountGigaGxp>(argv[1], pack));
        assert(pack.entries.size() == 1 && pack.entries[0].name == "assets/朝.txt");
        assert(pack.entries[0].offset == gx.size() - 3 && pack.entries[0].size == 3);
        gx.pop_back();
        ofstream(argv[1], ios::binary) << gx;
        assert(!mountArchive<mountGigaGxp>(argv[1], pack));
    }

    // GEM AXRe header validator
    {
        string gm = "AXRe";
        gm.resize(20);
        ofstream(argv[1], ios::binary) << gm;
        assert(gem::hasAxrHeader(argv[1]));
        gm.resize(8);
        ofstream(argv[1], ios::binary) << gm;
        assert(!gem::hasAxrHeader(argv[1]));
    }

    // E3 PackDat3 has a packed length at +0x104, not +0x108.
    a = "PackDat3";
    a.resize(0x118);
    put(a, 8, 1);
    a[12] = 's';
    put(a, 0x10c, 0x118);
    put(a, 0x110, 1);
    put(a, 0x114, 16);
    check<mountE3PackDat>(argv[1], a);

    // LiveMaker vff header validator
    {
        MountedPack pack;
        string lm = "vff";
        lm.resize(20);
        ofstream(argv[1], ios::binary) << lm;
        assert(mountArchive<mountLiveMakerVffHeader>(argv[1], pack));
        lm.resize(8);
        ofstream(argv[1], ios::binary) << lm;
        assert(!mountArchive<mountLiveMakerVffHeader>(argv[1], pack));
    }

    // LÖVE ZIP header validator
    {
        MountedPack pack;
        string lv = "PK\x03\x04";
        lv.resize(40);
        put16(lv, 26, 8);
        ofstream(argv[1], ios::binary) << lv;
        assert(mountArchive<mountLove2dZipHeader>(argv[1], pack));
        put16(lv, 26, 99);
        ofstream(argv[1], ios::binary) << lv;
        assert(!mountArchive<mountLove2dZipHeader>(argv[1], pack));
    }

    // PICO-8 text cartridge validator
    {
        MountedPack pack;
        string p8 = "pico-8 cartridge // http://www.pico-8.com\n";
        ofstream(argv[1], ios::binary) << p8;
        assert(mountArchive<mountPico8Header>(argv[1], pack));
        ofstream(argv[1], ios::binary) << "not a pico8 cart";
        assert(!mountArchive<mountPico8Header>(argv[1], pack));
    }

    // TIC-80 cartridge validator
    {
        MountedPack pack;
        string tic = "-- title: Ocha Demo\n";
        ofstream(argv[1], ios::binary) << tic;
        assert(mountArchive<mountTic80Header>(argv[1], pack));
        ofstream(argv[1], ios::binary) << "not a tic80 cart";
        assert(!mountArchive<mountTic80Header>(argv[1], pack));
    }

    auto checkSimple = [&](bool (*fn)(FILE *, ocha::runtime::u64, MountedPack &),
                           const string &okData, const string &badData) {
        auto runOne = [&](const string &data) {
            ofstream(argv[1], ios::binary) << data;
            MountedPack pack;
            FILE *f = ocha::runtime::openBinary(argv[1], "rb");
            if (!f) return false;
            auto sz = ocha::runtime::seekOffset(f, 0, SEEK_END) ? ocha::runtime::tellOffset(f) : 0;
            bool ok = fn(f, sz, pack) && !pack.entries.empty();
            fclose(f);
            return ok;
        };
        assert(runOne(okData));
        assert(!runOne(badData));
    };
    {
        string rl = "KOEPAC"; rl.resize(20);
        checkSimple(mountRealLiveKoeHeader, rl, "KOEPAC");
    }
    {
        string sg(0x64, '\0'); put(sg, 0, 0x5c);
        checkSimple(mountSiglusPckHeader, sg, string(0x20, '\0'));
    }
    {
        string s3(600, '\0'); s3[0] = 1;
        checkSimple(mountSystem3AldHeader, s3, string(128, '\0'));
    }
    {
        string fv(32, '\0'); put(fv, 0, 1); put(fv, 4, 4);
        checkSimple(mountFvpBinHeader, fv, string(8, '\0'));
    }
    {
        string tk = "TArc"; tk.resize(20); put(tk, 8, 1);
        checkSimple(mountTanukiTacHeader, tk, "TArc");
    }
    {
        string wf = "DX"; wf.resize(20); put(wf, 4, 8);
        checkSimple(mountWolfHeader, wf, "DX");
    }
    {
        string ad(20, '\0'); put(ad, 0, 1); put(ad, 4, 8);
        checkSimple(mountAdvHdArcHeader, ad, string(8, '\0'));
    }
    {
        string a6(4 + 272, '\0'); put(a6, 0, 1);
        checkSimple(mountAi6WinArcHeader, a6, string(32, '\0'));
    }
    {
        string a5(4 + 32, '\0'); put(a5, 0, 1);
        checkSimple(mountAi5WinArcHeader, a5, string(8, '\0'));
    }
    {
        string cs(16, '\0'); put(cs, 0, 1);
        checkSimple(mountCircusPckHeader, cs, string(4, '\0'));
    }
    checkSimple(mountDefoldProject, "[project]\ntitle=Demo\n", "no header");
    checkSimple(mountCocos2dProject, "{\"engine\":\"cocos2d-x\"}", "{}");
    checkSimple(mountConstructRuntime, "// Construct 3 runtime", "// plain js");
    checkSimple(mountBitsyGame, "# BITSY VERSION 8.0\n", "not bitsy");
    checkSimple(mountGbStudioProject, "{\"_resourceType\":\"project\"}", "{}");

    checkSimple(mountCryEngineCfg, "sys_game_folder=Game\n", "no key");
    checkSimple(mountElectronManifest, "{\"devDependencies\":{\"electron\":\"30\"}}", "{}");
    checkSimple(mountNwjsManifest, "{\"name\":\"app\",\"node-webkit\":true}", "{}");
    checkSimple(mountLightVnSettings, "<settings engine=\"Light.vn\"></settings>", "<xml/>");
    checkSimple(mountMonogatariScript, "// Monogatari engine", "// plain js");
    checkSimple(mountVnMakerSystem, "{\"gameTitle\":\"Demo\"}", "bad");
    checkSimple(mountPygameScript, "import pygame\n", "print('hi')\n");
    checkSimple(mountSrpgStudioProject, "SRPG\1\0\0\1\xc0\4\0\0"s + string(20, 0),
                "SRPG Studio Project" + string(32, 0));

    cout << "Eighty-three engine-specific archive parsers passed valid and truncated samples\n";
}
