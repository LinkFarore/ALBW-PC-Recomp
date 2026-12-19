// The game's 2D layouts (NW4F "FLYT", as the 3DS games use them): panes
// with their positions, sizes and textures, so the port can place the game's
// own art where the game's designers put it rather than by hand-measured
// numbers.  Read from the player's dump at run time.
//
// Coordinates are the layout's: the origin at the root's centre, y up, in
// the layout's pixels (400x240 for a top screen, 320x240 for the bottom).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

struct LayoutPane {
    std::string Name;
    char Kind[5] = {};      // "pan1", "pic1", "txt1", "wnd1", "bnd1", "prt1"
    int Parent = -1;        // index in Layout::Panes
    bool Visible = true;
    uint8_t Alpha = 255;
    // Where the pane's position is on its quad: -1 left/bottom, 0 centre,
    // 1 right/top.
    int OriginX = 0, OriginY = 0;
    float X = 0, Y = 0;           // relative to the parent's position
    float ScaleX = 1, ScaleY = 1;
    float Width = 0, Height = 0;
    // pic1: the first texture of its material and its texture coordinates
    // (top-left, top-right, bottom-left, bottom-right).
    std::string Texture;    // without ".bflim"
    float U[4] = {0, 1, 0, 1}, V[4] = {0, 0, 1, 1};
    // pic1: its material's two colours (0xAABBGGRR).  The game draws each
    // texel as the mix from Black to White by the texel's value, so a grey
    // picture takes the material's colour (the rupee plate's amber).
    uint32_t Black = 0, White = 0xFFFFFFFF;
    // prt1: what it changes in its part layout's panes (the rupee
    // counter's part moves each digit to sit in the plate's windows).
    struct Override {
        std::string Pane;
        bool Moves = false;  // X, Y replace the pane's own position
        float X = 0, Y = 0;
    };
    std::vector<Override> Overrides;
    const Override* FindOverride(std::string_view pane) const {
        for (const Override& o : Overrides)
            if (o.Pane == pane) return &o;
        return nullptr;
    }
};

// A pane's quad in layout coordinates after its parents' positions and
// scales (rotation isn't followed).
struct LayoutRect {
    float Left = 0, Top = 0, Right = 0, Bottom = 0;  // y up: Top > Bottom
    float Width() const { return Right - Left; }
    float Height() const { return Top - Bottom; }
    float CenterX() const { return (Left + Right) / 2; }
    float CenterY() const { return (Top + Bottom) / 2; }
};

class Layout {
public:
    // False (and `error` set) if the bytes aren't a layout.
    bool Parse(const uint8_t* data, size_t size, std::string* error = nullptr);

    const LayoutPane* Find(std::string_view name) const;
    LayoutRect Rect(const LayoutPane& pane) const;
    float Width() const { return mWidth; }
    float Height() const { return mHeight; }
    const std::vector<LayoutPane>& Panes() const { return mPanes; }

private:
    std::vector<LayoutPane> mPanes;
    std::map<std::string, size_t, std::less<>> mByName;
    float mWidth = 0, mHeight = 0;
};

}  // namespace albw
