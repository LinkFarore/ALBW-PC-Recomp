// See albw_game_state.h.
#include "albw_game_state.h"

#include "albw_region.h"

#include "oot3d_native_a32_memory.h"

#include <cmath>
#include <cstring>

namespace albw {

namespace {

// PlayerObjectSingleton::sInstance (per region, RegionInfo::PlayerSingleton);
// the instance's +0x10 points at the player's data (its vtable
// RegionInfo::PlayerDataVtable, checked before anything is read):
constexpr uint32_t kPlayerData = 0x10;
constexpr uint32_t kHearts = 0x598;      // u8 (getHearts)
constexpr uint32_t kMaxHearts = 0x599;   // u8 (getMaxHearts)
constexpr uint32_t kSmallKeys = 0x430;   // u8 (getSmallKeys)
constexpr uint32_t kBossKey = 0x431;     // u8 (hasBossKey)
constexpr uint32_t kItemLevels = 0x434;  // u32 per Item (getItemLevel)
// The B, Y and X buttons: 12-byte records (the player data's address, the
// button's number, then the item, 0xFF for none); B holds the sword.
constexpr uint32_t kSlotY = 0x6A5, kSlotX = 0x6B1;
constexpr uint32_t kSlotInUse = 2;  // from the item: 1 with an item, 0 without
// What's in each bottle: u32 per bottle (BottleContents).
constexpr uint32_t kBottleContents = 0x4E8;
constexpr uint32_t kRupeesHeld = 0x4FC;     // u32
constexpr uint32_t kMonsterParts = 0x505;   // u8 tails, guts, horns
constexpr uint32_t kMaiamaiReturned = 0x508, kMaiamaiOnHand = 0x509;  // u8 (getMaiamaiCountTurnedIn / OnHand)
constexpr uint32_t kHeartPieces = 0x59A;    // u8

constexpr uint32_t kSceneLowerUi = 0x80, kLowerUiRupees = 0x170;
// The player object's position (x, y, z floats).
constexpr uint32_t kPosition = 0xD8;
// RegionInfo::SceneInfo's object: the course (u8) and stage (u32) the
// player is in.
constexpr uint32_t kSceneCourse = 0x18, kSceneStage = 0x1C;

bool InLinearHeap(uint32_t address) { return address >= 0x14000000U && address < 0x18000000U; }

}  // namespace

bool ReadEventFlag(Oot3dNativeGame::NativeA32Memory& memory, int flag, bool* set) {
    // Found with the weather vanes: clearing a vane's bit takes it off the
    // bell's destination map, in the game itself.
    constexpr uint32_t kEventFlags = 0x48, kFlagBytes = 0x200;
    const auto& region = ActiveRegion();
    uint32_t file = 0;
    uint8_t byte = 0;
    if (flag < 0 || uint32_t(flag) / 8 >= kFlagBytes || !region.SaveData || !memory.Read32(region.SaveData, &file) ||
        !InLinearHeap(file) || !memory.Read8(file + kEventFlags + uint32_t(flag) / 8, &byte))
        return false;
    *set = ((byte >> (flag % 8)) & 1) != 0;
    return true;
}

PlayerState ReadPlayer(Oot3dNativeGame::NativeA32Memory& memory) {
    PlayerState s;
    const auto& region = ActiveRegion();
    uint32_t instance = 0, data = 0;
    if (!region.PlayerSingleton || !memory.Read32(region.PlayerSingleton, &instance) || !InLinearHeap(instance))
        return s;
    uint32_t vtable = 0;
    if (!memory.Read32(instance + kPlayerData, &data) || !InLinearHeap(data) || !memory.Read32(data, &vtable) ||
        vtable != region.PlayerDataVtable)
        return s;
    uint8_t b = 0;
    uint32_t b32 = 0, c32 = 0, d32 = 0;
    if (memory.Read8(data + kHearts, &b)) s.Hearts = b;
    if (memory.Read8(data + kMaxHearts, &b)) s.MaxHearts = b;
    if (memory.Read8(data + kSmallKeys, &b)) s.SmallKeys = b;
    if (memory.Read8(data + kBossKey, &b)) s.BossKey = b != 0;
    if (memory.Read8(data + kHeartPieces, &b)) s.HeartPieces = b & 3;
    if (memory.Read8(data + kMaiamaiReturned, &b)) s.MaiamaiReturned = b;
    if (memory.Read8(data + kMaiamaiOnHand, &b)) s.MaiamaiOnHand = b;
    for (uint32_t i = 0; i < 3; ++i)
        if (memory.Read8(data + kMonsterParts + i, &b)) s.MonsterParts[i] = b;
    if (uint32_t held = 0; memory.Read32(data + kRupeesHeld, &held) && held <= 9999) s.RupeesHeld = int(held);
    for (size_t i = 0; i < s.Levels.size(); ++i) {
        uint32_t level = 0;
        if (memory.Read32(data + kItemLevels + 4 * uint32_t(i), &level)) s.Levels[i] = uint8_t(level > 255 ? 0 : level);
    }
    s.SwordLevel = s.Levels[size_t(Item::Sword)];
    for (uint32_t b = 0; b < 5; ++b) {
        uint32_t contents = 0;
        if (memory.Read32(data + kBottleContents + 4 * b, &contents) && contents <= uint32_t(BottleContents::PremiumMilk))
            s.Bottles[b] = BottleContents(contents);
    }
    s.DataAddress = data;
    auto slot = [&](uint32_t at) {
        EquippedItem e;
        uint8_t item = 0xFF;
        if (memory.Read8(data + at, &item) && item < uint8_t(Item::Count)) {
            e.What = Item(item);
            e.Level = s.Levels[item];
            if (item >= uint8_t(Item::Bottle1)) e.Contents = s.Bottles[item - uint8_t(Item::Bottle1)];
        }
        return e;
    };
    s.X = slot(kSlotX);
    s.Y = slot(kSlotY);
    // Rupees: the count the touch screen shows (it counts up and down to
    // the real one), in the lower-screen UI object (albw_context.cpp).
    uint32_t scene = 0, ui = 0, uiVtable = 0, rupees = 0;
    if (region.SceneGlobal && memory.Read32(region.SceneGlobal, &scene) && InLinearHeap(scene) &&
        memory.Read32(scene + kSceneLowerUi, &ui) && InLinearHeap(ui) && memory.Read32(ui, &uiVtable) &&
        uiVtable == region.LowerUiVtable && memory.Read32(ui + kLowerUiRupees, &rupees) && rupees <= 9999) {
        s.Rupees = int(rupees);
        s.RupeesValid = true;
    }
    // Where Link is: the player object's position, and the place from the
    // scene info's course and stage (found 2026-12-18 by comparing states).
    if (memory.Read32(instance + kPosition, &b32) && memory.Read32(instance + kPosition + 4, &c32) &&
        memory.Read32(instance + kPosition + 8, &d32)) {
        std::memcpy(&s.PosX, &b32, 4), std::memcpy(&s.PosY, &c32, 4), std::memcpy(&s.PosZ, &d32, 4);
        s.PositionValid = std::isfinite(s.PosX) && std::isfinite(s.PosZ) && std::fabs(s.PosX) < 10000 &&
                          std::fabs(s.PosZ) < 10000;
    }
    uint32_t info = 0, stage = 0;
    uint8_t course = 0xFF;
    if (region.SceneInfo && memory.Read32(region.SceneInfo, &info) && InLinearHeap(info) &&
        memory.Read8(info + kSceneCourse, &course) && memory.Read32(info + kSceneStage, &stage) && course < 64 &&
        stage < 128) {
        s.Course = course;
        s.Stage = int(stage);
    }
    // Sanity: hearts within what any save holds (20 containers).
    s.Valid = s.MaxHearts > 0 && s.MaxHearts <= 80 && s.Hearts <= s.MaxHearts;
    return s;
}

EquipResult EquipItem(Oot3dNativeGame::NativeA32Memory& memory, Item item, bool onX) {
    // Read now, not from a copy: the other button may have changed since.
    const PlayerState player = ReadPlayer(memory);
    if (!player.Valid || !player.DataAddress) return EquipResult::Failed;
    if (item >= Item::Count || item == Item::Sword || item == Item::Shield || item == Item::Bell ||
        player.Levels[size_t(item)] == kNotOwned)
        return EquipResult::NotUsable;
    if (onX && !player.HasX()) return EquipResult::NeedsPouch;
    const uint32_t data = player.DataAddress;
    // Each record starts with the player data's address and the button's
    // number (1 Y, 2 X) before the item: check both before writing.
    auto recordOk = [&](uint32_t itemAt, uint8_t button) {
        uint32_t owner = 0;
        uint8_t number = 0xFF;
        return memory.Read32(data + itemAt - 5, &owner) && owner == data && memory.Read8(data + itemAt - 1, &number) &&
               number == button;
    };
    if (!recordOk(kSlotY, 1) || !recordOk(kSlotX, 2)) return EquipResult::Failed;
    const uint32_t mine = data + (onX ? kSlotX : kSlotY);
    const uint32_t other = data + (onX ? kSlotY : kSlotX);
    const Item was = onX ? player.X.What : player.Y.What;
    const Item otherHas = onX ? player.Y.What : player.X.What;
    if (was == item) return EquipResult::Already;
    auto set = [&](uint32_t at, Item what) {
        return memory.Write8(at, uint8_t(what)) && memory.Write8(at + kSlotInUse, what == Item::None ? 0 : 1);
    };
    bool ok = set(mine, item);
    if (otherHas == item) {
        // Swapped; before the pouch, X just empties (it can't hold anything).
        const bool swap = player.HasX();
        ok = set(other, swap ? was : Item::None) && ok;
        return ok ? (swap ? EquipResult::Swapped : EquipResult::Done) : EquipResult::Failed;
    }
    return ok ? EquipResult::Done : EquipResult::Failed;
}

bool ClearXWithoutPouch(Oot3dNativeGame::NativeA32Memory& memory) {
    const PlayerState player = ReadPlayer(memory);
    if (!player.Valid || !player.DataAddress || player.HasX() || player.X.What == Item::None) return false;
    const uint32_t data = player.DataAddress;
    uint32_t owner = 0;
    uint8_t number = 0xFF;
    if (!memory.Read32(data + kSlotX - 5, &owner) || owner != data || !memory.Read8(data + kSlotX - 1, &number) ||
        number != 2)
        return false;
    return memory.Write8(data + kSlotX, uint8_t(Item::None)) && memory.Write8(data + kSlotX + kSlotInUse, 0);
}

const char* ItemIcon(Item item, uint8_t level, BottleContents contents) {
    if (level == kNotOwned) return nullptr;
    // Rented, owned, nice.
    auto pick = [level](const char* rented, const char* owned, const char* nice) {
        return level == kRented ? rented : level >= kNice ? nice : owned;
    };
    switch (item) {
    case Item::Bombs: return pick("II_BombR32_00", "II_BombS32_00", "II_Bakudan32_01");
    case Item::Boomerang: return pick("II_BoomerangR32_00", "II_BoomerangA32_00", "II_Bumeran32_01");
    case Item::Bow: return pick("II_BowR32_00", "II_BowA32_00", "II_BowB32_00");
    case Item::BowOfLight: return "II_Yumi32_02";
    case Item::Hammer: return pick("II_HammerR32_00", "II_HammerA32_00", "II_Hanma32_01");
    case Item::SandRod: return pick("II_RodSandR32_00", "II_RodSandA32_00", "II_SandRod32_01");
    case Item::FireRod: return pick("II_FireRod32_r", "II_FireRod32_00", "II_FireRod32_01");
    case Item::IceRod: return pick("II_IceRod32_r", "II_IceRod32_00", "II_IceRod32_01");
    case Item::TornadoRod: return pick("II_TornadoR32_00", "II_TornadoA32_00", "II_TornadRod32_01");
    case Item::Hookshot: return pick("II_HookshotR32_00", "II_HookshotA32_00", "II_HookShot32_01");
    case Item::Lamp: return level >= kNice ? "II_Kantera32_01" : "II_Kantera32_00";
    case Item::Net: return level >= kNice ? "II_Mushiami32_01" : "II_Mushiami32_00";
    case Item::HintGlasses: return "II_Glass32_00";
    case Item::Bell: return "II_Warp32_01";
    case Item::ScootFruit: return "II_FruitEscape32_00";
    case Item::FoulFruit: return "II_FruitStop32_00";
    case Item::Bottle1: case Item::Bottle2: case Item::Bottle3: case Item::Bottle4: case Item::Bottle5:
        switch (contents) {
        case BottleContents::Empty: return "II_Bin32_00";
        case BottleContents::RedPotion: return "II_BinRed32_00";
        case BottleContents::BluePotion: return "II_BinBlue32_00";
        case BottleContents::PurplePotion: return "II_BinPurple32_00";
        case BottleContents::YellowPotion: return "II_BinYellow32_00";
        case BottleContents::Fairy: return "II_BinYousei32_00";
        case BottleContents::Bee: return "II_BinBee32_00";
        case BottleContents::GoldenBee: return "II_BinGoldBee32_00";
        case BottleContents::Heart: return "II_BinHeart32_00";
        case BottleContents::RedApple: return "II_BinRApple32_00";
        case BottleContents::GreenApple: return "II_BinGApple32_00";
        case BottleContents::Letter: return "II_BinMessage32_00";
        case BottleContents::Milk: return "II_BinMilk32_00";
        case BottleContents::PremiumMilk: return "II_BinJMilk32_00";
        }
        return "II_Bin32_00";
    default: return nullptr;
    }
}

const char* CourseName(int course) {
    switch (course) {
    case kCourseFieldLight: return "Hyrule";
    case kCourseFieldDark: return "Lorule";
    case kCourseIndoorLight: return "Indoors, Hyrule";
    case kCourseIndoorDark: return "Indoors, Lorule";
    case kCourseCaveLight: return "A cave in Hyrule";
    case kCourseCaveDark: return "A cave in Lorule";
    case 9: return "Eastern Palace";
    case 10: return "House of Gales";
    case 11: return "Tower of Hera";
    case 12: return "Hyrule Castle";
    case 13: return "Dark Palace";
    case 14: return "Swamp Palace";
    case 15: return "Skull Woods";
    case 16: return "Thieves' Hideout";
    case 17: return "Ice Ruins";
    case 18: return "Desert Palace";
    case 19: return "Turtle Rock";
    case 20: case 21: return "Lorule Castle";
    default: return "";
    }
}

const char* SwordIcon(uint8_t level) {
    switch (level) {
    case 2: return "II_SwordA32_00";  // the sword from the blacksmith
    case 3: return "II_MKen32_00";    // the Master Sword
    case 4: return "II_MKen32_01";    // tempered
    case 5: return "II_MKen32_02";    // golden
    default: return nullptr;
    }
}

}  // namespace albw
