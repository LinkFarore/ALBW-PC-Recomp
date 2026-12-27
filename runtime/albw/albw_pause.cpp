// See albw_pause.h.
#include "albw_pause.h"

#include "albw_messages.h"
#include "albw_ui_draw.h"

#include "oot3d_native_a32_memory.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace albw {

namespace {

using Box = PauseMenu::Box;

// ---- Look -----------------------------------------------------------------

// Colours (0xAABBGGRR).
constexpr uint32_t kGold = 0xFF7CD8F2, kCream = 0xFFD9EEF6, kDim = 0xFF8FA4AE, kInk = 0xFF08223A,
                   kInkSoft = 0xFF2A4660, kParchment = 0xFFB4DEEE, kPanel = 0xF00C1A2A, kBackdrop = 0xF208101A,
                   kSocketEmpty = 0x80FFFFFF;

// Timings (seconds).
constexpr double kOpenFade = 0.15, kPageSlide = 0.16, kCursorGlide = 0.09, kFirstRepeat = 0.38, kRepeat = 0.09,
                 kFlash = 0.45, kMessageShown = 3.0;

float EaseOut(double t) {
    const float x = float(std::clamp(t, 0.0, 1.0));
    return 1 - (1 - x) * (1 - x) * (1 - x);
}

// The game's window (Lyt_Game's gold-cornered frame over its rounded
// base), any size: `fill` tints the base.
void Window(UiPainter& p, float x, float y, float w, float h, float u, uint32_t fill, float opacity = 1.0f) {
    const float c = 72 * u;
    p.NineSlice("SRC_WinFrameBase_00", "SRC_WinFrameBase_00#h", "SRC_WinFrameBase_00#v", "SRC_WinFrameBase_00#c", x, y,
                w, h, c, fill, opacity * float(fill >> 24) / 255.0f);
    p.NineSlice("SRC_WinFrame_02", "SRC_WinFrame_02#h", "SRC_WinFrame_02#v", "", x, y, w, h, c, 0xFFFFFFFF, opacity);
}

// The game's pause-screen plate (BtnPause_00: a left end; the game's window
// pane mirrors it for the right end and stretches its middle), lit with
// BtnPause_01 over it (a silver rim, open in the middle) when chosen.
void Plate(UiPainter& p, float x, float y, float w, float h, bool lit, float opacity = 1.0f) {
    // The texture's picture is rows 9..56 of 64: scale so that fills h.
    const float k = h / 47.0f;
    const float th = 64 * k, ty = y - 9 * k, cap = std::min(32 * k, w / 2);
    for (const char* end : {"BtnPause_00", "BtnPause_01"}) {
        if (end[10] == '1' && !lit) break;
        const std::string mid = std::string(end) + "#mid";
        p.Sprite(end, x, ty, cap, th, 0xFFFFFFFF, opacity);
        p.SpriteFlipped(end, x + w - cap, ty, cap, th, true, false, 0xFFFFFFFF, opacity);
        if (w > 2 * cap) p.Sprite(mid, x + cap - 1, ty, w - 2 * cap + 2, th, 0xFFFFFFFF, opacity);
    }
}

// The game's gold corner brackets around a box (SRC_CursorLT_00 turned four ways).
void Brackets(UiPainter& p, float x, float y, float w, float h, float size, float opacity = 1.0f) {
    p.SpriteFlipped("SRC_CursorLT_00", x, y, size, size, false, false, 0xFFFFFFFF, opacity);
    p.SpriteFlipped("SRC_CursorLT_00", x + w - size, y, size, size, true, false, 0xFFFFFFFF, opacity);
    p.SpriteFlipped("SRC_CursorLT_00", x, y + h - size, size, size, false, true, 0xFFFFFFFF, opacity);
    p.SpriteFlipped("SRC_CursorLT_00", x + w - size, y + h - size, size, size, true, true, 0xFFFFFFFF, opacity);
}

// An item socket (the game's ring), dimmed when empty.
void Socket(UiPainter& p, float cx, float cy, float size, float u, bool filled) {
    p.Sprite("ISS_RootBtnOnOff", cx - size / 2, cy - size / 2, size, size, filled ? 0xFFFFFFFF : kSocketEmpty,
             filled ? 1.0f : 0.55f, true, 3 * u);
}

// ---- Items ----------------------------------------------------------------

// The game's text labels for an item: its Items-screen name and description.
struct ItemText {
    std::string Name, Description;
    std::string PlainName, PlainDescription;  // the plain item's, if the game has no text for this level
};

// The game's labels: is_name_<id> / is_instruction_<id>, with _lv2 for a
// nice item and _rental for a rented one where the game has them.
ItemText TextFor(Item item, uint8_t level, BottleContents contents) {
    auto with = [](std::string id) { return ItemText{"is_name_" + id, "is_instruction_" + id, "", ""}; };
    auto leveled = [&](const char* id) {
        ItemText t = with(std::string(id) + (level == kRented ? "_rental" : level >= kNice ? "_lv2" : ""));
        t.PlainName = std::string("is_name_") + id;
        t.PlainDescription = std::string("is_instruction_") + id;
        return t;
    };
    switch (item) {
    case Item::Bombs: return leveled("bomb");
    case Item::Boomerang: return leveled("boomerang");
    case Item::Bow: return leveled("bow");
    case Item::BowOfLight: return with("bow_light");
    case Item::Hammer: return leveled("hammer");
    case Item::SandRod: return leveled("sandrod");
    case Item::FireRod: return leveled("firerod");
    case Item::IceRod: return leveled("icerod");
    case Item::TornadoRod: return leveled("tornaderod");
    case Item::Hookshot: return leveled("hookshot");
    case Item::Lamp: return leveled("lantern");
    case Item::Net: return leveled("net");
    case Item::HintGlasses: return with("hintglass");
    case Item::ScootFruit: return with("doron");
    case Item::FoulFruit: return with("durian");
    case Item::Bottle1: case Item::Bottle2: case Item::Bottle3: case Item::Bottle4: case Item::Bottle5:
        switch (contents) {
        case BottleContents::Empty: return with("bottle");
        case BottleContents::RedPotion: return with("potshop_red");
        case BottleContents::BluePotion: return with("potshop_blue");
        case BottleContents::PurplePotion: return with("potshop_purple");
        case BottleContents::YellowPotion: return with("potshop_yellow");
        case BottleContents::Fairy: return with("fairy");
        case BottleContents::Bee: return with("bee");
        case BottleContents::GoldenBee: return with("goldenbee");
        case BottleContents::Heart: return with("heart");
        case BottleContents::RedApple: return with("apple_red");
        case BottleContents::GreenApple: return with("apple_blue");
        case BottleContents::Letter: return with("message_bottle");
        case BottleContents::Milk: return with("milk");
        case BottleContents::PremiumMilk: return with("milk_matured");
        }
        break;
    default: break;
    }
    return {};
}

BottleContents ContentsOf(const PlayerState& player, Item item) {
    if (item < Item::Bottle1 || item > Item::Bottle5) return BottleContents::Empty;
    return player.Bottles[size_t(item) - size_t(Item::Bottle1)];
}

// The game's message, or the plain one's if it has none for this.
std::u16string Message(const GameText* text, const std::string& label, const std::string& plain = "") {
    if (!text) return {};
    const std::u16string& m = text->Get(label);
    if (!m.empty() || plain.empty()) return m;
    return text->Get(plain);
}

// The game breaks its descriptions for the 3DS's narrow screen: here a
// paragraph's lines are joined (blank lines still part paragraphs).
std::u16string Reflow(const std::u16string& text) {
    std::u16string out;
    for (size_t i = 0; i < text.size(); ++i) {
        char16_t c = text[i];
        if (c == u'\n') {
            if (i + 1 < text.size() && text[i + 1] == u'\n') {
                out += u"\n";
                while (i + 1 < text.size() && text[i + 1] == u'\n') ++i;
                continue;
            }
            c = u' ';
        }
        if (c == u' ' && (out.empty() || out.back() == u' ' || out.back() == u'\n')) continue;
        out += c;
    }
    return out;
}

// Grid geometry (design units).
constexpr Box kItemsPanel{90, 150, 1020, 760}, kCardBox{1150, 150, 680, 760};
constexpr float kCell = 150, kGridX = 140, kGridY = 250, kItemSocket = 128;
Box ItemCell(int i) {
    return {kGridX + float(i % PauseMenu::kColumns) * kCell, kGridY + float(i / PauseMenu::kColumns) * kCell, kCell,
            kCell};
}
// The equipped sockets beside the grid: X above Y.
constexpr float kEquipCx = 990, kEquipXcy = 380, kEquipYcy = 650, kEquipSocket = 150;

// ---- Collection -----------------------------------------------------------

struct CollectionEntry {
    const char* Icon = nullptr;  // null: not had
    std::string Name, Description;
    std::string Count;           // a number under it, if it has one
};

// The elements, in rows: equipment and pendants; gear; counted treasures.
constexpr int kCollectionCount = 19;
struct CollectionSpot {
    float Cx, Cy;
};
constexpr CollectionSpot kCollectionSpots[kCollectionCount] = {
    {215, 325}, {355, 325}, {495, 325}, {705, 325}, {845, 325}, {985, 325},                         // row 0
    {215, 530}, {345, 530}, {475, 530}, {605, 530}, {735, 530}, {865, 530}, {995, 530},             // row 1
    {215, 730}, {365, 730}, {515, 730}, {665, 730}, {815, 730}, {965, 730},                         // row 2
};
constexpr float kCollectionSocket = 112;

CollectionEntry CollectionAt(int i, const PlayerState& p) {
    auto lv = [&](Gear g) { return p.Level(g); };
    CollectionEntry e;
    auto set = [&](const char* icon, const std::string& id) {
        e.Icon = icon;
        e.Name = "cl_name_" + id;
        e.Description = "cl_instruction_" + id;
    };
    switch (i) {
    case 0: {
        const int sword = p.SwordLevel;
        if (sword == 2) set("CIS_Sword_00", "sword");
        else if (sword >= 3 && sword <= 5)
            set(sword == 3 ? "CIS_Sword_01" : sword == 4 ? "CIS_Sword_02" : "CIS_Sword_03",
                "masterswordLv" + std::to_string(sword - 2));
        break;
    }
    case 1: {
        const int shield = p.Levels[size_t(Item::Shield)];
        if (shield == 2) set("CIS_Shield_00", "shieldLv1");
        else if (shield >= 3) set("CIS_Shield_01", "shieldLv2");
        break;
    }
    case 2: {
        const int tunic = lv(Gear::Tunic);
        if (tunic >= 2 && tunic <= 4)
            set(tunic == 2 ? "CIS_Clothese_00" : tunic == 3 ? "CIS_Clothese_01" : "CIS_Clothese_02",
                "clothesLv" + std::to_string(tunic));
        break;
    }
    case 3: if (lv(Gear::PendantCourage) >= 2) set("CIS_Pendant_02", "courage"); break;
    case 4: if (lv(Gear::PendantPower) >= 2) set("CIS_Pendant_00", "power"); break;
    case 5: if (lv(Gear::PendantWisdom) >= 2) set("CIS_Pendant_01", "wisdom"); break;
    case 6:
        if (lv(Gear::Bracelet) == 1) set("CIS_Udewa_00", "emptyBracelet");
        else if (lv(Gear::Bracelet) >= 2) set("CIS_Udewa_01", "bracelet");
        break;
    case 7:
        if (lv(Gear::Glove) == 2) set("CIS_Glove_00", "powerglovesLv1");
        else if (lv(Gear::Glove) >= 3) set("CIS_Glove_01", "powerglovesLv2");
        break;
    case 8: if (lv(Gear::Boots) >= 2) set("CIS_Boots_00", "pegasus"); break;
    case 9: if (lv(Gear::Flippers) >= 2) set("CIS_Mizukaki_00", "web"); break;
    case 10: if (lv(Gear::BeeBadge) >= 2) set("CIS_Bee_00", "beebadge"); break;
    case 11: if (lv(Gear::StaminaScroll) >= 2) set("CIS_Torisetsu_00", "ganbari_power_up"); break;
    case 12: if (lv(Gear::SmoothGem) >= 2) set("CIS_SubeSube_00", "stonebeauty"); break;
    case 13:
        set(p.HeartPieces == 0   ? "CIS_Heart_00"
            : p.HeartPieces == 1 ? "CIS_Heart_01"
            : p.HeartPieces == 2 ? "CIS_Heart_02"
                                 : "CIS_Heart_03",
            "heartpiece");
        e.Count = std::to_string(p.HeartPieces) + "/4";
        break;
    case 14:
        set("II_Kinsuta32_00", "kinsta");
        e.Description = p.MaiamaiReturned >= 100 ? "cl_instruction_kinstacomplete" : "cl_instruction_kinstaFlagOn_00";
        e.Count = std::to_string(p.MaiamaiReturned) + "/100";
        break;
    case 15: case 16: case 17: {
        const int k = i - 15;
        static const char* kIcons[] = {"II_KimoB32_00", "II_KimoP32_00", "II_KimoY32_00"};
        static const char* kIds[] = {"liver_blue", "liver_purple", "liver_yellow"};
        set(kIcons[k], kIds[k]);
        e.Count = std::to_string(p.MonsterParts[size_t(k)]);
        break;
    }
    case 18:
        set("CIS_Rupee_00", "rupee");
        e.Count = std::to_string(p.RupeesHeld);
        break;
    default: break;
    }
    return e;
}

// ---- Map ------------------------------------------------------------------

constexpr Box kMapPanel{90, 150, 1740, 760}, kMapView{130, 185, 690, 690};
constexpr float kMapPixels = 512;   // the game's overworld map picture
constexpr float kMapFit = 690;      // its size at zoom 1 (design units)
constexpr float kZoomMin = 1, kZoomMax = 3.375f;

// A world's map picture, and the course whose positions it shows.
const char* MapKey(int world) { return world == 0 ? "Map:FieldLight" : "Map:FieldDark"; }

// Which world a course is in (0 Hyrule, 1 Lorule; -1 not known).
int WorldOf(int course) {
    switch (course) {
    case kCourseFieldLight: case kCourseIndoorLight: case kCourseCaveLight: return 0;
    case kCourseFieldDark: case kCourseIndoorDark: case kCourseCaveDark: return 1;
    case 9: case 10: case 11: case 12: return 0;  // Eastern Palace, House of Gales, Tower of Hera, Hyrule Castle
    case 13: case 14: case 15: case 16: case 17: case 18: case 19: case 20: case 21: return 1;  // Lorule's dungeons
    default: return -1;
    }
}

// The overworld's units to the map picture's pixels: 2 pixels a unit, the
// castles in the middle.
float MapPixel(float world) { return kMapPixels / 2 + 2 * world; }

// A dungeon's floors as the game names them on its buttons: 1F, 2F, B1.
std::string FloorName(int floor) { return floor < 0 ? "B" + std::to_string(-floor) : std::to_string(floor) + "F"; }

// The floor Link is on, as an index into the dungeon's floors (top first);
// the entrance's floor if it isn't known.
int LinkFloorIndex(const DungeonMapArt& art, const DungeonState& state) {
    // Link's floor, else the entrance's, else the first floor the list shows
    // (never a floor the game's list hides).
    for (int want : {state.LinkFloor, art.EntranceFloor()})
        for (size_t i = 0; i < art.Floors.size(); ++i)
            if (want != 0 && art.Floors[i].Floor == want && state.FloorListed(art, want)) return int(i);
    for (size_t i = 0; i < art.Floors.size(); ++i)
        if (state.FloorListed(art, art.Floors[i].Floor)) return int(i);
    return 0;
}

// The colour the touch screen covers the rooms Link hasn't seen with
// (Gm_MainSystemDungeonMapB's P_DungeonMapMask_00 material), 0xAABBGGRR.
constexpr uint32_t kUnseenRoom = 0xFF504132;
constexpr double kFloorFade = 0.2;

// ---- Saves ----------------------------------------------------------------

constexpr int kSaveSlots = 3, kSaveElements = 5;  // the slots, then Settings and Quit to title
Box SaveBox(int i) {
    if (i < kSaveSlots) return {420, 235 + float(i) * 170, 1080, 150};
    return i == kSaveSlots ? Box{530, 770, 400, 84} : Box{990, 770, 400, 84};
}

constexpr const char* kPageNames[kPausePageCount] = {"Items", "Gear", "Map", "Saves"};
// The game's own word for a page where it has one (its touch screen's tabs).
constexpr const char* kPageLabels[kPausePageCount] = {"L_Item_00_T_Btn_00", "L_Collect_00_T_Btn_00", nullptr, nullptr};

// The game's text for a label, else the port's English.
std::u16string Word(const GameText* text, const char* label, const char* english) {
    if (text && label) {
        const std::u16string& m = text->Get(label);
        if (!m.empty()) return m;
    }
    return Utf16FromUtf8(english);
}

}  // namespace

