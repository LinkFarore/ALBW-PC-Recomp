// See albw_dungeon_map.h.
#include "albw_dungeon_map.h"

#include "albw_bflim.h"
#include "albw_byaml.h"
#include "albw_region.h"
#include "albw_romfs_patch.h"
#include "albw_ui_atlas.h"

#include "oot3d_native_a32_memory.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace albw {

namespace {

// The dungeons in the game's course order (World/Byaml/Mapdata.byaml:
// courses 9..21), as their files are named.
constexpr const char* kDungeons[] = {
    "DungeonEast",  "DungeonWind",   "DungeonHera",   "DungeonCastle", "DungeonDark", "DungeonWater", "DungeonDokuro",
    "DungeonHagure", "DungeonIce",   "DungeonSand",   "DungeonKame",   "DungeonGanon", "DungeonBoss",
};
constexpr int kFirstDungeonCourse = 9;

// How far a world unit reaches on the picture, besides MapIcon's scale:
// the touch screen shows the 256-texel picture 240 pixels wide (0.9375 a
// texel) around its centre and puts a place (x * scale + offset) * 0.55
// pixels from the centre, which is 150/256 of a texel (measured on the Dark
// Palace's stairs and compass marks).
constexpr float kSpread = 150.0f / 256.0f;

// The map manager (RegionInfo::MapManager points at it) and what its
// dungeon table holds (MapMgr + 0x40, as the touch-screen map reads it in
// the game's code):
constexpr uint32_t kManagerRooms = 0x40;
constexpr uint32_t kRoomCount = 0x114, kRoomList = 0x118, kRoomSeen = 0x15C;  // u32, -> {s16 floor, s16 room}, bits
// The dungeon's own flags (256 bits): the game's compass item sets bit 0
// (USA code: the item switch at 0x344834, case 3, calls 0x1BB724), and the
// touch screen's marks name the others (checked against the game's own
// touch screen in the Dark Palace).
constexpr uint32_t kRoomFlags = 0x11C;
constexpr int kDungeonFlagKind = 3;
// The room Link is in: MapMgr + 0x38 -> a table; its s16 at +0x15B40 picks
// a 0x50C-byte record at +0x183C whose +0x46 is the floor (s8).
constexpr uint32_t kManagerStage = 0x38, kStageIndex = 0x15B40, kStageRecords = 0x183C, kStageRecordSize = 0x50C,
                   kStageFloor = 0x46;
constexpr int kStageRecordCount = (kStageIndex - kStageRecords) / kStageRecordSize;  // 64
// The scene info (RegionInfo::SceneInfo): the course (u8 +0x18) and a flag
// that hides the map's rooms (u8 +0x61, the game shows none then).
constexpr uint32_t kSceneCourse = 0x18, kSceneNoRooms = 0x61;

bool InLinearHeap(uint32_t address) { return address >= 0x14000000U && address < 0x18000000U; }

// "G01" -> 1, "B02" -> -2, "G03_R04" -> floor 3, room 4; false if not one.
bool ParseName(const std::string& name, int* floor, int* room) {
    auto digits = [&](size_t at) {
        return at + 2 <= name.size() && name[at] >= '0' && name[at] <= '9' && name[at + 1] >= '0' &&
               name[at + 1] <= '9';
    };
    if (name.size() < 3 || (name[0] != 'G' && name[0] != 'B') || !digits(1)) return false;
    *floor = (name[1] - '0') * 10 + (name[2] - '0');
    if (name[0] == 'B') *floor = -*floor;
    *room = -1;
    if (name.size() == 3) return *floor != 0;
    if (name.size() == 7 && name[3] == '_' && name[4] == 'R' && digits(5)) {
        *room = (name[5] - '0') * 10 + (name[6] - '0');
        return *floor != 0;
    }
    return false;
}

// The part of a picture that isn't transparent, with a texel to spare
// (filtering); false if it's all transparent.
bool OpaqueBox(const Image& im, int* x0, int* y0, int* x1, int* y1) {
    *x0 = im.Width, *y0 = im.Height, *x1 = -1, *y1 = -1;
    for (int y = 0; y < im.Height; ++y)
        for (int x = 0; x < im.Width; ++x)
            if (im.At(x, y) >> 24) {
                *x0 = std::min(*x0, x), *y0 = std::min(*y0, y);
                *x1 = std::max(*x1, x), *y1 = std::max(*y1, y);
            }
    if (*x1 < 0) return false;
    *x0 = std::max(0, *x0 - 1), *y0 = std::max(0, *y0 - 1);
    *x1 = std::min(im.Width - 1, *x1 + 1), *y1 = std::min(im.Height - 1, *y1 + 1);
    return true;
}

// The pictures are stored a quarter turn clockwise from how the touch
// screen shows them (compared on the Dark Palace's floors): turned back.
Image TurnBack(const Image& im) {
    Image out;
    out.Width = im.Height, out.Height = im.Width;
    out.Rgba.resize(im.Rgba.size());
    for (int y = 0; y < out.Height; ++y)
        for (int x = 0; x < out.Width; ++x) out.Rgba[size_t(y) * out.Width + x] = im.At(im.Width - 1 - y, x);
    return out;
}

Image Crop(const Image& im, int x, int y, int w, int h) {
    Image out;
    out.Width = w, out.Height = h;
    out.Rgba.resize(size_t(w) * h);
    for (int r = 0; r < h; ++r)
        std::copy_n(im.Rgba.begin() + (size_t(y + r) * im.Width + x), w, out.Rgba.begin() + size_t(r) * w);
    return out;
}

}  // namespace

