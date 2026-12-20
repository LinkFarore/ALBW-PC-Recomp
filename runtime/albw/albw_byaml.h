// A small reader for the game's BYAML files ("YB", little-endian): the data
// tables in World/Byaml/ (the dungeon maps' scales, the courses' rooms).
// Read from the player's dump at run time; nothing of the game's is shipped.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace albw {

struct ByamlNode {
    enum class Kind { Null, Bool, Int, Float, String, Array, Hash } Type = Kind::Null;
    int64_t Int = 0;  // Bool and Int
    float Float = 0;
    std::string Text;
    std::vector<ByamlNode> Items;              // Array
    std::map<std::string, ByamlNode> Fields;   // Hash

    // A field of a hash (a Null node if there's none).
    const ByamlNode& operator[](const std::string& key) const;
    // An element of an array (a Null node past the end).
    const ByamlNode& operator[](size_t index) const;
    size_t Size() const { return Type == Kind::Array ? Items.size() : Type == Kind::Hash ? Fields.size() : 0; }
    // A number as a float (ints too); `fallback` for anything else.
    float Number(float fallback = 0) const;
};

// The file's root; a Null node (and `error` set) if it isn't BYAML.
ByamlNode ParseByaml(const uint8_t* data, size_t size, std::string* error = nullptr);

}  // namespace albw