// ---- The menu --------------------------------------------------------------

const std::array<Item, PauseMenu::kColumns * PauseMenu::kRows>& PauseMenu::ItemOrder() {
    static const std::array<Item, kColumns * kRows> order = {
        Item::Bow,     Item::Boomerang,  Item::Hookshot,    Item::Bombs,     Item::FireRod,
        Item::IceRod,  Item::TornadoRod, Item::SandRod,     Item::Hammer,    Item::Lamp,
        Item::Net,     Item::HintGlasses, Item::ScootFruit, Item::FoulFruit, Item::BowOfLight,
        Item::Bottle1, Item::Bottle2,    Item::Bottle3,     Item::Bottle4,   Item::Bottle5,
    };
    return order;
}

int PauseMenu::CursorCount() const {
    switch (mPage) {
    case PausePage::Items: return kColumns * kRows;
    case PausePage::Collection: return kCollectionCount;
    case PausePage::Save: return kSaveElements;
    default: return 0;
    }
}

PauseMenu::Box PauseMenu::CursorBox(int i) const {
    switch (mPage) {
    case PausePage::Items: {
        const Box c = ItemCell(i);
        const float s = kItemSocket + 12;
        return {c.X + (c.W - s) / 2, c.Y + (c.H - s) / 2, s, s};
    }
    case PausePage::Collection: {
        const auto& spot = kCollectionSpots[std::clamp(i, 0, kCollectionCount - 1)];
        const float s = kCollectionSocket + 14;
        return {spot.Cx - s / 2, spot.Cy - s / 2, s, s};
    }
    case PausePage::Save: {
        const Box b = SaveBox(i);
        return {b.X - 10, b.Y - 10, b.W + 20, b.H + 20};
    }
    default: return {};
    }
}

int PauseMenu::Neighbour(int from, int dir) const {
    const int n = CursorCount();
    if (n == 0) return from;
    const Box a = CursorBox(from);
    const float ax = a.X + a.W / 2, ay = a.Y + a.H / 2;
    const bool horizontal = dir >= 2;
    const float sign = (dir == 0 || dir == 2) ? -1.0f : 1.0f;
    int best = -1, wrap = -1;
    float bestScore = 1e9f, wrapScore = -1e9f;
    for (int i = 0; i < n; ++i) {
        if (i == from) continue;
        const Box b = CursorBox(i);
        const float bx = b.X + b.W / 2, by = b.Y + b.H / 2;
        const float along = (horizontal ? bx - ax : by - ay) * sign;
        const float across = std::fabs(horizontal ? by - ay : bx - ax);
        if (horizontal && across > 20) continue;  // left / right stay in the row
        if (along > 1) {
            // The nearest row (or column) that way, then the nearest in it.
            const float score = along * (horizontal ? 1.0f : 4.0f) + across;
            if (score < bestScore) bestScore = score, best = i;
        } else {
            // Wrapping: the farthest the other way, the nearest across.
            const float score = -along * (horizontal ? 1.0f : 4.0f) - across;
            if (score > wrapScore) wrapScore = score, wrap = i;
        }
    }
    return best >= 0 ? best : wrap >= 0 ? wrap : from;
}

void PauseMenu::Play(MenuSound sound) const {
    if (mHooks.Sound) mHooks.Sound(sound);
}

void PauseMenu::MoveCursorTo(int index, const PlayerState&) {
    int& cursor = mCursor[size_t(mPage)];
    if (index == cursor) return;
    Play(mPage == PausePage::Collection ? MenuSound::GearCursor : MenuSound::Cursor);
    // Glide from where the bracket is now (mid-glide too).
    const Box to = CursorBox(cursor);
    const float t = EaseOut((mNow - mCursorTime) / kCursorGlide);
    mCursorFrom = {mCursorFrom.X + (to.X - mCursorFrom.X) * t, mCursorFrom.Y + (to.Y - mCursorFrom.Y) * t,
                   mCursorFrom.W + (to.W - mCursorFrom.W) * t, mCursorFrom.H + (to.H - mCursorFrom.H) * t};
    if (mCursorTime < 0 || mNow - mCursorTime > kCursorGlide) mCursorFrom = to;
    mCursorTime = mNow;
    cursor = index;
    mMessage.clear();
}