const DungeonPiece* DungeonMapArt::FloorPiece(int floor) const {
    for (const auto& f : Floors)
        if (f.Floor == floor) return &f;
    return nullptr;
}

int DungeonMapArt::EntranceFloor() const {
    for (const auto& i : Icons)
        if (i.Kind == DungeonIcon::What::Entrance) return i.Floor;
    int best = Floors.empty() ? 1 : Floors.front().Floor;
    for (const auto& f : Floors)
        if (f.Floor == 1 || (best != 1 && std::abs(f.Floor) < std::abs(best))) best = f.Floor;
    return best;
}

std::array<float, 2> DungeonMapArt::TexelOf(float x, float z, float shiftX, float shiftY) const {
    return {Size / 2.0f + (x * Scale + OffsetX + shiftX) * kSpread,
            Size / 2.0f + (z * Scale + OffsetY + shiftY) * kSpread};
}

std::string DungeonMaps::Load(RomFsPatcher& romfs, UiArtList& list) {
    mMaps.clear();
    // Each dungeon's place on its pictures.
    ByamlNode icons;
    if (const auto where = romfs.Find("World/Byaml/MapIcon.byaml")) {
        const std::vector<uint8_t> bytes = romfs.Read(where->first, where->second);
        icons = ParseByaml(bytes.data(), bytes.size());
    }
    std::string missing;
    size_t pixels = 0;
    for (int i = 0; i < int(std::size(kDungeons)); ++i) {
        DungeonMapArt map;
        map.Name = kDungeons[i];
        map.Course = kFirstDungeonCourse + i;
        bool placed = false;
        for (size_t k = 0; k < icons.Size(); ++k) {
            const ByamlNode& e = icons[k];
            if (e["Name"].Text != map.Name || e["Param"].Size() < 3) continue;
            map.Scale = e["Param"][0].Number(1), map.OffsetX = e["Param"][1].Number(), map.OffsetY = e["Param"][2].Number();
            placed = true;
        }
        const auto where = romfs.Find("World/Layout/MapTexture/Lyt_" + map.Name + ".bch");
        if (!where || !placed) {
            missing += (missing.empty() ? "" : ", ") + map.Name;
            continue;
        }
        const std::vector<uint8_t> bytes = romfs.Read(where->first, where->second);
        for (const BchTexture& t : DecodeBchTextures(bytes.data(), bytes.size())) {
            int floor = 0, room = -1, x0, y0, x1, y1;
            if (t.Picture.Empty() || t.Picture.Width != t.Picture.Height || !ParseName(t.Name, &floor, &room))
                continue;
            if ((!map.Floors.empty() || !map.Rooms.empty()) && t.Picture.Width != map.Size) continue;
            const auto& same = room < 0 ? map.Floors : map.Rooms;
            if (std::any_of(same.begin(), same.end(),
                            [&](const DungeonPiece& p) { return p.Floor == floor && p.Room == room; }))
                continue;  // a second picture under the same name
            const Image picture = TurnBack(t.Picture);
            if (!OpaqueBox(picture, &x0, &y0, &x1, &y1)) continue;
            map.Size = picture.Width;
            DungeonPiece piece;
            piece.Floor = floor, piece.Room = room;
            piece.Key = "DMap:" + std::to_string(map.Course) + ":" + std::to_string(floor) +
                        (room >= 0 ? ":" + std::to_string(room) : "");
            piece.X = x0, piece.Y = y0, piece.W = x1 - x0 + 1, piece.H = y1 - y0 + 1;
            list.Drawn.emplace_back(piece.Key, Crop(picture, piece.X, piece.Y, piece.W, piece.H));
            pixels += size_t(piece.W) * piece.H;
            (room < 0 ? map.Floors : map.Rooms).push_back(std::move(piece));
        }
        if (map.Floors.empty()) {
            missing += (missing.empty() ? "" : ", ") + map.Name;
            continue;
        }
        // The marks (the course's ICN list; DungeonIcon has the kinds).
        if (const auto course = romfs.Find("World/Byaml/" + map.Name + "_course.byaml")) {
            const std::vector<uint8_t> cb = romfs.Read(course->first, course->second);
            const ByamlNode root = ParseByaml(cb.data(), cb.size());
            const ByamlNode& icn = root["ICN"];
            for (size_t k = 0; k < icn.Size(); ++k) {
                const ByamlNode& e = icn[k];
                if (e["ARG"].Size() < 8 || e["POS"].Size() < 3) continue;
                auto arg = [&](size_t n) { return int(e["ARG"][n].Number()); };
                const int kind = arg(0), floor = arg(1);
                DungeonIcon icon;
                switch (kind) {
                    case 0: icon.Kind = DungeonIcon::What::Chest; break;
                    case 1: icon.Kind = DungeonIcon::What::Key; break;
                    case 2: icon.Kind = DungeonIcon::What::LockedDoor; break;
                    case 3: icon.Kind = DungeonIcon::What::BossDoor; break;
                    case 4: icon.Kind = DungeonIcon::What::StairUp; break;
                    case 5: icon.Kind = DungeonIcon::What::StairDown; break;
                    case 7: icon.Kind = DungeonIcon::What::Entrance; break;
                    case 8: icon.Kind = DungeonIcon::What::WarpPoint; break;
                    default: continue;  // 9-12: the House of Gales' fans, the Swamp Palace's valves and others
                }
                if (!map.FloorPiece(floor)) continue;
                icon.Floor = floor;
                icon.X = e["POS"][0].Number(), icon.Z = e["POS"][2].Number();
                icon.ShiftX = e["SCR"][0].Number(), icon.ShiftY = e["SCR"][1].Number();
                icon.ShowKind = arg(4), icon.HideKind = arg(5), icon.ShowFlag = arg(6), icon.HideFlag = arg(7);
                icon.NeedsCompass = kind <= 3;
                map.Icons.push_back(std::move(icon));
            }
        }
        // Which floors the floor list shows, and the boss's floor:
        // FLR = [lowest, highest, boss, hidden, its flag] (checked against
        // the touch screen in the Dark Palace, the Swamp Palace and the
        // Tower of Hera).
        if (const auto course = romfs.Find("World/Byaml/" + map.Name + "_course.byaml")) {
            const std::vector<uint8_t> cb = romfs.Read(course->first, course->second);
            const ByamlNode root = ParseByaml(cb.data(), cb.size());
            const ByamlNode& flr = root["FLR"];
            if (flr.Size() >= 5) {
                map.LowFloor = int(flr[0].Number()), map.HighFloor = int(flr[1].Number());
                map.BossFloor = int(flr[2].Number()), map.HiddenFloor = int(flr[3].Number());
                map.HiddenFlag = int(flr[4].Number());
                // An empty or reversed range would hide every floor: then no rule.
                map.HasFloorRule = map.LowFloor <= map.HighFloor && (map.LowFloor != 0 || map.HighFloor != 0);
            }
        }
        // The stairs and the entrance under the other marks (a locked door
        // at the top of the stairs covers their arrow, as on the touch
        // screen).
        std::stable_partition(map.Icons.begin(), map.Icons.end(), [](const DungeonIcon& i) {
            return i.Kind == DungeonIcon::What::StairUp || i.Kind == DungeonIcon::What::StairDown ||
                   i.Kind == DungeonIcon::What::Entrance;
        });
        if (std::getenv("ALBW_DUNGEON_INFO"))
            for (const auto& f : map.Floors)
                std::fprintf(stderr, "[albw] %s floor %d at %d,%d %dx%d\n", map.Name.c_str(), f.Floor, f.X, f.Y, f.W,
                             f.H);
        std::sort(map.Floors.begin(), map.Floors.end(),
                  [](const DungeonPiece& a, const DungeonPiece& b) { return a.Floor > b.Floor; });
        mMaps.push_back(std::move(map));
    }
    // The weather vanes (WeatherVane): the field courses' icons of kind 21,
    // [21, 1, area, ?, 4, 0, flag, 0] with the place's name in MSG
    // ("LocationNameUpper/loc_name_hera").
    mVanes.clear();
    for (int world = 0; world < 2; ++world) {
        const auto course = romfs.Find(world == 0 ? "World/Byaml/FieldLight_course.byaml"
                                                  : "World/Byaml/FieldDark_course.byaml");
        if (!course) continue;
        const std::vector<uint8_t> cb = romfs.Read(course->first, course->second);
        const ByamlNode root = ParseByaml(cb.data(), cb.size());
        const ByamlNode& icn = root["ICN"];
        for (size_t k = 0; k < icn.Size(); ++k) {
            const ByamlNode& e = icn[k];
            if (e["ARG"].Size() < 8 || e["POS"].Size() < 3 || int(e["ARG"][0].Number()) != 21) continue;
            WeatherVane vane;
            vane.World = world;
            vane.X = e["POS"][0].Number(), vane.Z = e["POS"][2].Number();
            vane.Flag = int(e["ARG"][6].Number());
            const std::string& message = e["MSG"].Text;
            vane.Name = message.substr(message.find('/') == std::string::npos ? 0 : message.find('/') + 1);
            if (vane.Flag > 0 && !vane.Name.empty()) mVanes.push_back(std::move(vane));
        }
    }
    std::string report = "dungeon maps: " + std::to_string(mMaps.size()) + " of " +
                         std::to_string(std::size(kDungeons)) + " (" + std::to_string(pixels / 1024) + "k pixels)";
    if (!missing.empty()) report += ", missing " + missing;
    report += "; weather vanes: " + std::to_string(mVanes.size());
    return report;
}

