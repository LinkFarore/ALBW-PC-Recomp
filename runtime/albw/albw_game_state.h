// What the player has, read from the game's memory each frame: hearts,
// rupees, the items on X and Y, the sword, Irene's bell, keys.  The port's
// own HUD and pause menu draw from this (with the game's own art) instead of
// copying pieces of the touch screen.
//
// Found in the USA release (2026-12-18) through the game's own getters
// (PlayerObjectSingleton::getHearts, getItemLevel, getSwordLevel,
// getSmallKeys) and by diffing memory while equipping items.  The getters
// use the same offsets in all four regions' code (checked with
// tools/region: only the singleton's and the vtable's addresses move).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

// The game's item list, in the order of its item levels (and of the save
// file's bytes from 0xC8).
enum class Item : uint8_t {
    Sword = 0, Shield, Bombs, Boomerang, Bow, BowOfLight, Hammer, SandRod, FireRod, IceRod, TornadoRod,
    Hookshot, Lamp, Net, HintGlasses, Bell, ScootFruit, FoulFruit, Bottle1, Bottle2, Bottle3, Bottle4, Bottle5,
    Count,
    None = 0xFF,
};

// The rest of the levels (the Gear screen's things), after the items.
enum class Gear : uint8_t {
    Bracelet = 23,  // 1 the empty bracelet, 2 Ravio's bracelet
    PendantWisdom = 24, PendantPower = 25, PendantCourage = 26,
    Charm = 27, Flippers = 28, SmoothGem = 29,
    Glove = 30,      // 2 Power Glove, 3 Titan's Mitt
    Tunic = 31,      // 2 green, 3 blue, 4 red
    Boots = 32, BeeBadge = 33,
    StaminaScroll = 38, Pouch = 39,
};
constexpr int kLevelCount = 45;  // the bottles' contents follow (P+0x4E8)

// An item level: what the player has of it.
enum ItemLevel : uint8_t {
    kNotOwned = 0,
    kRented = 1,  // from Ravio (lost on a game over)
    kOwned = 2,
    kNice = 3,    // upgraded by Mother Maiamai (sword: 3..5 Master, tempered, golden)
};

// What's in a bottle (the save file's 0xC3..0xC7).
enum class BottleContents : uint8_t {
    Empty = 0, RedPotion, BluePotion, PurplePotion, YellowPotion, Fairy, Bee, GoldenBee, Heart, RedApple,
    GreenApple, Letter, Milk, PremiumMilk,
};

struct EquippedItem {
    Item What = Item::None;
    uint8_t Level = 0;                                  // the item's level
    BottleContents Contents = BottleContents::Empty;    // for a bottle
};

struct PlayerState {
    bool Valid = false;  // false on the title, file select and loading
    int Hearts = 0;      // quarter hearts (4 = one heart)
    int MaxHearts = 0;   // quarter hearts, 12..80
    int SmallKeys = 0;
    bool BossKey = false;
    int Rupees = 0;
    bool RupeesValid = false;  // the touch screen's UI object was found
    EquippedItem X, Y;
    int SwordLevel = 0;  // 0 none .. 5 golden (the item level)
    std::array<uint8_t, kLevelCount> Levels{};  // by Item, then Gear
    uint8_t Level(Gear g) const { return Levels[std::size_t(g)]; }
    int HeartPieces = 0;                  // toward the next container, 0..3
    int MaiamaiReturned = 0, MaiamaiOnHand = 0;
    std::array<int, 3> MonsterParts{};    // tails, guts, horns
    int RupeesHeld = 0;                   // the real count (Rupees is what the touch screen shows)
    std::array<BottleContents, 5> Bottles{};
    uint32_t DataAddress = 0;  // the player data in guest memory (EquipItem)
    bool HasBell() const { return Levels[std::size_t(Item::Bell)] >= kOwned; }
    // X takes items only once the player has the pouch ("You got the pouch!
    // Now you can set items to X as well!"); before it, Y is the only button.
    bool HasX() const { return Level(Gear::Pouch) != kNotOwned; }
    // Where Link is: the world's units (the overworld is 256 wide, x east,
    // z south, the castles at 0, 0), and the place (the game's Mapdata
    // course and stage: course 0 Hyrule's overworld, 1 Lorule's).
    bool PositionValid = false;
    float PosX = 0, PosY = 0, PosZ = 0;
    int Course = -1, Stage = -1;
};

// A course's name in English ("Hyrule", "Eastern Palace"...); "" if not known.
const char* CourseName(int course);

// The game's courses (World/Byaml/Mapdata.byaml's numbers).
enum Course : int {
    kCourseFieldLight = 0, kCourseFieldDark = 1, kCourseIndoorLight = 2, kCourseIndoorDark = 3,
    kCourseCaveLight = 4, kCourseCaveDark = 5,
};

PlayerState ReadPlayer(Oot3dNativeGame::NativeA32Memory& memory);

// One of the game file's event flags (the weather vanes' are 920-944: see
// WeatherVane in albw_dungeon_map.h).  The file in play is at
// RegionInfo::SaveData; its flags are a bit array at +0x48 (+0x40 in
// Save_N.bin).  False if the file can't be read (title, loading).
bool ReadEventFlag(Oot3dNativeGame::NativeA32Memory& memory, int flag, bool* set);

// Puts an item the player has on X (or Y), as the game's Items screen does:
// an item already on the other button swaps places with what was there.
// The game reads these records when the button is pressed.  Reads the
// player's data afresh and checks the records' headers before writing.
// Without the pouch nothing goes on X (NeedsPouch), and an item moved to Y
// from X leaves X empty instead of swapping.
enum class EquipResult { Done, Swapped, Already, NotUsable, NeedsPouch, Failed };
EquipResult EquipItem(Oot3dNativeGame::NativeA32Memory& memory, Item item, bool onX);
// Empties X if the player has no pouch yet but X holds an item (as an older
// pause menu allowed); the game never fills X before the pouch.  True if it
// changed anything.
bool ClearXWithoutPouch(Oot3dNativeGame::NativeA32Memory& memory);

// The game's icon (a texture name in Archive/Lyt_Common.arc, or
// Archive/Lyt_Game.arc for the bell) for an item at a level; nullptr if none.
const char* ItemIcon(Item item, uint8_t level, BottleContents contents = BottleContents::Empty);
// The B button's sword icon for a sword level (2..5); nullptr without one.
const char* SwordIcon(uint8_t level);

}  // namespace albw