void PauseMenu::SetPage(PausePage page, const PlayerState& player) {
    if (page == mPage) return;
    Play(MenuSound::Tab);
    mPageFrom = int(mPage);
    mPage = page;
    mPageTime = mNow;
    mCursorTime = -10;
    mMessage.clear();
    mConfirm = {};
    mChoosing = false;
    if (page == PausePage::Save) RefreshSlots();
    if (page == PausePage::Map) {
        if (const DungeonMapArt* art = Dungeon()) {
            mMapWorld = 2;
            mFloor = mFloorFrom = LinkFloorIndex(*art, mDungeon);
            mFloorTime = -10;
        } else {
            const int world = WorldOf(player.Course);
            if (world >= 0) mMapWorld = world;
            CenterMapOnLink(player);
        }
    }
}

const DungeonMapArt* PauseMenu::Dungeon() const {
    if (!mDungeonMaps || !mDungeon.Valid) return nullptr;
    const DungeonMapArt* art = mDungeonMaps->ForCourse(mDungeon.Course);
    return art && !art->Floors.empty() ? art : nullptr;
}

std::vector<int> PauseMenu::ListedFloors() const {
    std::vector<int> listed;
    if (const DungeonMapArt* art = Dungeon())
        for (size_t i = 0; i < art->Floors.size(); ++i)
            if (mDungeon.FloorListed(*art, art->Floors[i].Floor)) listed.push_back(int(i));
    return listed;
}

void PauseMenu::ShowFloor(int index) {
    const DungeonMapArt* art = Dungeon();
    if (!art) return;
    index = std::clamp(index, 0, int(art->Floors.size()) - 1);
    if (index == mFloor) return;
    mFloorFrom = mFloor;
    mFloor = index;
    mFloorTime = mNow;
}

void PauseMenu::CenterMapOnLink(const PlayerState& player) {
    if (player.PositionValid && player.Course == (mMapWorld == 0 ? kCourseFieldLight : kCourseFieldDark)) {
        mMapX = MapPixel(player.PosX);
        mMapY = MapPixel(player.PosZ);
    } else {
        mMapX = mMapY = kMapPixels / 2;
    }
}

std::vector<int> PauseMenu::FoundVanes(int world) const {
    std::vector<int> out;
    if (!mDungeonMaps) return out;
    const auto& vanes = mDungeonMaps->Vanes();
    for (size_t i = 0; i < vanes.size() && i < mVaneFound.size(); ++i)
        if (vanes[i].World == world && mVaneFound[i]) out.push_back(int(i));
    return out;
}

void PauseMenu::ChooseVane(int index, const PlayerState& player) {
    // Irene comes where the bell can be rung (the game's own rule: the HUD
    // crosses the bell out elsewhere), and flies within that world.
    const int world = WorldOf(player.Course);
    const std::vector<int> found = FoundVanes(mMapWorld);
    const char* why = nullptr;
    if (!player.HasBell()) why = "Irene's bell isn't yours yet.";
    else if (mMapWorld != 2 && world >= 0 && world != mMapWorld) why = "Irene flies within the world Link is in.";
    else if (mMapWorld == 2 || !mBellUsable) why = "Irene can't come here.";
    else if (found.empty()) why = "No weather vanes found here yet.";
    if (why) {
        mMessage = why;
        mMessageTime = mNow;
        Play(MenuSound::NotAllowed);
        return;
    }
    if (std::find(found.begin(), found.end(), index) == found.end()) {
        // The nearest to Link (or to the middle of the view).
        const auto& vanes = mDungeonMaps->Vanes();
        const bool onMap = player.PositionValid && player.Course == (mMapWorld == 0 ? kCourseFieldLight : kCourseFieldDark);
        const float px = onMap ? player.PosX : (mMapX - kMapPixels / 2) / 2;
        const float pz = onMap ? player.PosZ : (mMapY - kMapPixels / 2) / 2;
        float best = 1e30f;
        for (int i : found) {
            const float d = std::hypot(vanes[size_t(i)].X - px, vanes[size_t(i)].Z - pz);
            if (d < best) best = d, index = i;
        }
    }
    mChoosing = true;
    mVane = index;
    mVaneTime = mNow;
    Play(MenuSound::Decide);
}

void PauseMenu::RefreshSlots() {
    for (int i = 0; i < kSaveSlots; ++i) mSlots[size_t(i)] = mHooks.Slot ? mHooks.Slot(i + 1) : SlotInfo{};
}

void PauseMenu::Back() {
    if (mConfirm.Kind != Confirm::What::None) {
        mConfirm = {};
        Play(MenuSound::Cancel);
    } else if (mPage == PausePage::Map && mChoosing) {
        mChoosing = false;  // as B: back from choosing a vane
        Play(MenuSound::Cancel);
    } else {
        Close();
    }
}

void PauseMenu::Close(bool quiet) {
    if (mOpen && !quiet) Play(MenuSound::PauseOut);
    if (mOpen) mClosedThisFrame = true;
    mOpen = false;
    mMessage.clear();
    mConfirm = {};
}

void PauseMenu::Equip(Item item, bool onX, PlayerState& player, Oot3dNativeGame::NativeA32Memory& memory) {
    const EquipResult r = EquipItem(memory, item, onX);
    if (r == EquipResult::Done || r == EquipResult::Swapped || r == EquipResult::Already) {
        mFlashX = onX;
        mFlashTime = mNow;
        Play(MenuSound::Equip);
    } else if (r == EquipResult::Failed) {
        mMessage = "Couldn't change items just now.";
        mMessageTime = mNow;
        Play(MenuSound::NotAllowed);
    } else if (r == EquipResult::NeedsPouch) {
        // \ue002: the X button icon (the painter draws the player's).
        Play(MenuSound::NotAllowed);
        mMessage = "Items go on \xEE\x80\x82 once you have the pouch.";
        mMessageTime = mNow;
    } else if (r == EquipResult::NotUsable) {
        Play(MenuSound::NotAllowed);
        mMessage = player.Levels[size_t(item)] == kNotOwned ? "You haven't got that yet." : "That can't go on a button.";
        mMessageTime = mNow;
    }
    // Draw what the game has now.
    const PlayerState fresh = ReadPlayer(memory);
    if (fresh.Valid) player = fresh;
}

void PauseMenu::Activate(int index, PlayerState& player) {
    (void)player;
    if (mPage != PausePage::Save) return;
    if (index < kSaveSlots) {
        if (mSlots[size_t(index)].Exists) {
            mConfirm = {Confirm::What::Overwrite, index, false, mNow};
            Play(MenuSound::Decide);
        } else {
            mConfirm = {Confirm::What::Overwrite, index, true, mNow};
            ConfirmYes();
        }
    } else if (index == kSaveSlots) {
        Play(MenuSound::Decide);
        Close(true);
        if (mHooks.OpenSettings) mHooks.OpenSettings();
    } else {
        // The game's own pause (Continue / Quit to the title), which makes
        // its own sounds.
        Close(true);
        mInjectStart = 6;
        mGamePause = true;
        mGamePauseSeen = false;
        mGamePauseTime = mNow;
    }
}

void PauseMenu::ConfirmYes() {
    const Confirm c = mConfirm;
    mConfirm = {};
    const int slot = c.Slot + 1;
    if (c.Kind == Confirm::What::Overwrite) {
        const std::string error = mHooks.SaveState ? mHooks.SaveState(slot) : "Saving isn't available.";
        Play(error.empty() ? MenuSound::DecideLong : MenuSound::NotAllowed);
        mMessage = error.empty() ? "Saved to slot " + std::to_string(slot) + "." : error;
        mMessageTime = mNow;
        RefreshSlots();
    } else if (c.Kind == Confirm::What::Load) {
        const std::string error = mHooks.LoadState ? mHooks.LoadState(slot) : "Loading isn't available.";
        Play(error.empty() ? MenuSound::DecideLong : MenuSound::NotAllowed);
        if (error.empty()) {
            Close(true);
            if (mHooks.Notify) mHooks.Notify("Loaded slot " + std::to_string(slot));
        } else {
            mMessage = error;
            mMessageTime = mNow;
        }
    }
}