const DungeonMapArt* DungeonMaps::ForCourse(int course) const {
    for (const auto& m : mMaps)
        if (m.Course == course) return &m;
    return nullptr;
}

bool DungeonState::RoomShown(int floor, int room) const {
    for (size_t i = 0; i < Rooms.size(); ++i)
        if (Rooms[i][0] == floor && Rooms[i][1] == room) return Seen[i];
    return false;
}

const char* DungeonIcon::Art() const {
    switch (Kind) {
        case What::StairUp: return "MapIconStairUp";
        case What::StairDown: return "MapIconStairDown";
        case What::Entrance: return "MapIconEntrance";
        case What::Chest: return "MapIconTreasureBox";
        case What::Key: return "MapIconKey";
        case What::LockedDoor: return "MapIconLockedDoor";
        case What::BossDoor: return "MapIconBossDoor";
        case What::WarpPoint: return "MapIconWarpPoint";
    }
    return "MapIconEntrance";
}

bool DungeonState::IconShown(const DungeonIcon& icon) const {
    // A flag of another kind (the Hyrule Castle's warp points, kind 4) isn't
    // read: such a mark stays hidden, and one it would hide stays shown.
    auto flag = [&](int kind, int index) {
        return kind == kDungeonFlagKind && index >= 0 && index < 256 && (Flags[size_t(index) / 32] >> (index % 32) & 1U);
    };
    if (icon.NeedsCompass && !Compass()) return false;
    if (icon.ShowKind != 0 && !flag(icon.ShowKind, icon.ShowFlag)) return false;
    return icon.HideKind == 0 || !flag(icon.HideKind, icon.HideFlag);
}

