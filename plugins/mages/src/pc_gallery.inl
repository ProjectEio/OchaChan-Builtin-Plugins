// The thumbnail atlas is ordered by scene, not archive file number.
// 76 thumbnails in album_thum, a final one under the album background.
// Ordered variants are grouped together; C13 also contains cutout layers.
struct AlbumGroup {
    u32 first, last;
};
static constexpr AlbumGroup albumGroups[]{
    {207,207}, {208,212}, {213,213}, {214,217}, {218,218}, {219,219}, {220,220}, {221,221},
    {222,223}, {224,224}, {331,331}, {225,225}, {226,226}, {227,242}, {266,266}, {267,270},
    {271,271}, {272,272}, {282,282}, {273,273}, {274,274}, {321,321}, {317,318}, {283,288},
    {289,289}, {275,275}, {276,276}, {277,277}, {278,281}, {290,290}, {291,291}, {292,293},
    {294,295}, {296,298}, {299,299}, {324,324}, {300,300}, {301,301}, {302,302}, {303,303},
    {304,304}, {305,306}, {319,320}, {307,307}, {316,316}, {308,308}, {309,309}, {310,310},
    {314,314}, {315,315}, {311,311}, {312,313}, {243,243}, {244,244}, {245,246}, {322,323},
    {247,247}, {248,248}, {249,250}, {251,251}, {252,252}, {253,253}, {254,254}, {325,327},
    {255,257}, {265,265}, {258,259}, {260,262}, {263,264}, {334,334}, {335,335}, {336,336},
    {337,337}, {328,329}, {330,330}, {338,339}, {332,333},
    {512,512}, {513,513}, {514,514}, {515,515}, {526,526}, {527,527}
};
static_assert(size(albumGroups) == 83);
static constexpr int albumPages = (size(albumGroups) + 11) / 12;
static int albumIndex(u32 id) {
    for (size_t i = 0; i < size(albumGroups); ++i)
        if (id >= albumGroups[i].first && id <= albumGroups[i].last)
            return int(i);
    return -1;
}
int variantAt(int group) const {
    if (size_t(group) >= size(albumGroups))
        return -1;
    auto a = albumGroups[group];
    for (u32 id : rows)
        if (id >= a.first && id <= a.last)
            return int(id);
    return -1;
}
void albumRows() {
    for (auto group : albumGroups)
        for (u32 i = group.first; i <= group.last; ++i) {
            bool visible = i >= albumMail ? bool(records.pictures >> (i - albumMail) & 1)
                                         : collection.gallery[i] && arc.find("bg/" + to_string(i));
            if (visible)
                rows.push_back(i);
        }
    pc.cgGuide = true;
    pc.zoom = 0;
    pc.panX = pc.panY = 0;
}
void showCG(int id) {
    if (id < 0)
        return;
    detail = id;
    int pos = albumIndex(id);
    if (pos >= 0) {
        page = pos / 12;
        focus = pos % 12;
    }
    pc.panX = pc.panY = 0;
    pc.zoom = 0;
}
void browseCG(int delta) {
    auto it = find(rows.begin(), rows.end(), u32(detail));
    if (it == rows.end())
        return;
    auto n = int(rows.size());
    showCG(rows[(int(it - rows.begin()) + n + delta) % n]);
}
bool albumInput(int cmd) {
    if (cmd == Leave) {
        closeExtra();
        return true;
    }
    if (detail >= 0) {
        if (cmd == OCHA_ACT_BACK || cmd == ReturnList) {
            detail = -1;
            pc.cgGuide = true;
            return true;
        }
        if (cmd == Pc::NormalMode || cmd == OCHA_ACT_HIDE_UI || cmd == OCHA_ACT_AUTO)
            pc.cgGuide = !pc.cgGuide;
        else if (cmd == Pc::ZoomIn || cmd == Pc::Handset || cmd == Pc::ZoomOut) {
            pc.zoom = clamp(pc.zoom + (cmd == Pc::ZoomOut ? -1 : 1), 0, 6);
            if (!pc.zoom)
                pc.panX = pc.panY = 0;
        } else if (cmd == NextCG || cmd == OCHA_ACT_CONFIRM || cmd == Pc::PageLater || cmd == More)
            browseCG(1);
        else if (cmd == PrevCG || cmd == Pc::PageEarlier || cmd == Prev)
            browseCG(-1);
        else if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
            if (pc.zoom || pc.panRangeX > 1 || pc.panRangeY > 1) {
                if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)
                    pc.panX = clamp(pc.panX + (cmd == OCHA_ACT_LEFT ? -72.f : 72.f),
                                    -pc.panRangeX, pc.panRangeX);
                else
                    pc.panY = clamp(pc.panY + (cmd == OCHA_ACT_UP ? -72.f : 72.f),
                                    -pc.panRangeY, pc.panRangeY);
            } else
                browseCG(cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_UP ? -1 : 1);
        } else
            return false;
        return true;
    }
    if (cmd == OCHA_ACT_BACK) {
        closeExtra();
        return true;
    }
    if (cmd == OCHA_ACT_CONFIRM)
        cmd = Item + focus;
    if (cmd >= Item && cmd < Item + 12) {
        int row = cmd - Item;
        if (page * 12 + row < int(size(albumGroups))) {
            focus = row;
            showCG(variantAt(page * 12 + row));
        }
        return true;
    }
    if (cmd >= Pc::AlbumPage && cmd < Pc::AlbumPage + albumPages)
        page = cmd - Pc::AlbumPage;
    else if (cmd == Prev || cmd == More || cmd == Pc::PageEarlier || cmd == Pc::PageLater)
        page = (page + albumPages + (cmd == Prev || cmd == Pc::PageEarlier ? -1 : 1)) % albumPages;
    else if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
        if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT) {
            int n = int(size(albumGroups));
            int pos = (page * 12 + focus + n + (cmd == OCHA_ACT_LEFT ? -1 : 1)) % n;
            page = pos / 12;
            focus = pos % 12;
        } else {
            do {
                focus = (focus + (cmd == OCHA_ACT_UP ? 8 : 4)) % 12;
            } while (page * 12 + focus >= int(size(albumGroups)));
        }
    } else
        return false;
    focus = min(focus, int(size(albumGroups)) - page * 12 - 1);
    return true;
}
void albumButtons(vector<Button> &b) const {
    b.clear();
    if (detail >= 0) {
        b.push_back({ReturnList, "返回图册", 533, 649, 108, 71});
        b.push_back({Pc::ZoomOut, "缩小", 398, 649, 60, 71});
        b.push_back({Pc::ZoomIn, "放大", 458, 649, 75, 71});
        b.push_back({Pc::NormalMode, "操作指南", 257, 649, 141, 71});
        b.push_back({PrevCG, "上一张", 0, 0, 243, 720});
        b.push_back({NextCG, "下一张", 243, 0, 1037, 720});
        return;
    }
    for (int i = 0; i < 12 && page * 12 + i < int(size(albumGroups)); ++i) {
        int pos = page * 12 + i;
        b.push_back(Pc::region(Item + i, variantAt(pos) < 0 ? "未解锁" : "CG " + two(pos + 1),
                               layout::album[1 + i]));
    }
    for (int i = 0; i < albumPages; ++i) {
        auto area = layout::album[13 + i];
        area.x += 13;
        area.w = 60;
        area.h = 59;
        area.y -= 13;
        b.push_back(Pc::region(Pc::AlbumPage + i, to_string(i + 1), area));
    }
    b.push_back({Prev, "上一页", 205, 650, 64, 62});
    b.push_back({More, "下一页", 269, 650, 72, 62});
    b.push_back({Leave, "返回", 343, 650, 121, 62});
}
void albumScreen() {
    tell(OCHA_NOTICE_MODAL, "1");
    if (!stage.ready)
        return;
    if (detail >= 0) {
        stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
        bool portrait = u32(detail) >= albumMail;
        auto t = stage.texture(arc, portrait ? "attachment/" + to_string(detail - albumMail) :
                                               "art/" + to_string(detail));
        if (t.id && t.w && t.h) {
            float sx = 1280.f / t.w, sy = 720.f / t.h;
            float scale = (portrait ? min(sx, sy) : max(sx, sy)) * (1 + .25f * pc.zoom);
            float w = t.w * scale, h = t.h * scale;
            pc.panRangeX = max(0.f, (w - 1280) / 2);
            pc.panRangeY = max(0.f, (h - 720) / 2);
            pc.panX = clamp(pc.panX, -pc.panRangeX, pc.panRangeX);
            pc.panY = clamp(pc.panY, -pc.panRangeY, pc.panRangeY);
            stage.drawQuad(t.id, (1280 - w) / 2 - pc.panX, (720 - h) / 2 - pc.panY, w, h, white, false);
        }
        if (pc.cgGuide)
            prompt(Prompt::CG);
        return;
    }
    backdrop("album");
    for (int i = 0; i < 12; ++i) {
        int pos = page * 12 + i;
        auto r = layout::album[1 + i];
        bool active = pressed ? pressed == Item + i : focus == i;
        float x = r.x + 2.f, y = r.y + 2.f;
        int first = variantAt(pos);
        if (pos >= int(size(albumGroups))) {
            pcChip("album", 1921, 556, 363, 204, x, y);
            continue;
        }
        int offset = active ? 1452 : 0;
        if (first < 0)
            pcChip("album", 1920 + (active ? 364 : 0), 0, 362, 204, x, y);
        else if (pos < 76)
            pcChip("album_thum", 1 + 363 * (pos % 4) + offset, 1 + pos / 4 * 411 / 2,
                   361, 204, x, y);
        else if (pos == 76)
            pcChip("album", 1 + offset, 1104, 361, 204, x, y);
        else {
            stage.drawColorRect(layout::px(x), layout::px(y), 241, 136, 0xff061124);
            stage.picture(arc, "attachment/" + to_string(first - albumMail), layout::px(x + 90),
                          layout::px(y), 120, 136);
        }
        pcChip("album", 1920 + (active ? 364 : 0), 311, 363, 204, x, y);
        auto group = albumGroups[pos];
        if (first >= 0 && group.last > group.first) {
            int unlocked = int(count_if(rows.begin(), rows.end(), [&](u32 id) {
                return id >= group.first && id <= group.last;
            }));
            string digits = to_string(unlocked) + "/" + to_string(group.last - group.first + 1);
            float left = x + 354 - 24 * digits.size();
            for (char c : digits) {
                pcChip("album", 1920 + 24 * (c == '/' ? 10 : c - '0'), 518, 24, 31, left, y + 165);
                left += 24;
            }
        }
    }
    for (int i = 0; i < albumPages; ++i) {
        auto a = layout::album[13 + i];
        int brush = pressed == Pc::AlbumPage + i ? 2 : page == i ? 0 : 1;
        pcChip("album", 1920 + 87 * brush, 276, 87, 35, a.x, a.y);
    }
    pcChip("album", 1920 + 48 * (page + 1), 216, 48, 60, 1689, 868.5f);
    pcChip("data01", 259, 279, 52, 41, 1734, 887);
    prompt(Prompt::Library);
}
