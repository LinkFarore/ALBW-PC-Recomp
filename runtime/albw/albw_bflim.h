// The game's 2D art: BFLIM textures (NW4F "FLIM", as the 3DS layouts use
// them) decoded to RGBA8, so the port can draw the game's own HUD and menu
// pieces itself.  Read from the player's dump at run time, never shipped.
//
// The image data is the 3DS GPU's: 8x8 tiles in Morton order, rows bottom
// first.  The header's "swizzle" byte says how the picture was stored:
// 4 transposed, 8 turned a quarter turn; the stored shape is height x width
// then, and the decoder turns it back.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace albw {

struct Image {
    int Width = 0, Height = 0;
    std::vector<uint32_t> Rgba;  // row-major, top row first, R in the low byte
    bool Empty() const { return Width == 0 || Height == 0; }
    uint32_t At(int x, int y) const { return Rgba[size_t(y) * Width + x]; }
};

// The texture in a .bflim file's bytes; an empty image (and `error` set) if
// it's not one or uses a format the decoder doesn't know.
Image DecodeBflim(const uint8_t* data, size_t size, std::string* error = nullptr);

// Texture `index` of a BCH file (the game's model container; the maps'
// pictures are in World/Layout/MapTexture/*.bch), from its GPU commands.
Image DecodeBchTexture(const uint8_t* data, size_t size, int index, std::string* error = nullptr);

// All of a BCH file's textures with their names (an empty Picture for one
// that couldn't be decoded); empty (and `error` set) if it isn't one.
struct BchTexture {
    std::string Name;
    Image Picture;
};
std::vector<BchTexture> DecodeBchTextures(const uint8_t* data, size_t size, std::string* error = nullptr);

}  // namespace albw