bool DungeonState::FloorListed(const DungeonMapArt& art, int floor) const {
    if (floor == LinkFloor && floor != 0) return true;
    if (!art.HasFloorRule) return true;
    if (floor < art.LowFloor || floor > art.HighFloor) return false;
    if (art.HiddenFloor != 0 && floor == art.HiddenFloor) {
        const int i = art.HiddenFlag;
        return i >= 0 && i < 256 && (Flags[size_t(i) / 32] >> (i % 32) & 1U);
    }
    return true;
}

DungeonState ReadDungeonState(Oot3dNativeGame::NativeA32Memory& memory, bool withRooms) {
    DungeonState s;
    const RegionInfo& region = ActiveRegion();
    uint32_t info = 0, manager = 0, rooms = 0, count = 0, list = 0;
    uint8_t course = 0, noRooms = 0;
    if (!region.SceneInfo || !region.MapManager || !memory.Read32(region.SceneInfo, &info) || !InLinearHeap(info) ||
        !memory.Read8(info + kSceneCourse, &course) || !memory.Read8(info + kSceneNoRooms, &noRooms))
        return s;
    if (course < kFirstDungeonCourse || course >= kFirstDungeonCourse + int(std::size(kDungeons))) return s;
    if (!memory.Read32(region.MapManager, &manager) || !InLinearHeap(manager) ||
        !memory.Read32(manager + kManagerRooms, &rooms) || !InLinearHeap(rooms) ||
        !memory.Read32(rooms + kRoomCount, &count) || !memory.Read32(rooms + kRoomList, &list) || count > 256 ||
        (count && !InLinearHeap(list)))
        return s;
    s.Course = course;
    for (uint32_t i = 0; withRooms && i < count; ++i) {
        uint16_t floor = 0, room = 0;
        uint32_t bits = 0;
        if (!memory.Read16(list + 4 * i, &floor) || !memory.Read16(list + 4 * i + 2, &room) ||
            !memory.Read32(rooms + kRoomSeen + 4 * (i / 32), &bits))
            return {};
        s.Rooms.push_back({int(int16_t(floor)), int(int16_t(room))});
        s.Seen.push_back(noRooms == 0 && (bits >> (i % 32) & 1) != 0);
    }
    // Unread flags leave the marks that need them hidden, not the map.
    for (size_t i = 0; withRooms && i < s.Flags.size(); ++i)
        if (!memory.Read32(rooms + kRoomFlags + 4 * uint32_t(i), &s.Flags[i])) {
            s.Flags = {};
            break;
        }
    // Link's floor.
    uint32_t stages = 0;
    uint16_t index = 0, floor = 0;
    if (memory.Read32(manager + kManagerStage, &stages) && InLinearHeap(stages) &&
        memory.Read16(stages + kStageIndex, &index) && int16_t(index) >= 0 && int16_t(index) < kStageRecordCount &&
        memory.Read16(stages + kStageRecords + uint32_t(int16_t(index)) * kStageRecordSize + kStageFloor, &floor))
        s.LinkFloor = int(int8_t(floor & 0xFF));
    s.Valid = true;
    return s;
}

}  // namespace albw
