#pragma once
#include "progress.hpp"

namespace ocha::mages {
// Local records, numbered like the PC scripts. This profile is intentionally
// separate from route bookmarks and from the older, partial award display.
struct RecordsData {
    static constexpr u64 all = (u64(1) << 42) - 1;
    static constexpr u32 endings[]{16, 18, 17, 15, 14, 12};
    static constexpr u32 rareMail[]{321, 447, 556, 498, 624};
    static constexpr const char *labels[] = {"达成其余全部成就",
                                             "启动游戏",
                                             "完成序章",
                                             "完成第一章",
                                             "完成第二章",
                                             "完成第三章",
                                             "完成第四章",
                                             "完成第五章",
                                             "完成第六章",
                                             "完成第七章",
                                             "完成第八章",
                                             "完成第九章",
                                             "抵达命运石之门",
                                             "通过邮件与红莉栖成为朋友",
                                             "红莉栖结局",
                                             "真由理结局",
                                             "铃羽结局",
                                             "琉华结局",
                                             "菲莉丝结局",
                                             "走完全部六条路线",
                                             "收集 25% 的 CG",
                                             "收集 50% 的 CG",
                                             "收集 75% 的 CG",
                                             "收集全部 CG",
                                             "查看已发送邮件",
                                             "阅读来信",
                                             "用关键词回复邮件",
                                             "世界线变动时留下未读邮件",
                                             "更换手机壁纸",
                                             "更换铃声",
                                             "忽略一次来电",
                                             "收齐雷NET翔的 13 段剧情",
                                             "收齐呱呱蛙壁纸",
                                             "收齐四首附件铃声",
                                             "收齐两张乌帕壁纸",
                                             "收齐三张混沌角色壁纸",
                                             "红莉栖的第二次泡面请求",
                                             "真由理开始做服装的契机",
                                             "铃羽的格斗邀请",
                                             "琉华和姐姐的往事",
                                             "菲莉丝的红茶邀请",
                                             "电话微波炉累计输错十次"};
    static_assert(size(labels) == 42);
    u32 fingerprint = 0;
    u32 pictures = 0, tones = 0, stories = 0, errors = 0;
    u64 earned = 0;
    array<u8, 110> cg{};
    bool operator==(const RecordsData &) const = default;
    u32 countAwards() const { return popcount(earned & all); }
    bool got(u32 id) const { return id < 42 && (earned >> id & 1); }
    void give(u32 id) {
        if (id < 42)
            earned |= u64(1) << id;
    }
    void mail(u32 id) {
        give(25);
        if (id == 334)
            give(13);
        for (u32 i = 0; i < size(rareMail); ++i)
            if (id == rareMail[i])
                give(36 + i);
    }
    // The script has 104 distinct illustration flags. Five picture events
    // arrive in the inbox. Image 14 is an outgoing photo, available
    // for replay but outside the incoming set.
    static constexpr u32 photoIds[]{0, 1, 2, 3, 15};
    void file(const Attachment &a, size_t index) {
        if (index < a.images.size()) {
            u32 id = a.images[index];
            if (id < 16)
                pictures |= 1u << id;
        }
        if (index < a.tones.size() && a.tones[index] < 11)
            tones |= 1u << a.tones[index];
        if (index < a.articles.size() && a.articles[index] < 27)
            stories |= 1u << a.articles[index];
    }
    u32 countCG() const {
        u32 n = u32(count(cg.begin() + 1, cg.end(), u8(1)));
        for (auto id : photoIds)
            n += pictures >> id & 1;
        return n;
    }
    void check() {
        earned &= all;
        give(1);
        if (all_of(begin(endings), end(endings), [&](u32 id) { return got(id); }))
            give(19);
        u32 total = countCG();
        for (u32 i = 1; i <= 4; ++i)
            if (total * 4 >= 109 * i)
                give(19 + i);
        if ((stories >> 10 & 8191) == 8191)
            give(31);
        constexpr u32 frogs = (3 << 4) | (7 << 10);
        if ((pictures & frogs) == frogs)
            give(32);
        if ((tones >> 7 & 15) == 15)
            give(33);
        if ((pictures >> 6 & 3) == 3)
            give(34);
        constexpr u32 chaos = (3 << 8) | (1 << 13);
        if ((pictures & chaos) == chaos)
            give(35);
        if (errors >= 10)
            give(41);
        if ((earned | 1) == all)
            give(0);
    }
    void fromPrevious(u64 old) {
        earned |= old & 0xffc;
        for (u32 i = 0; i < size(endings); ++i)
            if (old >> (48 + i) & 1)
                give(endings[i]);
        if (old >> 47 & 1)
            errors = 10;
        if (got(12) || got(14))
            give(13);
        if (got(12) || got(14) || got(15))
            for (u32 i = 2; i <= 11; ++i)
                give(i);
        check();
    }
    void visit(const Player &p) {
        earned |= p.awards & (0xffcull | (1ull << 25) | (1ull << 26) | (1ull << 30));
        for (u32 i = 1; i < cg.size(); ++i)
            cg[i] |= p.illustrations[i];
        for (u32 id : p.inspected)
            mail(id);
        if (p.phone.has(334, 1))
            give(13);
        if (p.script >= 126)
            give(8);
        if (p.script >= 142)
            give(9);
        if (p.script >= 156)
            give(10);
        if (p.unreadLost)
            give(27);
        if (p.ended) {
            constexpr u32 last[] = {125, 141, 155, 176, 179, 187};
            for (u32 i = 0; i < size(last); ++i)
                if (p.script == last[i])
                    give(endings[i]);
        }
    }
};
} // namespace ocha::mages
