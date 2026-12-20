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

// A mark the touch screen draws on a floor (the course's ICN list): the
// stairs and the entrance.  Rooms: the room it belongs to (the nearest
// outline); it shows when that room isn't covered.
struct DungeonIcon {
    enum class What { StairUp, StairDown, Entrance } Kind = What::Entrance;
    int Floor = 0;
    float X = 0, Z = 0;          // the place in the dungeon (world units)
    float ShiftX = 0, ShiftY = 0;  // moved on the map from there (SCR)
    std::vector<int> Rooms;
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
    const DungeonPiece* FloorPiece(int floor) const;
    // Where Link comes in: the entrance mark's floor, else 1F, else the
    // floor nearest the ground.
    int EntranceFloor() const;
    // A place in the dungeon (world x, z) on the floor pictures, texels;
    // (shiftX, shiftY): an icon's SCR.
    std::array<float, 2> TexelOf(float x, float z, float shiftX = 0, float shiftY = 0) const;
};

class DungeonMaps {
public:
    // Decodes every dungeon's pictures into `list` (UiArtList::Drawn) and
    // keeps where they are.  Returns a line for the log.
    std::string Load(RomFsPatcher& romfs, UiArtList& list);
    const DungeonMapArt* ForCourse(int course) const;
    bool Empty() const { return mMaps.empty(); }

private:
    std::vector<DungeonMapArt> mMaps;
};

// The dungeon Link is in, as the game's map manager has it.
struct DungeonState {
    bool Valid = false;
    int Course = -1;
    int LinkFloor = 0;  // 0 if not known
    // The rooms the dungeon has (floor, room) and whether each has been seen.
    std::vector<std::array<int, 2>> Rooms;
    std::vector<bool> Seen;
    // Whether the touch screen shows this room (the game covers the others).
    bool RoomShown(int floor, int room) const;
};
// `rooms` false: only the course and Link's floor (a few reads, for every frame).
DungeonState ReadDungeonState(Oot3dNativeGame::NativeA32Memory& memory, bool rooms = true);

}  // namespace albw