bool PauseMenu::Update(const ActionSet& pressed, ActionSet& held, float stickX, float stickY, const UiState& ui,
                       bool enabled, PlayerState& player, Oot3dNativeGame::NativeA32Memory& memory, double now,
                       const PausePointer& pointer) {
    mNow = now;
    mClosedThisFrame = false;
    ++mFrame;
    if (mInjectStart > 0) --mInjectStart;
    auto edge = [&](Action a) { return pressed[size_t(a)]; };
    if (mGamePause) {
        // The game's own pause is up (from "Quit to title"): its buttons are
        // the game's until it closes.  It shows as a menu on the touch
        // screen; back in the field (or never seen at all) it's over.
        if (ui.Context != UiContext::Field) mGamePauseSeen = true;
        const bool over = (mGamePauseSeen && ui.Context == UiContext::Field) ||
                          (!mGamePauseSeen && now - mGamePauseTime > 1.0) || now - mGamePauseTime > 600;
        if (over && mInjectStart == 0) mGamePause = false;
        if (mInjectStart > 0) held.set(size_t(Action::Start));
        return false;
    }
    if (!mOpen) {
        if (!enabled || !player.Valid || ui.Context != UiContext::Field || ui.MessageOpen || !edge(Action::Start))
            return false;
        mOpen = true;
        mOpenTime = now;
        Play(MenuSound::PauseIn);
        mPage = PausePage::Items;
        mPageTime = -10;
        mCursorTime = -10;
        mMessage.clear();
        mConfirm = {};
        mHeldDir = -2;  // a direction held now doesn't move the cursor
        RefreshSlots();
        if (ClearXWithoutPouch(memory)) {
            // \ue002: the X button icon (the painter draws the player's).
            mMessage = "\xEE\x80\x82 was emptied: items go on it once you have the pouch.";
            mMessageTime = now;
        }
        const PlayerState fresh = ReadPlayer(memory);
        if (fresh.Valid) player = fresh;
        mDungeon = ReadDungeonState(memory);
        if (mMapWorld == 2 && !Dungeon()) mMapWorld = std::max(0, WorldOf(player.Course));
        // The weather vanes found (their event flags).
        mVaneFound.assign(mDungeonMaps ? mDungeonMaps->Vanes().size() : 0, false);
        for (size_t i = 0; i < mVaneFound.size(); ++i) {
            bool set = false;
            mVaneFound[i] = ReadEventFlag(memory, mDungeonMaps->Vanes()[i].Flag, &set) && set;
        }
        mChoosing = false;
        mTravel = nullptr;
    }
    // Leaving the field (a load, a cutscene) closes it.
    if (!enabled) {
        Close(true);
        return false;
    }

    // The direction: pad, keys, or the stick (pressed past 0.5, let go
    // under 0.35); on the frame it's pressed, then repeating.
    const float sx = stickX, sy = stickY;
    if (mStickDir >= 0) {
        const float along = mStickDir == 0 ? -sy : mStickDir == 1 ? sy : mStickDir == 2 ? -sx : sx;
        if (along < 0.35f) mStickDir = -1;
    }
    if (mStickDir < 0) {
        if (sy < -0.5f && std::fabs(sy) >= std::fabs(sx)) mStickDir = 0;
        else if (sy > 0.5f && std::fabs(sy) >= std::fabs(sx)) mStickDir = 1;
        else if (sx < -0.5f) mStickDir = 2;
        else if (sx > 0.5f) mStickDir = 3;
    }
    int dir = mStickDir;
    if (held[size_t(Action::DUp)] || held[size_t(Action::PadUp)]) dir = 0;
    else if (held[size_t(Action::DDown)] || held[size_t(Action::PadDown)]) dir = 1;
    else if (held[size_t(Action::DLeft)] || held[size_t(Action::PadLeft)]) dir = 2;
    else if (held[size_t(Action::DRight)] || held[size_t(Action::PadRight)]) dir = 3;
    int move = -1;
    if (mHeldDir == -2) {
        mHeldDir = dir;  // the menu just opened: wait for it to be let go
        mRepeatAt = 1e300;
    } else if (dir != mHeldDir) {
        mHeldDir = dir;
        move = dir;
        mRepeatAt = now + kFirstRepeat;
    } else if (dir >= 0 && now >= mRepeatAt) {
        move = dir;
        mRepeatAt = now + kRepeat;
    }

    // The mouse, in design units.
    const float u = std::min(mViewH / 1080.0f, mViewW / 1920.0f);
    const float mx = (pointer.X - (mViewW - 1920 * u) / 2) / u, my = (pointer.Y - (mViewH - 1080 * u) / 2) / u;
    const Hit* hover = nullptr;
    if (pointer.Present)
        for (const auto& h : mHits)
            if (h.Area.Contains(mx, my)) hover = &h;
    bool clickA = false, flyNow = false;
    ActionSet clickedAction;
    if (pointer.Clicked && mConfirm.Kind != Confirm::What::None && (!hover || (hover->Kind != 3 && hover->Kind != 4))) {
        mConfirm = {};  // a click beside the question: no
        Play(MenuSound::Cancel);
        hover = nullptr;
    } else if (hover && pointer.Clicked) {
        switch (hover->Kind) {
        case 1: SetPage(PausePage(hover->Value), player); break;
        case 2:
            // Picks it; on the Saves page also chooses it (the items are
            // put on X / Y with the prompts' buttons).
            MoveCursorTo(hover->Value, player);
            if (mPage == PausePage::Save) clickA = true;
            break;
        case 3: clickedAction.set(size_t(hover->Value)); break;
        case 4:
            mConfirm.Yes = hover->Value != 0;
            clickA = true;
            break;
        case 5:
            if (mPage == PausePage::Map && mMapWorld == 2 && hover->Value != mFloor) {
                ShowFloor(hover->Value);
                Play(MenuSound::Cursor);
            }
            break;
        case 6:
            // A weather vane: chooses it; the one chosen, again, flies there.
            if (mChoosing && mVane == hover->Value) flyNow = true;
            else ChooseVane(hover->Value, player);
            break;
        default: break;
        }
    } else if (hover && pointer.Moved && hover->Kind == 2 && mConfirm.Kind == Confirm::What::None) {
        MoveCursorTo(hover->Value, player);
    } else if (hover && pointer.Moved && hover->Kind == 4) {
        mConfirm.Yes = hover->Value != 0;
    } else if (hover && pointer.Moved && hover->Kind == 6 && mChoosing && mVane != hover->Value) {
        mVane = hover->Value;
        mVaneTime = now;
        Play(MenuSound::Cursor);
    }
    auto act = [&](Action a) { return edge(a) || clickedAction[size_t(a)]; };

    if (mConfirm.Kind != Confirm::What::None) {
        // A question: No / Yes, No first.
        if (move == 2 || move == 3) {
            mConfirm.Yes = !mConfirm.Yes;
            Play(MenuSound::Cursor);
        }
        if (act(Action::A) || clickA) {
            if (mConfirm.Yes) {
                ConfirmYes();
            } else {
                mConfirm = {};
                Play(MenuSound::Cancel);
            }
        } else if (act(Action::B) || act(Action::Start)) {
            mConfirm = {};
            Play(MenuSound::Cancel);
        }
    } else if (mPage == PausePage::Map && mChoosing && act(Action::B)) {
        mChoosing = false;
        Play(MenuSound::Cancel);
    } else if ((act(Action::Start) && now > mOpenTime) || act(Action::B)) {
        Close();
    } else if (act(Action::L)) {
        SetPage(PausePage((int(mPage) + kPausePageCount - 1) % kPausePageCount), player);
    } else if (act(Action::R)) {
        SetPage(PausePage((int(mPage) + 1) % kPausePageCount), player);
    } else if (mPage == PausePage::Map && mMapWorld == 2 && Dungeon()) {
        // A dungeon: up and down go through its floors; Y shows the world
        // outside, A Link's floor.
        // Only the floors the game's own list shows.
        const std::vector<int> listed = ListedFloors();
        const bool up = move == 0 || act(Action::DUp), down = move == 1 || act(Action::DDown);
        int next = -1;
        if (up)
            for (auto it = listed.rbegin(); it != listed.rend(); ++it)
                if (*it < mFloor) {
                    next = *it;
                    break;
                }
        if (down)
            for (int i : listed)
                if (i > mFloor) {
                    next = i;
                    break;
                }
        if (next >= 0) {
            ShowFloor(next);
            Play(MenuSound::Cursor);
        }
        if (act(Action::Y)) {
            mMapWorld = std::max(0, WorldOf(mDungeon.Course));
            CenterMapOnLink(player);
            Play(MenuSound::WorldChange);
        } else if (act(Action::A)) {
            Play(MenuSound::Decide);
            ShowFloor(LinkFloorIndex(*Dungeon(), mDungeon));
        } else if (act(Action::Bell)) {
            ChooseVane(-1, player);  // says why not
        }
    } else if (mPage == PausePage::Map && mChoosing && mVane >= 0) {
        // Choosing where Irene flies: the pad or the stick goes to the
        // nearest vane that way, A flies there (B goes back, above).
        const auto& vanes = mDungeonMaps->Vanes();
        if (move >= 0) {
            static constexpr float kDir[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
            const WeatherVane& from = vanes[size_t(mVane)];
            int best = -1;
            float bestScore = 1e30f;
            for (int i : FoundVanes(mMapWorld)) {
                const float dx = vanes[size_t(i)].X - from.X, dz = vanes[size_t(i)].Z - from.Z;
                const float along = dx * kDir[move][0] + dz * kDir[move][1];
                const float across = std::fabs(dx * kDir[move][1] - dz * kDir[move][0]);
                // Within 60 degrees of the direction; straight ahead first.
                if (i == mVane || along <= 0 || across > along * 1.7f) continue;
                const float score = along + 2 * across;
                if (score < bestScore) bestScore = score, best = i;
            }
            if (best >= 0) {
                mVane = best;
                mVaneTime = now;
                Play(MenuSound::Cursor);
            } else {
                Play(MenuSound::NotAllowed);
            }
        }
        const float zoomBefore = mMapZoomTarget;
        if (act(Action::X)) mMapZoomTarget = mMapZoomTarget >= kZoomMax - 0.01f ? kZoomMin : mMapZoomTarget * 1.5f;
        if (act(Action::ZR) || pointer.Wheel > 0) mMapZoomTarget = std::min(kZoomMax, mMapZoomTarget * 1.5f);
        if (act(Action::ZL) || pointer.Wheel < 0) mMapZoomTarget = std::max(kZoomMin, mMapZoomTarget / 1.5f);
        if (mMapZoomTarget > zoomBefore) Play(MenuSound::ZoomIn);
        if (mMapZoomTarget < zoomBefore) Play(MenuSound::ZoomOut);
        // The view follows the chosen vane.
        const float k = 1 - std::exp(-float(std::clamp(now - mPrevNow, 0.0, 0.1)) * 10);
        mMapX += (MapPixel(vanes[size_t(mVane)].X) - mMapX) * k;
        mMapY += (MapPixel(vanes[size_t(mVane)].Z) - mMapY) * k;
        if (act(Action::A) || flyNow) {
            // Irene takes it from here: the menu closes, and the bell is
            // rung on the game's own screens (the caller, TakeTravel).
            mTravel = &vanes[size_t(mVane)];
            mChoosing = false;
            Play(MenuSound::Decide);
            Close(true);
        }
    } else if (mPage == PausePage::Map) {
        if (act(Action::Y)) {
            mMapWorld = mMapWorld == 0 ? 1 : 0;
            CenterMapOnLink(player);
            Play(MenuSound::WorldChange);
        }
        if (act(Action::Bell)) ChooseVane(-1, player);
        const float zoomBefore = mMapZoomTarget;
        // X steps through the zooms (back to the whole map after the
        // closest); ZR / ZL and the mouse wheel go in and out.
        if (act(Action::X)) mMapZoomTarget = mMapZoomTarget >= kZoomMax - 0.01f ? kZoomMin : mMapZoomTarget * 1.5f;
        if (act(Action::ZR) || pointer.Wheel > 0) mMapZoomTarget = std::min(kZoomMax, mMapZoomTarget * 1.5f);
        if (act(Action::ZL) || pointer.Wheel < 0) mMapZoomTarget = std::max(kZoomMin, mMapZoomTarget / 1.5f);
        if (mMapZoomTarget > zoomBefore) Play(MenuSound::ZoomIn);
        if (mMapZoomTarget < zoomBefore) Play(MenuSound::ZoomOut);
        if (act(Action::A)) {
            Play(MenuSound::Decide);
            if (const DungeonMapArt* art = Dungeon()) {
                // Back to the dungeon, on Link's floor.
                mMapWorld = 2;
                mFloor = mFloorFrom = LinkFloorIndex(*art, mDungeon);
                mFloorTime = -10;
            } else {
                const int world = WorldOf(player.Course);
                if (world >= 0) mMapWorld = world;
                CenterMapOnLink(player);
            }
        }
        // Pan with the stick or the pad (map pixels a second, at this zoom).
        float px = std::fabs(sx) > 0.2f ? sx : 0, py = std::fabs(sy) > 0.2f ? sy : 0;
        if (dir == 0) py = -1;
        if (dir == 1) py = 1;
        if (dir == 2) px = -1;
        if (dir == 3) px = 1;
        const float dt = float(std::clamp(now - mPrevNow, 0.0, 0.1));
        const float speed = 260 / mMapZoom;
        mMapX += px * speed * dt;
        mMapY += py * speed * dt;
    } else {
        int& cursor = mCursor[size_t(mPage)];
        if (move >= 0) MoveCursorTo(Neighbour(cursor, move), player);
        if (mPage == PausePage::Items) {
            const Item item = ItemOrder()[size_t(cursor)];
            if (act(Action::X)) Equip(item, true, player, memory);
            if (act(Action::Y) || act(Action::A) || clickA) Equip(item, false, player, memory);
        } else if (mPage == PausePage::Save) {
            if (act(Action::A) || clickA) Activate(cursor, player);
            else if (act(Action::X) && cursor < kSaveSlots) {
                if (mSlots[size_t(cursor)].Exists) {
                    mConfirm = {Confirm::What::Load, cursor, false, mNow};
                    Play(MenuSound::Decide);
                } else {
                    mMessage = "Nothing saved in slot " + std::to_string(cursor + 1) + " yet.", mMessageTime = now;
                    Play(MenuSound::NotAllowed);
                }
            }
        }
    }
    // The map's zoom eases; the view stays on the map.
    mMapZoom += (mMapZoomTarget - mMapZoom) * (1 - std::exp(-float(std::clamp(now - mPrevNow, 0.0, 0.1)) * 16));
    if (std::fabs(mMapZoom - mMapZoomTarget) < 0.002f) mMapZoom = mMapZoomTarget;
    {
        const float scale = kMapFit * mMapZoom / kMapPixels;
        const float hw = kMapView.W / 2 / scale, hh = kMapView.H / 2 / scale;
        mMapX = hw * 2 >= kMapPixels ? kMapPixels / 2 : std::clamp(mMapX, hw, kMapPixels - hw);
        mMapY = hh * 2 >= kMapPixels ? kMapPixels / 2 : std::clamp(mMapY, hh, kMapPixels - hh);
    }
    if (!mMessage.empty() && now - mMessageTime > kMessageShown) mMessage.clear();
    mPrevNow = now;

    // The game sees none of the buttons while it's open.
    for (Action a : {Action::A, Action::B, Action::X, Action::Y, Action::L, Action::R, Action::ZL, Action::ZR,
                     Action::Bell, Action::Start, Action::Select, Action::DUp, Action::DDown, Action::DLeft, Action::DRight,
                     Action::PadUp, Action::PadDown, Action::PadLeft, Action::PadRight})
        held.reset(size_t(a));
    if (mInjectStart > 0) held.set(size_t(Action::Start));
    return mOpen;
}

// ---- Drawing ----------------------------------------------------------------

ButtonGlyph PauseMenu::GlyphFor(Action a) const {
    if (mHooks.Glyph) return mHooks.Glyph(a);
    switch (a) {
    case Action::A: return {ButtonGlyph::Shape::Round, "A"};
    case Action::B: return {ButtonGlyph::Shape::Round, "B"};
    case Action::X: return {ButtonGlyph::Shape::Round, "X"};
    case Action::Y: return {ButtonGlyph::Shape::Round, "Y"};
    case Action::L: return {ButtonGlyph::Shape::Pill, "L"};
    case Action::R: return {ButtonGlyph::Shape::Pill, "R"};
    case Action::ZL: return {ButtonGlyph::Shape::Pill, "ZL"};
    case Action::ZR: return {ButtonGlyph::Shape::Pill, "ZR"};
    default: return {ButtonGlyph::Shape::Key, "?"};
    }
}


void PauseMenu::Draw(UiPainter& p, float W, float H, const PlayerState& player) const {
    if (!mOpen) return;
    // Drawn once a frame; the layout is built more than once.
    if (mDrawnFrame == mFrame && mDrawnW == W && mDrawnH == H) {
        p.AddQuads(mDrawn);
        return;
    }
    const size_t start = p.QuadCount();
    mHits.clear();
    mViewW = W, mViewH = H;
    // Design units: a 1920x1080 screen, centred (wider windows keep the
    // 16:9 middle).
    const float u = std::min(H / 1080.0f, W / 1920.0f);
    mView = {u, (W - 1920 * u) / 2, (H - 1080 * u) / 2};
    const View& v = mView;
    p.SetButtonGlyphs([this](int b) {
        static const Action kButtons[] = {Action::A, Action::B, Action::X, Action::Y, Action::L, Action::R};
        return GlyphFor(kButtons[std::clamp(b, 0, 5)]);
    });
    const float fade = EaseOut((mNow - mOpenTime) / kOpenFade);
    p.SetOpacity(fade);
    p.Rect(0, 0, W, H, kBackdrop);

    // The tabs: the lit plate behind the page's name, its gold underline
    // sliding over from the last page.
    for (int i = 0; i < kPausePageCount; ++i) {
        const bool on = int(mPage) == i;
        const float cx = 960 + (i - 1.5f) * 300;
        if (on) Plate(p, v.X(cx - 130), v.Y(48), v.S(260), v.S(62), true);
        p.Text("title", Word(mText, kPageLabels[i], kPageNames[i]), v.X(cx), v.Y(52), v.S(42), on ? kGold : kDim,
               UiPainter::Align::Center);
        mHits.push_back({{cx - 140, 40, 280, 80}, 1, i});
    }
    {
        const float t = EaseOut((mNow - mPageTime) / kPageSlide);
        const float from = 960 + (mPageFrom - 1.5f) * 300, to = 960 + (int(mPage) - 1.5f) * 300;
        const float cx = from + (to - from) * t;
        p.Rect(v.X(cx - 70), v.Y(118), v.S(140), v.S(5), kGold, v.S(2.5f));
    }
    // The page buttons at the ends.
    {
        const ButtonGlyph l = GlyphFor(Action::L), r = GlyphFor(Action::R);
        const float lw = p.GlyphWidth(l, v.S(50)), rw = p.GlyphWidth(r, v.S(50));
        p.Glyph(l, v.X(960 - 650) - lw, v.Y(54), v.S(50));
        p.Glyph(r, v.X(960 + 650), v.Y(54), v.S(50));
        mHits.push_back({{960 - 650 - lw / u, 40, lw / u, 80}, 3, int(Action::L)});
        mHits.push_back({{960 + 650, 40, rw / u, 80}, 3, int(Action::R)});
    }

    // The page, sliding in from the side it came from.
    const float slide = EaseOut((mNow - mPageTime) / kPageSlide);
    const float dirSign = int(mPage) >= mPageFrom ? 1.0f : -1.0f;
    mView.Ox += (1 - slide) * 60 * u * dirSign;
    p.SetOpacity(fade * (0.25f + 0.75f * slide));
    switch (mPage) {
    case PausePage::Items: DrawItems(p, player); break;
    case PausePage::Collection: DrawCollection(p, player); break;
    case PausePage::Map: DrawMap(p, player); break;
    case PausePage::Save: DrawSaves(p); break;
    }
    mView.Ox -= (1 - slide) * 60 * u * dirSign;
    p.SetOpacity(fade);

    // The cursor's brackets: gliding to the element, breathing there.
    if (CursorCount() > 0 && mConfirm.Kind == Confirm::What::None) {
        const Box to = CursorBox(mCursor[size_t(mPage)]);
        const float t = mCursorTime < 0 ? 1.0f : EaseOut((mNow - mCursorTime) / kCursorGlide);
        Box b{mCursorFrom.X + (to.X - mCursorFrom.X) * t, mCursorFrom.Y + (to.Y - mCursorFrom.Y) * t,
              mCursorFrom.W + (to.W - mCursorFrom.W) * t, mCursorFrom.H + (to.H - mCursorFrom.H) * t};
        const float breathe = 3 * std::sin(float(mNow) * 5.2f);
        b = {b.X - breathe, b.Y - breathe, b.W + 2 * breathe, b.H + 2 * breathe};
        Brackets(p, v.X(b.X), v.Y(b.Y), v.S(b.W), v.S(b.H), v.S(34));
    }
    if (!mMessage.empty() && mConfirm.Kind == Confirm::What::None)
        p.Text("text", mMessage, v.X(960), v.Y(920), v.S(34), kGold, UiPainter::Align::Center);
    DrawPrompts(p, player);
    if (mConfirm.Kind != Confirm::What::None) DrawConfirm(p);
    p.SetOpacity(1);
    mDrawn = p.QuadsSince(start);
    mDrawnFrame = mFrame, mDrawnW = W, mDrawnH = H;
}

void PauseMenu::DrawPrompts(UiPainter& p, const PlayerState& player) const {
    const View& v = mView;
    struct Prompt {
        std::vector<Action> Buttons;
        std::string Label;
    };
    std::vector<Prompt> prompts;
    bool close = true;  // B closes the menu (not while choosing a vane)
    if (mConfirm.Kind != Confirm::What::None) {
        prompts.push_back({{Action::A}, "Choose"});
        prompts.push_back({{Action::B}, "Cancel"});
    } else {
        switch (mPage) {
        case PausePage::Items:
            if (player.HasX()) prompts.push_back({{Action::X, Action::Y}, "Equip"});
            else prompts.push_back({{Action::Y}, "Equip"});
            break;
        case PausePage::Map:
            if (mChoosing) {
                prompts.push_back({{Action::A}, "Fly"});
                prompts.push_back({{Action::B}, "Back"});
                close = false;
                break;
            }
            if (mMapWorld == 2 && Dungeon()) {
                if (ListedFloors().size() > 1) prompts.push_back({{Action::DUp, Action::DDown}, "Floor"});
                prompts.push_back({{Action::Y}, WorldOf(mDungeon.Course) == 1 ? "Lorule" : "Hyrule"});
            } else {
                prompts.push_back({{Action::Y}, mMapWorld == 0 ? "Lorule" : "Hyrule"});
                prompts.push_back({{Action::X}, "Zoom"});
                if (player.HasBell() && mBellUsable && WorldOf(player.Course) == mMapWorld &&
                    !FoundVanes(mMapWorld).empty())
                    prompts.push_back({{Action::Bell}, "Fly"});
            }
            prompts.push_back({{Action::A}, "Find Link"});
            break;
        case PausePage::Save: {
            const int c = mCursor[size_t(PausePage::Save)];
            if (c < kSaveSlots) {
                prompts.push_back({{Action::A}, "Save"});
                if (mSlots[size_t(c)].Exists) prompts.push_back({{Action::X}, "Load"});
            } else {
                prompts.push_back({{Action::A}, "Choose"});
            }
            break;
        }
        default: break;
        }
        if (close) prompts.push_back({{Action::B}, "Close"});
    }
    // Right to left from the right edge.
    const float size = 46, gap = 10, between = 40;
    float x = 1840;
    for (auto it = prompts.rbegin(); it != prompts.rend(); ++it) {
        const float tw = p.TextWidth("text", it->Label, v.S(34)) / v.U;
        x -= tw;
        p.Text("text", it->Label, v.X(x), v.Y(994), v.S(34), kCream);
        x -= gap;
        for (auto b = it->Buttons.rbegin(); b != it->Buttons.rend(); ++b) {
            const ButtonGlyph g = GlyphFor(*b);
            if (g.Label == "-") continue;  // not bound on this device
            const float gw = p.GlyphWidth(g, v.S(size)) / v.U;
            x -= gw;
            p.Glyph(g, v.X(x), v.Y(990), v.S(size));
            mHits.push_back({{x, 980, gw + (b == it->Buttons.rbegin() ? tw + gap : 0), 70}, 3, int(*b)});
            x -= 6;
        }
        x -= between;
    }
}

void PauseMenu::DrawCard(UiPainter& p, const Box& box, const Card& card) const {
    const View& v = mView;
    Window(p, v.X(box.X), v.Y(box.Y), v.S(box.W), v.S(box.H), v.U, kParchment);
    const float cx = box.X + box.W / 2;
    if (!card.Icon) {
        Socket(p, v.X(cx), v.Y(box.Y + box.H / 2 - 40), v.S(170), v.U, false);
        p.Text("title", "?", v.X(cx), v.Y(box.Y + box.H / 2 - 85), v.S(80), kInkSoft, UiPainter::Align::Center);
        return;
    }
    // The picture in a socket, the name, a flourish, the description: as a
    // block, measured first and centred in the card above its footer line.
    const float textW = box.W - 90, nameSize = 50, bodySize = 36;
    const float footerTop = box.Y + box.H - (card.Footer.empty() ? 40 : 110);
    const float nameH = card.Name.empty() ? 0 : p.TextHeight("heading", card.Name, v.S(nameSize), v.S(textW)) / v.U;
    const float fixed = 190 + nameH + 52;
    std::u16string body = card.Body;
    const float room = footerTop - (box.Y + 40) - fixed;
    float bodyH = body.empty() ? 0 : p.TextHeight("body", body, v.S(bodySize), v.S(textW)) / v.U;
    while (!body.empty() && bodyH > room + 1) {
        // Too long for the card: shortened at a word (in Japanese and
        // Korean, at a letter), with an ellipsis.
        size_t cut = body.find_last_of(u' ', body.size() > 2 ? body.size() - 2 : 0);
        if (cut == std::u16string::npos || cut == 0) cut = body.size() > 2 ? body.size() - 2 : 0;
        body = cut == 0 ? std::u16string() : body.substr(0, cut) + u"\u2026";
        bodyH = body.empty() ? 0 : p.TextHeight("body", body, v.S(bodySize), v.S(textW)) / v.U;
    }
    float y = box.Y + 40 + std::max(0.0f, (footerTop - (box.Y + 40) - fixed - bodyH) / 2);
    Socket(p, v.X(cx), v.Y(y + 85), v.S(170), v.U, true);
    p.SpriteFit(card.Icon, v.X(cx - 60), v.Y(y + 25), v.S(120), v.S(120), 1.0f, v.S(3));
    y += 190;
    if (nameH > 0)
        p.Text("heading", card.Name, v.X(cx), v.Y(y), v.S(nameSize), kInk, UiPainter::Align::Center, v.S(textW));
    y += nameH + 14;
    p.Rect(v.X(cx - 150), v.Y(y), v.S(300), v.S(3), 0xFF3C8DB8, v.S(1.5f));
    p.Rect(v.X(cx - 8), v.Y(y - 6), v.S(16), v.S(16), 0xFF3C8DB8, v.S(8));
    y += 38;
    if (!body.empty())
        p.Text("body", body, v.X(box.X + 45), v.Y(y), v.S(bodySize), kInkSoft, UiPainter::Align::Left, v.S(textW));
    if (!card.Footer.empty()) {
        p.Rect(v.X(box.X + 60), v.Y(footerTop + 6), v.S(box.W - 120), v.S(2), 0x603C8DB8);
        p.Text("heading", card.Footer, v.X(cx), v.Y(box.Y + box.H - 92), v.S(40), kInk, UiPainter::Align::Center);
    }
}

void PauseMenu::DrawItems(UiPainter& p, const PlayerState& player) const {
    const View& v = mView;
    const Box& pb = kItemsPanel;
    Window(p, v.X(pb.X), v.Y(pb.Y), v.S(pb.W), v.S(pb.H), v.U, kPanel);
    // The panel's header: the page's name, the rupees.
    p.Text("title", "Items", v.X(140), v.Y(172), v.S(46), kGold);
    if (player.RupeesValid || player.RupeesHeld > 0) {
        const std::string rupees = std::to_string(player.RupeesValid ? player.Rupees : player.RupeesHeld);
        const float tw = p.TextWidth("title", rupees, v.S(44)) / v.U;
        p.Text("title", rupees, v.X(1060) - v.S(tw), v.Y(174), v.S(44), kCream);
        p.SpriteFit("Rupee", v.X(1060 - tw - 46), v.Y(172), v.S(36), v.S(54), 1.0f, v.S(2));
    }
    // The grid: the game's item sockets.
    for (int i = 0; i < kColumns * kRows; ++i) {
        const Item item = ItemOrder()[size_t(i)];
        const uint8_t level = player.Levels[size_t(item)];
        const Box c = ItemCell(i);
        const float cx = c.X + c.W / 2, cy = c.Y + c.H / 2;
        const bool owned = level != kNotOwned;
        Socket(p, v.X(cx), v.Y(cy), v.S(kItemSocket), v.U, owned);
        if (owned)
            p.SpriteFit(ItemIcon(item, level, ContentsOf(player, item)), v.X(cx - 40), v.Y(cy - 42), v.S(80), v.S(80),
                        1.0f, v.S(2));
        mHits.push_back({c, 2, i});
    }
    // The equipped column: X above Y, each with the player's button.
    // Before the pouch the X socket is shown empty and its button dimmed:
    // nothing goes there yet.
    auto equipped = [&](const EquippedItem& e, Action button, float cy, bool flash, bool usable) {
        Socket(p, v.X(kEquipCx), v.Y(cy), v.S(kEquipSocket), v.U, usable && e.What != Item::None);
        if (!usable) {
            // Normally empty; if the game still holds an item there (the clear
            // couldn't be made), show it dimmed rather than hide it.
            if (e.What != Item::None)
                p.SpriteFit(ItemIcon(e.What, e.Level, e.Contents), v.X(kEquipCx - 48), v.Y(cy - 50), v.S(96), v.S(96),
                            0.35f, v.S(2));
            p.Glyph(GlyphFor(button), v.X(kEquipCx + 36), v.Y(cy - 84), v.S(48), 0.35f);
            return;
        }
        if (e.What != Item::None)
            p.SpriteFit(ItemIcon(e.What, e.Level, e.Contents), v.X(kEquipCx - 48), v.Y(cy - 50), v.S(96), v.S(96), 1.0f,
                        v.S(2));
        p.Glyph(GlyphFor(button), v.X(kEquipCx + 36), v.Y(cy - 84), v.S(48));
        if (e.What != Item::None) {
            const ItemText labels = TextFor(e.What, e.Level, e.Contents);
            p.Text("text", Message(mText, labels.Name, labels.PlainName), v.X(kEquipCx), v.Y(cy + 82), v.S(26), kCream,
                   UiPainter::Align::Center, v.S(190));
        }
        const float since = float(mNow - mFlashTime);
        if (flash && since < kFlash) {
            const float a = 1 - since / float(kFlash);
            const float grow = 10 + 30 * (1 - a);
            Brackets(p, v.X(kEquipCx - 75 - grow), v.Y(cy - 75 - grow), v.S(150 + 2 * grow), v.S(150 + 2 * grow),
                     v.S(30), a);
        }
    };
    equipped(player.X, Action::X, kEquipXcy, mFlashX, player.HasX());
    equipped(player.Y, Action::Y, kEquipYcy, !mFlashX, true);

    // The card.
    const Item item = ItemOrder()[size_t(mCursor[size_t(PausePage::Items)])];
    const uint8_t level = player.Levels[size_t(item)];
    const auto contents = ContentsOf(player, item);
    Card card;
    if (level != kNotOwned) {
        const ItemText labels = TextFor(item, level, contents);
        card.Icon = ItemIcon(item, level, contents);
        card.Name = Message(mText, labels.Name, labels.PlainName);
        card.Body = Reflow(Message(mText, labels.Description, labels.PlainDescription));
        // \ue002 / \ue003: the X / Y button icons (the painter draws the player's).
        if (player.HasX() && player.X.What == item) card.Footer = "Equipped \xEE\x80\x82";
        else if (player.Y.What == item) card.Footer = "Equipped \xEE\x80\x83";
        else card.Footer = player.HasX() ? "\xEE\x80\x82 \xEE\x80\x83  Equip" : "\xEE\x80\x83  Equip";
    }
    DrawCard(p, kCardBox, card);
}

void PauseMenu::DrawCollection(UiPainter& p, const PlayerState& player) const {
    const View& v = mView;
    const Box& pb = kItemsPanel;
    Window(p, v.X(pb.X), v.Y(pb.Y), v.S(pb.W), v.S(pb.H), v.U, kPanel);
    p.Text("title", "Equipment", v.X(150), v.Y(200), v.S(36), kGold);
    p.Text("title", "Pendants", v.X(645), v.Y(200), v.S(36), kGold);
    p.Text("title", "Accessories", v.X(150), v.Y(405), v.S(36), kGold);
    p.Text("title", "Treasures", v.X(150), v.Y(605), v.S(36), kGold);
    for (int i = 0; i < kCollectionCount; ++i) {
        const CollectionEntry e = CollectionAt(i, player);
        const auto& s = kCollectionSpots[i];
        Socket(p, v.X(s.Cx), v.Y(s.Cy), v.S(kCollectionSocket), v.U, e.Icon != nullptr);
        if (e.Icon) p.SpriteFit(e.Icon, v.X(s.Cx - 38), v.Y(s.Cy - 40), v.S(76), v.S(76), 1.0f, v.S(2));
        if (!e.Count.empty())
            p.Text("title", e.Count, v.X(s.Cx), v.Y(s.Cy + 70), v.S(32), kCream, UiPainter::Align::Center);
        mHits.push_back({{s.Cx - 65, s.Cy - 65, 130, 130}, 2, i});
    }
    const CollectionEntry e = CollectionAt(mCursor[size_t(PausePage::Collection)], player);
    Card card;
    if (e.Icon) {
        card.Icon = e.Icon;
        card.Name = Message(mText, e.Name);
        card.Body = Reflow(Message(mText, e.Description));
        card.Footer = e.Count;
    }
    DrawCard(p, kCardBox, card);
}

void PauseMenu::DrawMap(UiPainter& p, const PlayerState& player) const {
    if (mMapWorld == 2 && Dungeon()) {
        DrawDungeon(p, player);
        return;
    }
    const View& v = mView;
    const Box& pb = kMapPanel;
    Window(p, v.X(pb.X), v.Y(pb.Y), v.S(pb.W), v.S(pb.H), v.U, kPanel);
    const Box& view = kMapView;
    p.Rect(v.X(view.X), v.Y(view.Y), v.S(view.W), v.S(view.H), 0xFF06101A, v.S(10));
    // The visible part of the map picture.
    const float scale = kMapFit * mMapZoom / kMapPixels;  // design units a map pixel
    const float left = view.X + view.W / 2 - mMapX * scale, top = view.Y + view.H / 2 - mMapY * scale;
    const float size = kMapPixels * scale;
    const float x0 = std::max(view.X, left), y0 = std::max(view.Y, top);
    const float x1 = std::min(view.X + view.W, left + size), y1 = std::min(view.Y + view.H, top + size);
    if (x1 > x0 && y1 > y0)
        p.SpritePart(MapKey(mMapWorld), (x0 - left) / size, (y0 - top) / size, (x1 - left) / size, (y1 - top) / size,
                     v.X(x0), v.Y(y0), v.S(x1 - x0), v.S(y1 - y0));
    // The weather vanes found, as the bell's destination map draws them; the
    // one being chosen larger, in a gold ring, over the others.
    if (mDungeonMaps) {
        const auto& vanes = mDungeonMaps->Vanes();
        const char* icon = mMapWorld == 0 ? "WarpIconLNew_00" : "WarpIconDNew_00";
        const std::vector<int> found = FoundVanes(mMapWorld);
        for (int pass = 0; pass < 2; ++pass)
            for (int i : found) {
                const bool chosen = mChoosing && i == mVane;
                if (chosen != (pass == 1)) continue;
                const float vx = left + MapPixel(vanes[size_t(i)].X) * scale;
                const float vy = top + MapPixel(vanes[size_t(i)].Z) * scale;
                if (vx < view.X || vx > view.X + view.W || vy < view.Y || vy > view.Y + view.H) continue;
                const float grow = chosen ? std::min(1.0f, float(mNow - mVaneTime) * 8) : 0;
                const float s = 46 + 22 * grow + (chosen ? 3 * std::sin(float(mNow) * 6) : 0);
                if (chosen) {
                    p.Rect(v.X(vx - s * 0.62f), v.Y(vy - s * 0.62f), v.S(s * 1.24f), v.S(s * 1.24f), kGold,
                           v.S(s * 0.62f));
                    p.Rect(v.X(vx - s * 0.55f), v.Y(vy - s * 0.55f), v.S(s * 1.1f), v.S(s * 1.1f), 0xE0101820,
                           v.S(s * 0.55f));
                }
                p.SpriteFit(icon, v.X(vx - s / 2), v.Y(vy - s / 2), v.S(s), v.S(s), mChoosing && !chosen ? 0.7f : 1.0f);
                mHits.push_back({{vx - s / 2, vy - s / 2, s, s}, 6, i});
            }
    }
    // Link, where he is (on this world's overworld).
    const int linkCourse = mMapWorld == 0 ? kCourseFieldLight : kCourseFieldDark;
    const bool here = player.PositionValid && player.Course == linkCourse;
    if (here) {
        const float lx = left + MapPixel(player.PosX) * scale, ly = top + MapPixel(player.PosZ) * scale;
        if (lx > view.X && lx < view.X + view.W && ly > view.Y && ly < view.Y + view.H) {
            const int tunic = player.Level(Gear::Tunic);
            const char* icon = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
            const float pulse = 1 + 0.08f * std::sin(float(mNow) * 6);
            const float s = 52 * pulse;
            p.Rect(v.X(lx - s * 0.62f), v.Y(ly - s * 0.62f), v.S(s * 1.24f), v.S(s * 1.24f), 0x9A000000,
                   v.S(s * 0.62f));
            p.SpriteFit(icon, v.X(lx - s / 2), v.Y(ly - s / 2), v.S(s), v.S(s));
        }
    }
    // The side: the world, where Link is, how to look around.
    const float sx = 880;
    p.Text("title", mMapWorld == 0 ? "Hyrule" : "Lorule", v.X(sx), v.Y(195), v.S(64), kGold);
    float y = 290;
    const std::string place = CourseName(player.Course);
    if (mChoosing && mVane >= 0 && mDungeonMaps) {
        p.Text("text", "Irene flies Link to", v.X(sx), v.Y(y), v.S(30), kDim);
        y += 40;
        const std::u16string name = mText ? mText->Get(mDungeonMaps->Vanes()[size_t(mVane)].Name) : std::u16string();
        y += p.Text("title", name.empty() ? u"?" : std::u16string_view(name), v.X(sx), v.Y(y), v.S(48), kCream,
                    UiPainter::Align::Left, v.S(880)) /
                 v.U +
             20;
    } else if (!place.empty()) {
        p.Text("text", "Link is in", v.X(sx), v.Y(y), v.S(30), kDim);
        y += 40;
        y += p.Text("title", place, v.X(sx), v.Y(y), v.S(40), kCream, UiPainter::Align::Left, v.S(880)) / v.U + 20;
    }
    if (!here && WorldOf(player.Course) == mMapWorld && player.Course != linkCourse && !Dungeon()) {
        y += p.Text("body", "Maps of houses and caves are still to come.", v.X(sx), v.Y(y), v.S(30), kDim,
                    UiPainter::Align::Left, v.S(440)) /
                 v.U +
             20;
    }
    // The key: Link's head marks where he is.
    {
        const int tunic = player.Level(Gear::Tunic);
        const char* icon = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
        p.SpriteFit(icon, v.X(sx), v.Y(700), v.S(44), v.S(44));
        p.Text("text", here ? "Link" : "Link (not on this map)", v.X(sx + 60), v.Y(704), v.S(30), kCream);
    }
    if (!FoundVanes(mMapWorld).empty()) {
        p.SpriteFit(mMapWorld == 0 ? "WarpIconLNew_00" : "WarpIconDNew_00", v.X(sx), v.Y(756), v.S(44), v.S(44));
        p.Text("text", "Weather vane found", v.X(sx + 60), v.Y(760), v.S(30), kCream);
    }
    const int zoomPercent = int(std::lround(mMapZoomTarget * 100));
    p.Text("text", "Zoom " + std::to_string(zoomPercent) + "%", v.X(sx), v.Y(820), v.S(30), kDim);
}

void PauseMenu::DrawDungeon(UiPainter& p, const PlayerState& player) const {
    const View& v = mView;
    const DungeonMapArt& art = *Dungeon();
    Window(p, v.X(kMapPanel.X), v.Y(kMapPanel.Y), v.S(kMapPanel.W), v.S(kMapPanel.H), v.U, kPanel);
    // The touch screen's panel as the game draws it, larger: the recessed
    // part of its stone base (DungeonMapBase_00, texels 70..251 x 79..251),
    // and the map on it as the game places it (Gm_MainSystemDungeonMapB:
    // the picture's centre on the base's texel 160, 160, 0.9375 of a base
    // texel a map texel).
    constexpr float kBaseX0 = 70, kBaseY0 = 79, kBaseX1 = 251, kBaseY1 = 251, kBaseCentre = 160, kMapOnBase = 0.9375f;
    const float bs = kMapView.H / (kBaseY1 - kBaseY0);  // design units a base texel
    const Box view{kMapView.X, kMapView.Y, (kBaseX1 - kBaseX0) * bs, kMapView.H};
    p.Rect(v.X(view.X), v.Y(view.Y), v.S(view.W), v.S(view.H), 0xFF06101A, v.S(10));
    p.SpritePart("DungeonMapBase_00", kBaseX0 / 256, kBaseY0 / 256, kBaseX1 / 256, kBaseY1 / 256, v.X(view.X),
                 v.Y(view.Y), v.S(view.W), v.S(view.H));
    const float scale = bs * kMapOnBase;  // design units a map texel
    const float left = view.X + (kBaseCentre - kBaseX0) * bs - art.Size / 2.0f * scale;
    const float top = view.Y + (kBaseCentre - kBaseY0) * bs - art.Size / 2.0f * scale;
    // A floor: its picture, the rooms not seen covered as the game covers
    // them, the game's marks (stairs, chests, doors...), and Link where he is.  Every piece is
    // placed from one origin snapped to the pixel, so the covers meet the
    // floor's own edges exactly.
    auto drawFloor = [&](int index, float rise) {
        if (index < 0 || index >= int(art.Floors.size())) return;
        const DungeonPiece& f = art.Floors[size_t(index)];
        const float ox = std::round(v.X(left)), oy = std::round(v.Y(top + rise * view.H * 0.03f));
        auto at = [&](const DungeonPiece& piece, uint32_t tint) {
            const float x0 = ox + std::round(v.S(piece.X * scale)), x1 = ox + std::round(v.S((piece.X + piece.W) * scale));
            const float y0 = oy + std::round(v.S(piece.Y * scale)), y1 = oy + std::round(v.S((piece.Y + piece.H) * scale));
            p.Sprite(piece.Key, x0, y0, x1 - x0, y1 - y0, tint);
        };
        at(f, 0xFFFFFFFF);
        for (const auto& r : art.Rooms)
            if (r.Floor == f.Floor && !mDungeon.RoomShown(r.Floor, r.Room)) at(r, kUnseenRoom);
        const float mark = std::clamp(17 * scale, 30.0f, 60.0f);
        for (const auto& icon : art.Icons) {
            if (icon.Floor != f.Floor || !mDungeon.IconShown(icon)) continue;
            const auto [tx, tz] = art.TexelOf(icon.X, icon.Z, icon.ShiftX, icon.ShiftY);
            const float m = mark * icon.Size();
            p.SpriteFit(icon.Art(), ox + v.S(tx * scale - m / 2), oy + v.S(tz * scale - m / 2), v.S(m), v.S(m));
        }
        if (player.PositionValid && f.Floor == mDungeon.LinkFloor) {
            const auto [tx, tz] = art.TexelOf(player.PosX, player.PosZ);
            const float lx = ox + v.S(tx * scale), ly = oy + v.S(tz * scale);
            const int tunic = player.Level(Gear::Tunic);
            const char* icon = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
            const float pulse = 1 + 0.08f * std::sin(float(mNow) * 6);
            const float sz = v.S(std::clamp(20 * scale, 44.0f, 76.0f) * pulse);
            p.Rect(lx - sz * 0.6f, ly - sz * 0.6f, sz * 1.2f, sz * 1.2f, 0x9A000000, sz * 0.6f);
            p.Sprite(icon, lx - sz / 2, ly - sz / 2, sz, sz);
        }
    };
    // Changing floors fades through the stone: the old floor goes under
    // the base, then the new one comes out of it (no room shows through its
    // cover on the way).
    const float t = mFloorTime < 0 ? 1.0f : float(std::clamp((mNow - mFloorTime) / kFloorFade, 0.0, 1.0));
    const float dir = mFloor > mFloorFrom ? 1.0f : -1.0f;  // a lower floor comes up from below
    const bool first = t < 0.5f;
    drawFloor(first ? mFloorFrom : mFloor, first ? -dir * t : dir * (1 - t));
    const float veil = first ? 2 * t : 2 * (1 - t);
    if (veil > 0.001f)
        p.SpritePart("DungeonMapBase_00", kBaseX0 / 256, kBaseY0 / 256, kBaseX1 / 256, kBaseY1 / 256, v.X(view.X),
                     v.Y(view.Y), v.S(view.W), v.S(view.H), 0xFFFFFFFF, EaseOut(veil));

    // The side: the dungeon, its floors (Link's marked; two columns for a
    // tall tower), the keys Link holds here.
    const float sx = 880;
    float y = 195;
    const std::string name = CourseName(mDungeon.Course);
    y += p.Text("title", name.empty() ? "Dungeon" : name, v.X(sx), v.Y(y), v.S(56), kGold, UiPainter::Align::Left,
                v.S(880)) /
             v.U +
         24;
    const int tunic = player.Level(Gear::Tunic);
    const char* head = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
    const bool keys = player.SmallKeys > 0 || player.BossKey;
    const std::vector<int> listed = ListedFloors();
    const int count = int(listed.size()), columns = count > 8 ? 2 : 1, rows = (count + columns - 1) / columns;
    const float listBottom = kMapPanel.Y + kMapPanel.H - 40 - (keys ? 70 : 0);
    const float rowH = std::min(84.0f, (listBottom - y) / float(std::max(1, rows)));
    const float pillW = columns > 1 ? 180 : 220;
    for (int k = 0; k < count; ++k) {
        const int i = listed[size_t(k)];
        const DungeonPiece& f = art.Floors[size_t(i)];
        const bool shown = i == mFloor;
        const float h = rowH - std::min(12.0f, rowH * 0.15f);
        const float px = sx + float(k / rows) * (pillW + 70), py = y + float(k % rows) * rowH;
        p.Rect(v.X(px), v.Y(py), v.S(pillW), v.S(h), shown ? kGold : 0xFF1E1308, v.S(std::min(14.0f, h / 2)));
        p.Text("title", FloorName(f.Floor), v.X(px + pillW / 2), v.Y(py + h / 2 - h * 0.32f), v.S(h * 0.62f),
               shown ? kInk : kCream, UiPainter::Align::Center);
        const float hs = std::min(44.0f, h + 4);
        // The boss's floor: the game's skull on its button, on a dark round
        // backing as the touch screen draws it (white on the gold button
        // would hardly show).
        if (art.BossFloor != 0 && f.Floor == art.BossFloor) {
            const float ss = std::min(40.0f, h - 8), cx = px + 12 + ss / 2, cy = py + h / 2;
            const float rr = ss * 0.56f;
            p.Rect(v.X(cx - rr), v.Y(cy - rr), v.S(2 * rr), v.S(2 * rr), 0xFF5A2A10, v.S(rr));
            p.SpriteFit("MapIcon32Boss", v.X(cx - ss / 2), v.Y(cy - ss / 2), v.S(ss), v.S(ss));
        }
        if (f.Floor == mDungeon.LinkFloor)
            p.SpriteFit(head, v.X(px + pillW + 12), v.Y(py + (h - hs) / 2), v.S(hs), v.S(hs));
        mHits.push_back({{px, py, pillW, h}, 5, i});
    }
    y += float(rows) * rowH + 14;
    if (player.SmallKeys > 0) {
        p.SpriteFit("KeySmall_00", v.X(sx), v.Y(y), v.S(48), v.S(48));
        p.Text("title", "\xC3\x97" + std::to_string(player.SmallKeys), v.X(sx + 56), v.Y(y + 2), v.S(40), kCream);
    }
    if (player.BossKey)
        p.SpriteFit("KeyBoss_00", v.X(sx + (player.SmallKeys > 0 ? 150 : 0)), v.Y(y), v.S(48), v.S(48));
}

void PauseMenu::DrawSaves(UiPainter& p) const {
    const View& v = mView;
    p.Text("title", "Quick saves", v.X(420), v.Y(150), v.S(46), kGold);
    p.Text("body", "Separate from your game's file: save at a weather vane too.", v.X(1500), v.Y(164), v.S(28), kDim,
           UiPainter::Align::Right);
    for (int i = 0; i < kSaveSlots; ++i) {
        const Box b = SaveBox(i);
        const SlotInfo& s = mSlots[size_t(i)];
        Window(p, v.X(b.X), v.Y(b.Y), v.S(b.W), v.S(b.H), v.U, kParchment, s.Exists ? 1.0f : 0.6f);
        // The slot's number in the game's diamond.
        p.SpriteFit("FileNumberBase", v.X(b.X + 30), v.Y(b.Y + 25), v.S(100), v.S(100));
        p.Text("title", std::to_string(i + 1), v.X(b.X + 80), v.Y(b.Y + 46), v.S(46), kCream, UiPainter::Align::Center);
        if (!s.Exists) {
            p.Text("heading", "Empty", v.X(b.X + 170), v.Y(b.Y + 48), v.S(44), kInkSoft);
        } else {
            p.Text("heading", s.Place.empty() ? std::string("Quick save") : s.Place, v.X(b.X + 170), v.Y(b.Y + 26),
                   v.S(44), kInk);
            p.Text("body", s.When, v.X(b.X + 170), v.Y(b.Y + 86), v.S(32), kInkSoft);
            float rx = b.X + b.W - 50;
            if (s.Rupees >= 0) {
                const std::string r = std::to_string(s.Rupees);
                const float tw = p.TextWidth("heading", r, v.S(38)) / v.U;
                p.Text("heading", r, v.X(rx - tw), v.Y(b.Y + 82), v.S(38), kInk);
                p.SpriteFit("Rupee", v.X(rx - tw - 40), v.Y(b.Y + 82), v.S(30), v.S(44));
            }
            if (s.Hearts >= 0 && s.MaxHearts > 0) {
                const std::string h = std::to_string((s.Hearts + 3) / 4) + "/" + std::to_string(s.MaxHearts / 4);
                const float tw = p.TextWidth("heading", h, v.S(38)) / v.U;
                p.Text("heading", h, v.X(rx - tw), v.Y(b.Y + 26), v.S(38), kInk);
                p.SpriteFit("SRC_Heart_00", v.X(rx - tw - 46), v.Y(b.Y + 30), v.S(38), v.S(38));
            }
        }
        mHits.push_back({b, 2, i});
    }
    for (int i = kSaveSlots; i < kSaveElements; ++i) {
        const Box b = SaveBox(i);
        const bool on = mCursor[size_t(PausePage::Save)] == i;
        Plate(p, v.X(b.X), v.Y(b.Y), v.S(b.W), v.S(b.H), on);
        p.Text("title", i == kSaveSlots ? "Settings" : "Quit to title\u2026", v.X(b.X + b.W / 2), v.Y(b.Y + 14),
               v.S(42), on ? kGold : kCream, UiPainter::Align::Center);
        mHits.push_back({b, 2, i});
    }
}

void PauseMenu::DrawConfirm(UiPainter& p) const {
    const View& v = mView;
    p.Rect(0, 0, mViewW, mViewH, 0x90000000);
    const Box b{560, 360, 800, 330};
    Window(p, v.X(b.X), v.Y(b.Y), v.S(b.W), v.S(b.H), v.U, kParchment);
    const int slot = mConfirm.Slot + 1;
    const std::string question = mConfirm.Kind == Confirm::What::Load
                                     ? "Load slot " + std::to_string(slot) + "? Progress since then will be lost."
                                     : "Save over slot " + std::to_string(slot) + "?";
    p.Text("heading", question, v.X(960), v.Y(b.Y + 60), v.S(42), kInk, UiPainter::Align::Center, v.S(b.W - 120));
    for (int k = 0; k < 2; ++k) {
        const bool yes = k == 1;
        const Box c{yes ? 980.0f : 620.0f, b.Y + 200, 320, 80};
        const bool on = mConfirm.Yes == yes;
        Plate(p, v.X(c.X), v.Y(c.Y), v.S(c.W), v.S(c.H), on);
        p.Text("title",
               yes ? (mConfirm.Kind == Confirm::What::Load ? Utf16FromUtf8("Load")
                                                            : Word(mText, "cmn_TelephoneCall_00_select_00", "Save"))
                   : Word(mText, "Cancel", "Cancel"),
               v.X(c.X + c.W / 2),
               v.Y(c.Y + 12), v.S(42), on ? kGold : kDim, UiPainter::Align::Center);
        if (on) Brackets(p, v.X(c.X - 12), v.Y(c.Y - 12), v.S(c.W + 24), v.S(c.H + 24), v.S(30));
        mHits.push_back({c, 4, k});
    }
}

}  // namespace albw
