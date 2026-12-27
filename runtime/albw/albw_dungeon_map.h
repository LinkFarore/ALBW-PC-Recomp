// The dungeons' floor maps, drawn by the port from the game's own pictures
// (World/Layout/MapTexture/Lyt_Dungeon*.bch: one picture per floor and an
// outline of each room), with the rooms Link hasn't seen covered as the
// touch screen covers them (Gm_MainSystemDungeonMapB's P_DungeonMapMask_00,
// colour 0x324150).  Which rooms are seen comes from the game's map manager,
// read the way its touch-screen map reads it.  Nothing of the game's is
// shipped: the pictures are decoded from the player's dump at start.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

class RomFsPatcher;
struct UiArtList;

// A floor's picture, or a room's outline, as a sprite in the UI atlas (Key):
// the part of the dungeon's 256x256 picture that isn't empty (X, Y, W, H).
struct DungeonPiece {
    int Floor = 0;   // 1 = 1F, 2 = 2F, -1 = B1 (no 0)
    int Room = -1;   // -1 for the floor's picture
    std::string Key;
    int X = 0, Y = 0, W = 0, H = 0;
};

// A mark the touch screen draws on a floor (the course's ICN list, ARG[0]
// the kind: 0 chest, 1 key, 2 locked door, 3 boss door, 4/5 stairs up/down,
// 7 entrance, 8 warp point).  The game draws them over rooms not yet seen
// too.  ARG[4]/ARG[6]: a flag that must be set for the mark to show;
// ARG[5]/ARG[7]: a flag that hides it once set (a chest opened, a door
// unlocked).  Flag kind 0 means no such condition; kind 3 is the dungeon's
// own (DungeonState::Flags).  Marks of kinds 0-3 also need the dungeon's
// compass.
struct DungeonIcon {
    enum class What { StairUp, StairDown, Entrance, Chest, Key, LockedDoor, BossDoor, WarpPoint } Kind = What::Entrance;
    int Floor = 0;
    float X = 0, Z = 0;          // the place in the dungeon (world units)
    float ShiftX = 0, ShiftY = 0;  // moved on the map from there (SCR)
    int ShowKind = 0, ShowFlag = 0, HideKind = 0, HideFlag = 0;
    bool NeedsCompass = false;
    // The mark's picture (Lyt_Dungeon.arc) and its size against a stair's.
    const char* Art() const;
    // (The touch screen draws the boss door half as big again as the others.)
    float Size() const { return Kind == What::BossDoor ? 1.5f : 1.0f; }
};

struct DungeonMapArt {
    std::string Name;  // "DungeonEast"
    int Course = -1;   // the game's course number (9..21)
    int Size = 256;    // the pictures' size, texels
    // World/Byaml/MapIcon.byaml's Param: where a place in the dungeon is on
    // its picture (see TexelOf).
    float Scale = 1, OffsetX = 0, OffsetY = 0;
    std::vector<DungeonPiece> Floors;  // top floor first
    std::vector<DungeonPiece> Rooms;
    std::vector<DungeonIcon> Icons;
    // The course's FLR entry: the floors its floor list can show (Low..High),
    // the boss's floor (a skull on its button; 0: none), and a floor hidden
    // until a dungeon flag is set (the Swamp Palace's 2F, flag 30; 0: none).
    bool HasFloorRule = false;
    int LowFloor = 0, HighFloor = 0, BossFloor = 0, HiddenFloor = 0, HiddenFlag = 0;
    const DungeonPiece* FloorPiece(int floor) const;
    // Where Link comes in: the entrance mark's floor, else 1F, else the
    // floor nearest the ground.
    int EntranceFloor() const;
    // A place in the dungeon (world x, z) on the floor pictures, texels;
    // (shiftX, shiftY): an icon's SCR.
    std::array<float, 2> TexelOf(float x, float z, float shiftX = 0, float shiftY = 0) const;
};

// A weather vane Irene can fly to: the field course's map icons of kind 21
// (World/Byaml/FieldLight_course.byaml and FieldDark's ICN), nine in
// Hyrule and thirteen in Lorule.  The vane is active once its event flag is
// set (ReadEventFlag: 920-928 in Hyrule, 932-944 in Lorule); the bell's
// destination map shows only those, of the world Link is in.
struct WeatherVane {
    int World = 0;      // 0 Hyrule, 1 Lorule
    float X = 0, Z = 0; // world units, as Link's position
    int Flag = 0;
    std::string Name;   // the game's message label, "loc_name_hera"
};

class DungeonMaps {
public:
    // Decodes every dungeon's pictures into `list` (UiArtList::Drawn) and
    // keeps where they are.  Returns a line for the log.
    std::string Load(RomFsPatcher& romfs, UiArtList& list);
    const DungeonMapArt* ForCourse(int course) const;
    bool Empty() const { return mMaps.empty(); }
    // The weather vanes of both worlds (loaded with the maps).
    const std::vector<WeatherVane>& Vanes() const { return mVanes; }

private:
    std::vector<DungeonMapArt> mMaps;
    std::vector<WeatherVane> mVanes;
};

// The dungeon Link is in, as the game's map manager has it.
struct DungeonState {
    bool Valid = false;
    int Course = -1;
    int LinkFloor = 0;  // 0 if not known
    // The rooms the dungeon has (floor, room) and whether each has been seen.
    std::vector<std::array<int, 2>> Rooms;
    std::vector<bool> Seen;
    // The dungeon's own flags (flag kind 3: chests opened, doors unlocked;
    // bit 0 is the compass), MapMgr+0x40 -> +0x11C, 256 bits.
    std::array<uint32_t, 8> Flags{};
    bool Compass() const { return (Flags[0] & 1U) != 0; }
    // Whether the touch screen shows this room (the game covers the others).
    bool RoomShown(int floor, int room) const;
    // Whether the touch screen shows this mark now.
    bool IconShown(const DungeonIcon& icon) const;
    // Whether the floor list shows this floor (the course's FLR rule; the
    // floor Link is on always).
    bool FloorListed(const DungeonMapArt& art, int floor) const;
};
// `rooms` false: only the course and Link's floor (a few reads, for every
// frame); true also reads the rooms seen and the dungeon's flags.
DungeonState ReadDungeonState(Oot3dNativeGame::NativeA32Memory& memory, bool rooms = true);

}  // namespace albw
