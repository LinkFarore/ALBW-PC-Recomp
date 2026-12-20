// See albw_byaml.h.
#include "albw_byaml.h"

#include <cstring>

namespace albw {

namespace {

const ByamlNode kNull{};

struct Reader {
    const uint8_t* Data;
    size_t Size;
    std::vector<std::string> Keys, Strings;
    bool Bad = false;
    size_t Nodes = 0;  // made so far: a file whose containers point at each other can't blow up

    uint32_t U32(size_t at) {
        if (at + 4 > Size) {
            Bad = true;
            return 0;
        }
        return uint32_t(Data[at] | Data[at + 1] << 8 | Data[at + 2] << 16 | uint32_t(Data[at + 3]) << 24);
    }

    std::vector<std::string> StringTable(uint32_t at) {
        std::vector<std::string> out;
        if (at == 0) return out;
        if (at >= Size || Data[at] != 0xC2) {
            Bad = true;
            return out;
        }
        const uint32_t count = U32(at) >> 8;
        if (count > 65536) {
            Bad = true;
            return out;
        }
        for (uint32_t i = 0; i < count && !Bad; ++i) {
            const size_t s = size_t(at) + U32(at + 4 + 4 * i);
            std::string text;
            for (size_t n = s; n < Size && Data[n]; ++n) text += char(Data[n]);
            out.push_back(std::move(text));
        }
        return out;
    }

    ByamlNode Value(uint8_t type, uint32_t value, int depth) {
        ByamlNode n;
        switch (type) {
        case 0xA0:
            n.Type = ByamlNode::Kind::String;
            if (value < Strings.size()) n.Text = Strings[value];
            break;
        case 0xC0: case 0xC1: return Container(value, depth + 1);
        case 0xD0: n.Type = ByamlNode::Kind::Bool, n.Int = value != 0; break;
        case 0xD1: n.Type = ByamlNode::Kind::Int, n.Int = int32_t(value); break;
        case 0xD2: n.Type = ByamlNode::Kind::Float, std::memcpy(&n.Float, &value, 4); break;
        case 0xD3: n.Type = ByamlNode::Kind::Int, n.Int = value; break;
        default: break;  // null and anything newer
        }
        return n;
    }

    ByamlNode Container(uint32_t at, int depth) {
        ByamlNode n;
        if (depth > 32 || at >= Size || ++Nodes > 200000) {
            Bad = true;
            return n;
        }
        const uint8_t type = Data[at];
        const uint32_t count = U32(at) >> 8;
        if (count > 65536) {
            Bad = true;
            return n;
        }
        if (type == 0xC0) {
            n.Type = ByamlNode::Kind::Array;
            const size_t values = size_t(at) + 4 + ((size_t(count) + 3) & ~size_t(3));
            if (at + 4 + size_t(count) > Size) {
                Bad = true;
                return n;
            }
            for (uint32_t i = 0; i < count && !Bad; ++i)
                n.Items.push_back(Value(Data[at + 4 + i], U32(values + 4 * i), depth));
        } else if (type == 0xC1) {
            n.Type = ByamlNode::Kind::Hash;
            for (uint32_t i = 0; i < count && !Bad; ++i) {
                const uint32_t word = U32(at + 4 + 8 * i);
                const uint32_t key = word & 0xFFFFFF;
                if (key < Keys.size()) n.Fields[Keys[key]] = Value(uint8_t(word >> 24), U32(at + 8 + 8 * i), depth);
            }
        } else {
            Bad = true;
        }
        return n;
    }
};

}  // namespace

const ByamlNode& ByamlNode::operator[](const std::string& key) const {
    if (Type != Kind::Hash) return kNull;
    const auto it = Fields.find(key);
    return it == Fields.end() ? kNull : it->second;
}

const ByamlNode& ByamlNode::operator[](size_t index) const {
    return Type == Kind::Array && index < Items.size() ? Items[index] : kNull;
}

float ByamlNode::Number(float fallback) const {
    if (Type == Kind::Float) return Float;
    if (Type == Kind::Int) return float(Int);
    return fallback;
}

ByamlNode ParseByaml(const uint8_t* data, size_t size, std::string* error) {
    if (size < 16 || data[0] != 'Y' || data[1] != 'B') {
        if (error) *error = "not a BYAML file";
        return {};
    }
    Reader r{data, size};
    r.Keys = r.StringTable(r.U32(4));
    r.Strings = r.StringTable(r.U32(8));
    ByamlNode root = r.Container(r.U32(12), 0);
    if (r.Bad) {
        if (error) *error = "a damaged BYAML file";
        return {};
    }
    return root;
}

}  // namespace albw
