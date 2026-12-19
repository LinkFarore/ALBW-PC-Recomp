// See albw_sound.h.
//
// The formats are Nintendo's 3DS sound formats, all little-endian with the
// same frame: a header ("CSAR", "CSEQ", ...), a table of blocks (type u16,
// offset u32, size u32 from +0x14), and inside the blocks "references" (type
// u16, pad, offset s32 from a stated base).  Sequence commands are the
// classic Nintendo ones (notes 0x00-0x7F, 0x80 wait, 0x81 program, ...),
// with their multi-byte arguments big-endian.
//
// How a menu sound sounds was checked against the game's own output for
// SE_S_SELECT (its pause screen's cursor) and SE_S_DECIDE_S (its A): same
// notes and pitches, same echo and decay, the release a tick before the
// note's length runs out, and a level of 0.61 of the raw product of the
// volumes (the game's own effects volume).
#include "albw_sound.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <span>

#include "albw_romfs_patch.h"

namespace albw {

namespace {

constexpr int kOutRate = 32728;
constexpr float kEffectsLevel = 0.61f;

// ---- Reading -----------------------------------------------------------------

struct Bytes {
    const uint8_t* P = nullptr;
    size_t N = 0;
    bool Has(size_t at, size_t n) const { return at <= N && n <= N - at; }
    uint8_t U8(size_t at) const { return Has(at, 1) ? P[at] : 0; }
    uint16_t U16(size_t at) const { return Has(at, 2) ? uint16_t(P[at] | P[at + 1] << 8) : 0; }
    uint32_t U32(size_t at) const {
        return Has(at, 4) ? uint32_t(P[at] | P[at + 1] << 8 | P[at + 2] << 16 | uint32_t(P[at + 3]) << 24) : 0;
    }
    int32_t S32(size_t at) const { return int32_t(U32(at)); }
    float F32(size_t at) const {
        const uint32_t v = U32(at);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    int16_t S16(size_t at) const { return int16_t(U16(at)); }
    Bytes Sub(size_t at, size_t n) const { return Has(at, n) ? Bytes{P + at, n} : Bytes{}; }
    bool Empty() const { return N == 0; }
};

// A reference at `at`: its type and the place it points to (from `base`).
struct Ref {
    uint16_t Type = 0;
    std::optional<size_t> At;
};
Ref ReadRef(const Bytes& b, size_t at, size_t base) {
    Ref r;
    r.Type = b.U16(at);
    const int32_t off = b.S32(at + 4);
    if (off >= 0 && base + size_t(off) < b.N) r.At = base + size_t(off);
    return r;
}

// A file's blocks: type -> (offset, size).
std::map<uint16_t, std::pair<size_t, size_t>> Blocks(const Bytes& b) {
    std::map<uint16_t, std::pair<size_t, size_t>> out;
    const int n = b.U16(0x10);
    for (int i = 0; i < n && i < 16; ++i) {
        const size_t e = 0x14 + 12 * size_t(i);
        const size_t off = b.U32(e + 4), size = b.U32(e + 8);
        if (b.Has(off, size)) out[b.U16(e)] = {off, size};
    }
    return out;
}

// A table of references: count, then references from the table's start.
std::vector<Ref> RefTable(const Bytes& b, size_t at) {
    std::vector<Ref> out;
    const uint32_t n = b.U32(at);
    for (uint32_t i = 0; i < n && i < 100000 && b.Has(at + 4 + 8 * size_t(i), 8); ++i)
        out.push_back(ReadRef(b, at + 4 + 8 * size_t(i), at));
    return out;
}

// ---- Waves (CWAV) --------------------------------------------------------------

struct Wave {
    int Rate = kOutRate;
    bool Loop = false;
    uint32_t LoopStart = 0, LoopEnd = 0;
    std::vector<int16_t> Samples;  // the first channel
};

void DecodeDspAdpcm(const Bytes& data, const int16_t coefs[16], uint32_t count, int16_t yn1, int16_t yn2,
                    std::vector<int16_t>& out) {
    int h1 = yn1, h2 = yn2;
    size_t p = 0;
    for (uint32_t i = 0; i < count;) {
        if (!data.Has(p, 1)) break;
        const uint8_t header = data.U8(p++);
        const int scale = 1 << (header & 0xF), c = (header >> 4) & 7;
        const int c1 = coefs[2 * c], c2 = coefs[2 * c + 1];
        for (int k = 0; k < 14 && i < count; ++k, ++i) {
            const uint8_t byte = data.U8(p + size_t(k / 2));
            int nib = k % 2 == 0 ? byte >> 4 : byte & 0xF;
            if (nib >= 8) nib -= 16;
            int64_t s = (int64_t(nib * scale) << 11) + 1024 + int64_t(c1) * h1 + int64_t(c2) * h2;
            s >>= 11;
            s = std::clamp<int64_t>(s, -32768, 32767);
            out.push_back(int16_t(s));
            h2 = h1;
            h1 = int(s);
        }
        p += 7;
    }
}

std::optional<Wave> DecodeCwav(const Bytes& b) {
    if (b.N < 0x40 || std::memcmp(b.P, "CWAV", 4) != 0) return std::nullopt;
    const auto blocks = Blocks(b);
    if (!blocks.count(0x7000) || !blocks.count(0x7001)) return std::nullopt;
    const size_t info = blocks.at(0x7000).first + 8, data = blocks.at(0x7001).first + 8;
    Wave w;
    const uint8_t encoding = b.U8(info);
    w.Loop = b.U8(info + 1) != 0;
    w.Rate = int(b.U32(info + 4));
    w.LoopStart = b.U32(info + 8);
    w.LoopEnd = b.U32(info + 12);
    const auto channels = RefTable(b, info + 0x14);
    if (channels.empty() || !channels[0].At || w.Rate < 1000 || w.Rate > 192000 || w.LoopEnd == 0 ||
        w.LoopEnd > 50'000'000)
        return std::nullopt;
    const size_t ci = *channels[0].At;
    const Ref sample = ReadRef(b, ci, data);
    if (!sample.At) return std::nullopt;
    const Bytes samples = b.Sub(*sample.At, b.N - *sample.At);
    w.Samples.reserve(std::min<size_t>(w.LoopEnd, samples.N * 2));
    if (encoding == 2) {
        const Ref adpcm = ReadRef(b, ci + 8, ci);
        if (!adpcm.At) return std::nullopt;
        int16_t coefs[16];
        for (int k = 0; k < 16; ++k) coefs[k] = b.S16(*adpcm.At + 2 * size_t(k));
        DecodeDspAdpcm(samples, coefs, w.LoopEnd, 0, 0, w.Samples);
    } else if (encoding == 1) {
        for (uint32_t i = 0; i < w.LoopEnd && samples.Has(2 * size_t(i), 2); ++i) w.Samples.push_back(samples.S16(2 * size_t(i)));
    } else if (encoding == 0) {
        for (uint32_t i = 0; i < w.LoopEnd && samples.Has(i, 1); ++i) w.Samples.push_back(int16_t(int8_t(samples.U8(i)) * 256));
    } else {
        return std::nullopt;
    }
    if (w.Samples.empty()) return std::nullopt;
    w.LoopEnd = std::min<uint32_t>(w.LoopEnd, uint32_t(w.Samples.size()));
    if (w.LoopStart >= w.LoopEnd) w.Loop = false;
    return w;
}

// The `index`th wave of a wave archive (CWAR).
std::optional<Wave> WaveFromArchive(const Bytes& warc, uint32_t index) {
    if (warc.N < 0x40 || std::memcmp(warc.P, "CWAR", 4) != 0) return std::nullopt;
    const auto blocks = Blocks(warc);
    if (!blocks.count(0x6800) || !blocks.count(0x6801)) return std::nullopt;
    const size_t info = blocks.at(0x6800).first + 8, file = blocks.at(0x6801).first + 8;
    if (index >= warc.U32(info)) return std::nullopt;
    const size_t e = info + 4 + 12 * size_t(index);
    const int32_t off = warc.S32(e + 4);
    const uint32_t size = warc.U32(e + 8);
    if (off < 0 || !warc.Has(file + size_t(off), size)) return std::nullopt;
    return DecodeCwav(warc.Sub(file + size_t(off), size));
}

// ---- The sound archive (CSAR) -------------------------------------------------

class SoundArchive {
public:
    SoundArchive() = default;
    SoundArchive(const SoundArchive&) = delete;  // its Bytes point into its own data
    SoundArchive& operator=(const SoundArchive&) = delete;
    bool Open(std::vector<uint8_t> bytes) {
        mData = std::move(bytes);
        mB = {mData.data(), mData.size()};
        if (mB.N < 0x40 || std::memcmp(mB.P, "CSAR", 4) != 0) return false;
        const auto blocks = Blocks(mB);
        if (!blocks.count(0x2000) || !blocks.count(0x2001) || !blocks.count(0x2002)) return false;
        const size_t strg = blocks.at(0x2000).first + 8, info = blocks.at(0x2001).first + 8;
        mFileBlock = blocks.at(0x2002).first + 8;
        // Names: the string table (each entry: type, offset, size from the table).
        if (const Ref t = ReadRef(mB, strg, strg); t.At) {
            const size_t tab = *t.At;
            const uint32_t n = mB.U32(tab);
            for (uint32_t i = 0; i < n && mB.Has(tab + 4 + 12 * size_t(i), 12); ++i) {
                const size_t e = tab + 4 + 12 * size_t(i);
                const size_t at = tab + mB.U32(e + 4), size = mB.U32(e + 8);
                if (!mB.Has(at, size)) {
                    mStrings.emplace_back();
                    continue;
                }
                mStrings.emplace_back(reinterpret_cast<const char*>(mB.P + at), strnlen(reinterpret_cast<const char*>(mB.P + at), size));
            }
        }
        // The info tables: sounds, sound groups, banks, wave archives,
        // groups, players, files.
        auto table = [&](int k) {
            const Ref r = ReadRef(mB, info + 8 * size_t(k), info);
            return r.At ? RefTable(mB, *r.At) : std::vector<Ref>{};
        };
        mSounds = table(0);
        mBanks = table(2);
        mWaveArchives = table(3);
        mGroups = table(4);
        mFiles = table(6);
        for (size_t i = 0; i < mSounds.size(); ++i) {
            if (!mSounds[i].At) continue;
            const size_t s = *mSounds[i].At;
            if (mB.U32(s + 0x14) & 1) {  // the first optional value: the name
                const uint32_t name = mB.U32(s + 0x18);
                if (name < mStrings.size()) mByName[mStrings[name]] = i;
            }
        }
        // Files kept only inside groups (CGRP): where each one is.
        for (const Ref& g : mGroups) {
            if (!g.At) continue;
            const Bytes group = InternalFile(mB.U32(*g.At));
            if (group.N < 0x40 || std::memcmp(group.P, "CGRP", 4) != 0) continue;
            const auto gb = Blocks(group);
            if (!gb.count(0x7800) || !gb.count(0x7801)) continue;
            const size_t ginfo = gb.at(0x7800).first + 8, gfile = gb.at(0x7801).first + 8;
            for (const Ref& item : RefTable(group, ginfo)) {
                if (!item.At) continue;
                const uint32_t id = group.U32(*item.At);
                const Ref loc = ReadRef(group, *item.At + 4, gfile);
                const uint32_t size = group.U32(*item.At + 12);
                if (loc.At && group.Has(*loc.At, size) && !mGrouped.count(id))
                    mGrouped[id] = group.Sub(*loc.At, size);
            }
        }
        return !mSounds.empty();
    }

    // An external file's name ("stream/....bcstm"), or "".
    std::string ExternalName(uint32_t id) const {
        if (id >= mFiles.size() || !mFiles[id].At) return "";
        const size_t f = *mFiles[id].At;
        const Ref loc = ReadRef(mB, f, f);
        if (loc.Type != 0x220D || !loc.At) return "";
        const char* p = reinterpret_cast<const char*>(mB.P + *loc.At);
        return std::string(p, strnlen(p, mB.N - *loc.At));
    }
    size_t SoundCount() const { return mSounds.size(); }

    Bytes File(uint32_t id) const {
        if (Bytes b = InternalFile(id); !b.Empty()) return b;
        const auto it = mGrouped.find(id);
        return it == mGrouped.end() ? Bytes{} : it->second;
    }
    std::optional<size_t> Sound(const std::string& name) const {
        const auto it = mByName.find(name);
        return it == mByName.end() ? std::nullopt : std::optional<size_t>(it->second);
    }
    const Bytes& Data() const { return mB; }
    std::optional<size_t> SoundEntry(size_t i) const { return i < mSounds.size() ? mSounds[i].At : std::nullopt; }
    // The file of bank / wave archive `index` (an item id's low 24 bits).
    Bytes BankFile(uint32_t index) const { return index < mBanks.size() && mBanks[index].At ? File(mB.U32(*mBanks[index].At)) : Bytes{}; }
    Bytes WaveArchiveFile(uint32_t index) const {
        return index < mWaveArchives.size() && mWaveArchives[index].At ? File(mB.U32(*mWaveArchives[index].At)) : Bytes{};
    }

private:
    Bytes InternalFile(uint32_t id) const {
        if (id >= mFiles.size() || !mFiles[id].At) return {};
        const size_t f = *mFiles[id].At;
        const Ref loc = ReadRef(mB, f, f);
        if (loc.Type != 0x220C || !loc.At) return {};
        const Ref in = ReadRef(mB, *loc.At, mFileBlock);
        const uint32_t size = mB.U32(*loc.At + 8);
        return in.At && mB.Has(*in.At, size) ? mB.Sub(*in.At, size) : Bytes{};
    }

    std::vector<uint8_t> mData;
    Bytes mB;
    size_t mFileBlock = 0;
    std::vector<std::string> mStrings;
    std::vector<Ref> mSounds, mBanks, mWaveArchives, mGroups, mFiles;
    std::map<std::string, size_t> mByName;
    std::map<uint32_t, Bytes> mGrouped;
};

// ---- Playing notes -------------------------------------------------------------

// The game's envelope: levels in 1/128 of 0.1 dB, updated every 160 samples.
constexpr int kEnvelopeStep = 160;
constexpr int kSilent = -92544;
int AttackRate(int a) {
    static const int kTable[19] = {0, 1, 5, 14, 26, 38, 51, 63, 73, 84, 92, 100, 109, 116, 123, 127, 132, 137, 143};
    a = std::clamp(a, 0, 127);
    return a < 109 ? 255 - a : kTable[127 - a];
}
int FallRate(int r) {
    r = std::clamp(r, 0, 127);
    if (r == 127) return 65535;
    if (r == 126) return 0x3C00;
    if (r < 50) return r * 2 + 1;
    return 0x1E00 / (126 - r);
}
int SustainLevel(int s) {
    if (s <= 0) return kSilent;
    return int(20 * std::log10(std::pow(s / 127.0, 2)) * 10 * 128);
}

struct Envelope {
    int Attack = 127, Decay = 127, Sustain = 127, Release = 127;
};

// One note on a wave, into `mix` (stereo float) from `start` (in frames).
void RenderNote(const Wave& wave, double ratio, double portaFrom, int lengthFrames, const Envelope& env, float gain,
                float pan, size_t start, std::vector<float>& mix) {
    // Pitches beyond any real note (damaged data): not played.
    if (!(ratio > 1e-3 && ratio < 64) || (portaFrom != 0 && !(portaFrom > 1e-3 && portaFrom < 64))) return;
    const int ar = AttackRate(env.Attack), dr = FallRate(env.Decay), rr = FallRate(env.Release);
    const int sl = SustainLevel(env.Sustain);
    int level = ar == 0 ? 0 : kSilent;
    enum { Attack, Decay, Sustain, Release } phase = ar == 0 ? Decay : Attack;
    double pos = 0;
    // Centre is full on both sides; to one side, the other side fades out.
    const float left = gain * std::min(1.0f, 2 * (1 - pan)), right = gain * std::min(1.0f, 2 * pan);
    const size_t frames = mix.size() / 2;
    for (size_t n = 0; start + n < frames;) {
        if (int(n) >= lengthFrames && phase != Release) phase = Release;
        switch (phase) {
        case Attack:
            level = int((int64_t(ar) * level) / 256);
            if (level > -1) level = 0, phase = Decay;
            break;
        case Decay:
            level -= dr;
            if (level <= sl) level = sl, phase = Sustain;
            break;
        case Sustain: break;
        case Release: level -= rr; break;
        }
        if (level <= kSilent) return;
        const float amp = float(std::pow(10.0, level / 128.0 / 10.0 / 20.0));
        for (int k = 0; k < kEnvelopeStep && start + n < frames; ++k, ++n) {
            // Portamento: the pitch glides in over the note's length.
            double r = ratio;
            if (portaFrom != 0 && lengthFrames > 0 && int(n) < lengthFrames)
                r = portaFrom * std::pow(ratio / portaFrom, double(n) / lengthFrames);
            size_t i = size_t(pos);
            if (wave.Loop) {
                const double span = wave.LoopEnd - wave.LoopStart;
                if (pos >= wave.LoopEnd) pos = wave.LoopStart + std::fmod(pos - wave.LoopStart, span);
                i = size_t(pos);
            } else if (i + 1 >= wave.Samples.size()) {
                return;
            }
            const double fr = pos - double(i);
            const size_t j = std::min(i + 1, wave.Samples.size() - 1);
            const float s = float(wave.Samples[i] * (1 - fr) + wave.Samples[j] * fr) * amp;
            mix[2 * (start + n)] += s * left;
            mix[2 * (start + n) + 1] += s * right;
            pos += r;
        }
    }
}

// ---- Sequences (CSEQ) on a bank (CBNK) -----------------------------------------

struct Instrument {
    const Wave* WaveData = nullptr;
    int Key = 60, Volume = 127, Pan = 64;
    float Pitch = 1;
    Envelope Env;
};

class SequenceRenderer {
public:
    SequenceRenderer(const SoundArchive& archive, Bytes seq, Bytes bank) : mArchive(archive), mSeq(seq), mBank(bank) {
        const auto sb = Blocks(seq);
        if (sb.count(0x5000)) mData = sb.at(0x5000).first + 8;
        const auto bb = Blocks(bank);
        if (bb.count(0x5800)) mBankInfo = bb.at(0x5800).first + 8;
    }

    // The sequence from `start` (an offset in its data), at `volume` (0-127).
    std::vector<int16_t> Render(uint32_t start, int volume) {
        std::vector<float> mix(size_t(kOutRate) * 3 * 2, 0.0f);
        if (!mData || !mBankInfo) return {};
        // Each track keeps its time in output frames, so a tempo change
        // applies from where it's made.
        struct Track {
            size_t Pc = 0;
            double Time = 0;
            int Program = 0, Volume = 127, Volume2 = 127, Transpose = 0, Pan = 64, PortaKey = -1;
            bool Porta = false, Condition = true;
            Envelope Env{-1, -1, -1, -1};
            std::vector<size_t> Calls;
            size_t LoopPc = 0;
            int LoopCount = -1;  // -1: no loop; 0: forever
            bool Done = false;
        };
        std::vector<Track> tracks(1);
        tracks[0].Pc = *mData + start;
        int16_t vars[32] = {};
        int tempo = 120, timebase = 48;
        auto tickFrames = [&] { return kOutRate * 60.0 / (double(std::max(1, tempo)) * std::max(1, timebase)); };
        constexpr int kMaxTicks = 48 * 120;  // a length or wait past two minutes is damaged data
        const double limit = double(kOutRate) * 3;
        int notes = 0;
        for (int guard = 0; guard < 20000 && notes < 256; ++guard) {
            size_t ti = SIZE_MAX;
            for (size_t k = 0; k < tracks.size(); ++k)
                if (!tracks[k].Done && (ti == SIZE_MAX || tracks[k].Time < tracks[ti].Time)) ti = k;
            if (ti == SIZE_MAX || tracks[ti].Time > limit) break;
            Track& t = tracks[ti];
            auto byte = [&]() -> int { return t.Pc < mSeq.N ? mSeq.P[t.Pc++] : 0xFF; };
            auto vlq = [&]() {
                int v = 0;
                for (int k = 0; k < 4; ++k) {
                    const int c = byte();
                    v = (v << 7) | (c & 0x7F);
                    if (!(c & 0x80)) break;
                }
                return v;
            };
            auto u24 = [&]() { int v = byte() << 16; v |= byte() << 8; return v | byte(); };
            auto s16 = [&]() { int v = byte() << 8; return int(int16_t(v | byte())); };
            auto random = [&](int lo, int hi) {
                if (hi < lo) std::swap(lo, hi);
                mRandom = mRandom * 1103515245 + 12345;
                return lo + int((mRandom >> 16) % uint32_t(hi - lo + 1));
            };
            int op = byte();
            // Prefixes: the next command only if the track's last test held;
            // its last argument from a variable or a random range.
            enum { Plain, FromVar, FromRandom } argument = Plain;
            bool skip = false;
            if (op == 0xA2) {
                skip = !t.Condition;
                op = byte();
            }
            if (op == 0xA0 || op == 0xA1) {
                argument = op == 0xA1 ? FromVar : FromRandom;
                op = byte();
            }
            auto last = [&](auto read) -> int {
                if (argument == FromVar) return vars[byte() & 31];
                if (argument == FromRandom) {
                    const int lo = s16(), hi = s16();
                    return random(lo, hi);
                }
                return read();
            };
            auto ticks = [&](int v) { return std::clamp(v, 0, kMaxTicks); };
            if (op < 0x80) {
                const int velocity = byte();
                const int length = ticks(last(vlq));
                if (!skip) {
                    NoteOn(t, op + t.Transpose, velocity, length, tickFrames(), volume, mix);
                    ++notes;
                    t.Time += length * tickFrames();
                }
                continue;
            }
            switch (op) {
            case 0x80: { const int v = ticks(last(vlq)); if (!skip) t.Time += v * tickFrames(); break; }
            case 0x81: { const int v = last(vlq); if (!skip) t.Program = v; break; }
            case 0x88: {
                byte();
                const int at = u24();
                if (!skip && tracks.size() < 16) {
                    Track n;
                    n.Pc = *mData + size_t(at);
                    n.Time = t.Time;
                    tracks.push_back(n);  // `t` may move: nothing more is done with it
                    continue;
                }
                break;
            }
            case 0x89: { const int at = u24(); if (!skip) t.Pc = *mData + size_t(at); break; }
            case 0x8A: {
                const int at = u24();
                if (!skip && t.Calls.size() < 8) {
                    t.Calls.push_back(t.Pc);
                    t.Pc = *mData + size_t(at);
                }
                break;
            }
            case 0xFD:
                if (!skip && !t.Calls.empty()) {
                    t.Pc = t.Calls.back();
                    t.Calls.pop_back();
                }
                break;
            case 0xD4: {  // loop start: a count (0 = forever)
                const int v = last(byte);
                if (!skip) t.LoopPc = t.Pc, t.LoopCount = v;
                break;
            }
            case 0xFC:  // loop end
                if (!skip && t.LoopCount >= 0) {
                    if (t.LoopCount == 0 || --t.LoopCount > 0) t.Pc = t.LoopPc;
                    else t.LoopCount = -1;
                }
                break;
            case 0xFE: byte(); byte(); break;
            case 0xFF: if (!skip) t.Done = true; break;
            case 0xB0: { const int v = last(byte); if (!skip && v > 0) timebase = v; break; }
            case 0xC0: { const int v = last(byte); if (!skip) t.Pan = v; break; }
            case 0xC1: { const int v = last(byte); if (!skip) t.Volume = v; break; }
            case 0xC3: { const int v = last(byte); if (!skip) t.Transpose = int8_t(v); break; }
            case 0xC9: { const int v = last(byte); if (!skip) t.PortaKey = v, t.Porta = true; break; }
            case 0xCE: { const int v = last(byte); if (!skip) t.Porta = v != 0; break; }
            case 0xD0: { const int v = last(byte); if (!skip) t.Env.Attack = v; break; }
            case 0xD1: { const int v = last(byte); if (!skip) t.Env.Decay = v; break; }
            case 0xD2: { const int v = last(byte); if (!skip) t.Env.Sustain = v; break; }
            case 0xD3: { const int v = last(byte); if (!skip) t.Env.Release = v; break; }
            case 0xD5: { const int v = last(byte); if (!skip) t.Volume2 = v; break; }
            case 0xE1: { const int v = last(s16); if (!skip && v > 0) tempo = std::min(v, 1000); break; }
            case 0xE0: case 0xE3: last(s16); break;  // modulation delay, sweep: not followed
            case 0xF0: {
                const int sub = byte();
                if (sub >= 0x80 && sub <= 0x95) {
                    const int var = byte() & 31;
                    const int v = last(s16);
                    if (skip) break;
                    int16_t& x = vars[var];
                    switch (sub) {
                    case 0x80: x = int16_t(v); break;
                    case 0x81: x = int16_t(x + v); break;
                    case 0x82: x = int16_t(x - v); break;
                    case 0x83: x = int16_t(x * v); break;
                    case 0x84: if (v) x = int16_t(x / v); break;
                    case 0x85: {
                        const int shift = std::clamp(v, -15, 15);
                        x = int16_t(shift >= 0 ? int(uint16_t(x)) << shift : x >> -shift);
                        break;
                    }
                    case 0x86: x = int16_t(v >= 0 ? random(0, v) : random(v, 0)); break;
                    case 0x87: x = int16_t(x & v); break;
                    case 0x88: x = int16_t(x | v); break;
                    case 0x89: x = int16_t(x ^ v); break;
                    case 0x8A: x = int16_t(~v); break;
                    case 0x8B: if (v) x = int16_t(x % v); break;
                    case 0x90: t.Condition = x == v; break;
                    case 0x91: t.Condition = x >= v; break;
                    case 0x92: t.Condition = x > v; break;
                    case 0x93: t.Condition = x <= v; break;
                    case 0x94: t.Condition = x < v; break;
                    case 0x95: t.Condition = x != v; break;
                    default: break;
                    }
                } else {
                    byte(); byte();  // others (user procedures): two bytes, not followed
                }
                break;
            }
            default:
                if (op >= 0xB0 && op <= 0xDF) last(byte);  // one byte: filters, sends, modulation...
                else t.Done = true;                        // unknown: stop this track
                break;
            }
            if (t.Pc >= mSeq.N) t.Done = true;
        }
        // To 16-bit, trimmed after the last sound.
        size_t lastFrame = 0;
        for (size_t i = 0; i < mix.size(); ++i)
            if (std::fabs(mix[i]) > 0.5f) lastFrame = i / 2 + 1;
        std::vector<int16_t> out(lastFrame * 2);
        for (size_t i = 0; i < out.size(); ++i) out[i] = int16_t(std::clamp(mix[i], -32768.0f, 32767.0f));
        return out;
    }

private:
    template <class Track>
    void NoteOn(const Track& t, int key, int velocity, int length, double tickFrames, int soundVolume,
                std::vector<float>& mix) {
        const std::optional<Instrument> ins = Find(t.Program, key, velocity);
        if (!ins || !ins->WaveData) return;
        Envelope env = ins->Env;
        if (t.Env.Attack >= 0) env.Attack = t.Env.Attack;
        if (t.Env.Decay >= 0) env.Decay = t.Env.Decay;
        if (t.Env.Sustain >= 0) env.Sustain = t.Env.Sustain;
        if (t.Env.Release >= 0) env.Release = t.Env.Release;
        auto sq = [](int v) { return float(v) / 127 * float(v) / 127; };
        const float gain = sq(velocity) * sq(t.Volume) * sq(t.Volume2) * sq(ins->Volume) * (soundVolume / 127.0f) *
                           kEffectsLevel;
        const double rate = double(ins->WaveData->Rate) / kOutRate * ins->Pitch;
        const double ratio = std::pow(2.0, (key - ins->Key) / 12.0) * rate;
        const double from = t.Porta && t.PortaKey >= 0 ? std::pow(2.0, (t.PortaKey - ins->Key) / 12.0) * rate : 0;
        // The note lets go a tick before its length runs out (as the game's does).
        const int frames = int(std::max(0, length - 1) * tickFrames);  // length is at most two minutes
        const float pan = std::clamp((t.Pan - 64 + ins->Pan) / 127.0f, 0.0f, 1.0f);
        RenderNote(*ins->WaveData, ratio, from, frames, env, gain, pan, size_t(std::max(0.0, t.Time)), mix);
    }

    // The bank's instrument for a program, key and velocity.
    std::optional<Instrument> Find(int program, int key, int velocity) {
        if (!mInstrumentsRead) {
            mInstrumentsRead = true;
            if (const Ref r = ReadRef(mBank, *mBankInfo + 8, *mBankInfo); r.At) mInstruments = RefTable(mBank, *r.At);
        }
        const auto& table = mInstruments;
        if (program < 0 || size_t(program) >= table.size() || table[size_t(program)].Type != 0x5900 ||
            !table[size_t(program)].At)
            return std::nullopt;
        // Key region, then velocity region: direct, by ranges or by index.
        auto pick = [&](size_t at, int value) -> std::optional<size_t> {
            const Ref r = ReadRef(mBank, at, at);
            if (!r.At) return std::nullopt;
            const size_t q = *r.At;
            if (r.Type == 0x6000) {
                const Ref in = ReadRef(mBank, q, q);
                return in.At;
            }
            if (r.Type == 0x6001) {
                const int n = mBank.U8(q);
                const size_t refs = q + 4 + size_t((n + 3) & ~3);
                for (int i = 0; i < n; ++i)
                    if (value <= mBank.U8(q + 4 + size_t(i))) return ReadRef(mBank, refs + 8 * size_t(i), q).At;
                return std::nullopt;
            }
            if (r.Type == 0x6002) {
                const int lo = mBank.U8(q), hi = mBank.U8(q + 1);
                const int i = std::clamp(value, lo, hi) - lo;
                return ReadRef(mBank, q + 4 + 8 * size_t(i), q).At;
            }
            return std::nullopt;
        };
        const auto keyRegion = pick(*table[size_t(program)].At, key);
        if (!keyRegion) return std::nullopt;
        const auto velRegion = pick(*keyRegion, velocity);
        if (!velRegion) return std::nullopt;
        const size_t v = *velRegion;
        Instrument ins;
        const uint32_t waveId = mBank.U32(v), flags = mBank.U32(v + 4);
        size_t q = v + 8;
        if (flags & 1) ins.Key = mBank.U8(q), q += 4;
        if (flags & 2) ins.Volume = mBank.U8(q), q += 4;
        if (flags & 4) ins.Pan = mBank.U8(q), q += 4;
        if (flags & 8) ins.Pitch = mBank.F32(q), q += 4;
        if (flags & 0x10) q += 4;
        if (flags & 0x200) {
            // An offset from the region to a reference to the envelope
            // (attack, decay, sustain, hold, release).
            const size_t a = v + mBank.U32(q);
            const Ref e = ReadRef(mBank, a, a);
            if (e.At) ins.Env = {mBank.U8(*e.At), mBank.U8(*e.At + 1), mBank.U8(*e.At + 2), mBank.U8(*e.At + 4)};
        }
        if (!(ins.Pitch > 0.01f && ins.Pitch < 100)) ins.Pitch = 1;
        // The wave: the bank's wave id table, (wave archive, index).
        const Ref ids = ReadRef(mBank, *mBankInfo, *mBankInfo);
        if (!ids.At || waveId >= mBank.U32(*ids.At)) return std::nullopt;
        const size_t e = *ids.At + 4 + 8 * size_t(waveId);
        ins.WaveData = WaveAt(mBank.U32(e) & 0xFFFFFF, mBank.U32(e + 4));
        return ins;
    }

    const Wave* WaveAt(uint32_t archive, uint32_t index) {
        const uint64_t key = uint64_t(archive) << 32 | index;
        auto it = mWaves.find(key);
        if (it == mWaves.end()) it = mWaves.emplace(key, WaveFromArchive(mArchive.WaveArchiveFile(archive), index)).first;
        return it->second ? &*it->second : nullptr;
    }

    const SoundArchive& mArchive;
    Bytes mSeq, mBank;
    std::optional<size_t> mData, mBankInfo;
    std::map<uint64_t, std::optional<Wave>> mWaves;
    std::vector<Ref> mInstruments;  // the bank's instrument table, read once
    bool mInstrumentsRead = false;
    uint32_t mRandom = 12345;
};

// A wave sound: the CWSD's sound `index`, its first note's wave played once.
std::vector<int16_t> RenderWaveSound(const SoundArchive& archive, Bytes wsd, uint32_t index, int volume) {
    const auto blocks = Blocks(wsd);
    if (!blocks.count(0x6800)) return {};
    const size_t info = blocks.at(0x6800).first + 8;
    const Ref ids = ReadRef(wsd, info, info), sounds = ReadRef(wsd, info + 8, info);
    if (!ids.At || !sounds.At) return {};
    const auto table = RefTable(wsd, *sounds.At);
    if (index >= table.size() || !table[index].At) return {};
    const size_t d = *table[index].At;
    const Ref notes = ReadRef(wsd, d + 16, d);
    if (!notes.At) return {};
    const auto noteTable = RefTable(wsd, *notes.At);
    if (noteTable.empty() || !noteTable[0].At) return {};
    const uint32_t waveId = wsd.U32(*noteTable[0].At);
    if (waveId >= wsd.U32(*ids.At)) return {};
    const size_t e = *ids.At + 4 + 8 * size_t(waveId);
    const auto wave = WaveFromArchive(archive.WaveArchiveFile(wsd.U32(e) & 0xFFFFFF), wsd.U32(e + 4));
    if (!wave) return {};
    std::vector<float> mix(size_t(kOutRate) * 4 * 2, 0.0f);
    const int frames = int(double(wave->Samples.size()) * kOutRate / wave->Rate);
    RenderNote(*wave, double(wave->Rate) / kOutRate, 0, frames, Envelope{}, volume / 127.0f * kEffectsLevel, 0.5f, 0, mix);
    size_t lastFrame = 0;
    for (size_t i = 0; i < mix.size(); ++i)
        if (std::fabs(mix[i]) > 0.5f) lastFrame = i / 2 + 1;
    std::vector<int16_t> out(lastFrame * 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = int16_t(std::clamp(mix[i], -32768.0f, 32767.0f));
    return out;
}

}  // namespace

// ---- Music streams (CSTM) ---------------------------------------------------------

// A stream being played from the RomFS: decoded a block at a time.
struct GameSound::Stream {
    RomFsPatcher* RomFs = nullptr;
    uint64_t FileOffset = 0, FileSize = 0;
    int Channels = 0, Rate = kOutRate;
    bool Loop = false;
    uint32_t LoopStart = 0, Frames = 0, BlockCount = 0, BlockSize = 0, BlockFrames = 0, LastBlockSize = 0,
             LastBlockFrames = 0, LastBlockPadded = 0;
    size_t DataAt = 0, SeekAt = 0;
    std::vector<std::array<int16_t, 16>> Coefs;
    // The block being played: decoded per channel.
    uint32_t Block = 0;
    std::vector<std::vector<int16_t>> Decoded;
    double Position = 0;  // in the block, in the stream's frames
    float Fade = 0, FadeTarget = 1;
    float Gain = 1;  // the game's volume for this stream
    bool Finished = false;

    bool Open(RomFsPatcher& romfs, uint64_t offset, uint64_t size) {
        RomFs = &romfs, FileOffset = offset, FileSize = size;
        const std::vector<uint8_t> head = romfs.Read(offset, std::min<uint64_t>(size, 0x1000));
        const Bytes b{head.data(), head.size()};
        if (b.N < 0x40 || std::memcmp(b.P, "CSTM", 4) != 0) return false;
        const int n = b.U16(0x10);
        size_t info = 0, seek = 0, data = 0;
        for (int i = 0; i < n && i < 8; ++i) {
            const size_t e = 0x14 + 12 * size_t(i);
            const uint16_t type = b.U16(e);
            const size_t off = b.U32(e + 4);
            if (type == 0x4000) info = off + 8;
            if (type == 0x4001) seek = off + 8;
            if (type == 0x4002) data = off + 8;
        }
        if (!info || !data || !b.Has(info, 0x60)) return false;
        const Ref streamInfo = ReadRef(b, info, info), channelTable = ReadRef(b, info + 16, info);
        if (!streamInfo.At || !channelTable.At) return false;
        const size_t s = *streamInfo.At;
        if (b.U8(s) != 2) return false;  // DSP ADPCM only
        Loop = b.U8(s + 1) != 0;
        Channels = b.U8(s + 2);
        Rate = int(b.U32(s + 4));
        LoopStart = b.U32(s + 8);
        Frames = b.U32(s + 12);
        BlockCount = b.U32(s + 16);
        BlockSize = b.U32(s + 20);
        BlockFrames = b.U32(s + 24);
        LastBlockSize = b.U32(s + 28);
        LastBlockFrames = b.U32(s + 32);
        LastBlockPadded = b.U32(s + 36);
        const Ref sampleData = ReadRef(b, s + 0x30, data);
        DataAt = sampleData.At ? *sampleData.At : data + 0x18;
        SeekAt = seek;
        if (Channels < 1 || Channels > 16 || Rate < 8000 || Rate > 192000 || BlockSize == 0 || BlockSize > 0x10000 ||
            BlockFrames < 2 || BlockFrames > BlockSize * 2 || BlockCount == 0 || LastBlockSize > BlockSize ||
            LastBlockPadded > BlockSize || LastBlockFrames > BlockFrames)
            return false;
        for (const Ref& c : RefTable(b, *channelTable.At)) {
            if (!c.At) return false;
            const Ref adpcm = ReadRef(b, *c.At, *c.At);
            if (!adpcm.At) return false;
            std::array<int16_t, 16> k{};
            for (int i = 0; i < 16; ++i) k[size_t(i)] = b.S16(*adpcm.At + 2 * size_t(i));
            Coefs.push_back(k);
        }
        return int(Coefs.size()) == Channels;
    }

    // Decodes block `block` of the channels played (the first two).
    bool Load(uint32_t block) {
        if (block >= BlockCount) return false;
        Block = block;
        const bool lastBlock = block + 1 == BlockCount;
        const uint32_t size = lastBlock ? LastBlockSize : BlockSize;
        const uint32_t frames = lastBlock ? LastBlockFrames : BlockFrames;
        const int used = std::min(Channels, 2);
        Decoded.assign(size_t(used), {});
        for (int c = 0; c < used; ++c) {
            // The last block's channels are spaced by its padded size.
            const uint64_t at = DataAt + uint64_t(block) * uint64_t(Channels) * BlockSize +
                                uint64_t(c) * (lastBlock ? LastBlockPadded : BlockSize);
            if (at > FileSize || size > FileSize - at) return false;
            const std::vector<uint8_t> raw = RomFs->Read(FileOffset + at, size);
            // The decoder's history at the block's start (the SEEK block).
            int16_t yn1 = 0, yn2 = 0;
            if (SeekAt) {
                const std::vector<uint8_t> h =
                    RomFs->Read(FileOffset + SeekAt + (uint64_t(block) * uint64_t(Channels) + uint64_t(c)) * 4, 4);
                if (h.size() == 4) yn1 = int16_t(h[0] | h[1] << 8), yn2 = int16_t(h[2] | h[3] << 8);
            }
            DecodeDspAdpcm(Bytes{raw.data(), raw.size()}, Coefs[size_t(c)].data(), frames, yn1, yn2, Decoded[size_t(c)]);
        }
        // The channels the same length (a short read pads with silence).
        for (auto& d : Decoded) d.resize(frames, 0);
        return frames >= 2;
    }

    // Adds `frames` frames to `out` (stereo float) at `gain`.
    void Mix(float* out, size_t frames, float gain) {
        const double step = double(Rate) / kOutRate;
        for (size_t n = 0; n < frames && !Finished; ++n) {
            size_t i = size_t(Position);
            if (Decoded.empty() || i + 1 >= Decoded[0].size()) {
                // On to the next block (or back to the loop's start).
                const double over = Position - double(Decoded.empty() ? 0 : Decoded[0].size());
                uint32_t next = Block + 1;
                double into = std::max(0.0, over);
                if (next >= BlockCount) {
                    if (!Loop) {
                        Finished = true;
                        break;
                    }
                    next = LoopStart / BlockFrames;
                    into = LoopStart % BlockFrames;
                }
                if (!Load(next)) {
                    Finished = true;
                    break;
                }
                Position = into;
                i = size_t(Position);
                if (i + 1 >= Decoded[0].size()) Position = 0, i = 0;
            }
            const double fr = Position - double(i);
            const auto& l = Decoded[0];
            const auto& r = Decoded.size() > 1 ? Decoded[1] : Decoded[0];
            const float sl = float(l[i] * (1 - fr) + l[i + 1] * fr), sr = float(r[i] * (1 - fr) + r[i + 1] * fr);
            // Fades: in over 0.3 s; out over 0.15 s, quickly, as the game's
            // own copy of the track comes back underneath.
            if (Fade < FadeTarget) Fade = std::min(FadeTarget, Fade + 1.0f / (0.3f * kOutRate));
            else if (Fade > FadeTarget) Fade = std::max(FadeTarget, Fade - 1.0f / (0.15f * kOutRate));
            out[2 * n] += sl * gain * Gain * Fade;
            out[2 * n + 1] += sr * gain * Gain * Fade;
            Position += step;
        }
        if (FadeTarget == 0 && Fade == 0) Finished = true;
    }
};

// ---- GameSound ---------------------------------------------------------------------

GameSound::GameSound() = default;
GameSound::~GameSound() = default;

std::string GameSound::Load(RomFsPatcher& romfs) {
    mRomFs = &romfs;
    const auto where = romfs.Find("World/Sound/Jack.bcsar");
    if (!where) return "sounds: no sound archive in the RomFS";
    SoundArchive archive;
    if (!archive.Open(romfs.Read(where->first, where->second))) return "sounds: the sound archive couldn't be read";

    struct Want {
        MenuSound Sound;
        const char* Name;
    };
    static const Want kWanted[] = {
        {MenuSound::PauseIn, "SE_S_PAUSE_IN"},
        {MenuSound::PauseOut, "SE_S_PAUSE_OUT"},
        {MenuSound::Cursor, "SE_S_SELECT"},
        {MenuSound::GearCursor, "SE_S_COLECT_SELECT"},
        {MenuSound::Tab, "SE_S_DECIDE_Gm_CategoryBtn_L_Item_00"},
        {MenuSound::Decide, "SE_S_DECIDE_S"},
        {MenuSound::DecideLong, "SE_S_DECIDE_L"},
        {MenuSound::Cancel, "SE_S_CANCEL"},
        {MenuSound::Equip, "SE_S_ITEM_SET_BUTTON"},
        {MenuSound::NotAllowed, "SE_S_NG"},
        {MenuSound::ZoomIn, "SE_S_MAP_ZOOM_IN_DECIDE"},
        {MenuSound::ZoomOut, "SE_S_MAP_ZOOM_OUT_DECIDE"},
        {MenuSound::WorldChange, "SE_S_MAP_CHANGE_START"},
    };
    const Bytes& b = archive.Data();
    int rendered = 0;
    std::string missing;
    for (const Want& w : kWanted) {
        std::vector<int16_t> pcm;
        if (const auto index = archive.Sound(w.Name); index) {
            if (const auto entry = archive.SoundEntry(*index); entry) {
                // Sound info: file, player, volume, then the kind's own info.
                const size_t s = *entry;
                const uint32_t file = b.U32(s);
                const int volume = b.U8(s + 8);
                const Ref detail = ReadRef(b, s + 0xC, s);
                if (detail.At && detail.Type == 0x2203) {  // a sequence on a bank
                    const size_t d = *detail.At;
                    const Ref banks = ReadRef(b, d, d);
                    const uint32_t start = b.U32(d + 0x10);
                    if (banks.At && b.U32(*banks.At) > 0) {
                        SequenceRenderer seq(archive, archive.File(file),
                                             archive.BankFile(b.U32(*banks.At + 4) & 0xFFFFFF));
                        pcm = seq.Render(start, volume);
                    }
                } else if (detail.At && detail.Type == 0x2202) {  // a wave sound
                    pcm = RenderWaveSound(archive, archive.File(file), b.U32(*detail.At), volume);
                }
            }
        }
        if (pcm.empty()) missing += std::string(missing.empty() ? "" : ", ") + w.Name;
        else ++rendered;
        mEffects[size_t(w.Sound)] = std::move(pcm);
    }

    // The music streams' places, for following the game's reads, and the
    // volume the game plays each at (its stream sounds' volume, of 127).
    std::map<std::string, int> volumes;
    for (size_t i = 0; i < archive.SoundCount(); ++i) {
        const auto entry = archive.SoundEntry(i);
        if (!entry || ReadRef(b, *entry + 0xC, *entry).Type != 0x2201) continue;
        const std::string name = archive.ExternalName(b.U32(*entry));
        if (!name.empty()) volumes.emplace("World/Sound/" + name, b.U8(*entry + 8));
    }
    for (const std::string& name : romfs.FilesUnder("World/Sound/stream/")) {
        if (const auto f = romfs.Find(name); f) {
            const auto v = volumes.find(name);
            mStreamFiles.push_back({f->first, f->second, name, v == volumes.end() ? 64 : v->second});
        }
    }
    std::sort(mStreamFiles.begin(), mStreamFiles.end(),
              [](const StreamFile& a, const StreamFile& b) { return a.Offset < b.Offset; });
    mLoaded = rendered > 0;
    return "sounds: " + std::to_string(rendered) + " menu sounds from the game's sound archive, " +
           std::to_string(mStreamFiles.size()) + " music streams" + (missing.empty() ? "" : " (missing: " + missing + ")");
}

void GameSound::NoteRead(uint64_t offset, uint64_t size) {
    if (mStreamFiles.empty() || size == 0) return;
    ++mReads;
    auto it = std::upper_bound(mStreamFiles.begin(), mStreamFiles.end(), offset,
                               [](uint64_t o, const StreamFile& f) { return o < f.Offset; });
    if (it == mStreamFiles.begin()) return;
    --it;
    if (offset >= it->Offset + it->Size) return;
    it->LastRead = offset + size - it->Offset;
    it->ReadSerial = mReads;
    it->ReadTime = std::chrono::steady_clock::now();
}

std::string GameSound::CurrentStream() const {
    const StreamFile* best = nullptr;
    for (const auto& f : mStreamFiles)
        if (f.ReadSerial && (!best || f.ReadSerial > best->ReadSerial)) best = &f;
    return best ? best->Name : "";
}

void GameSound::Play(MenuSound sound) {
    const auto& pcm = mEffects[size_t(sound)];
    if (pcm.empty()) return;
    // The same sound again starts over rather than piling up.
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(), [&](const Voice& v) { return v.Samples == &pcm; }),
                  mVoices.end());
    if (mVoices.size() >= 8) mVoices.erase(mVoices.begin());
    mVoices.push_back({&pcm, 0});
}

void GameSound::StartMusic() {
    // The stream the game read last, if it read it lately: a track that
    // ended long ago isn't playing any more.
    const StreamFile* best = nullptr;
    for (const auto& f : mStreamFiles)
        if (f.ReadSerial && (!best || f.ReadSerial > best->ReadSerial)) best = &f;
    const auto now = std::chrono::steady_clock::now();
    if (!best || !mRomFs || now - best->ReadTime > std::chrono::seconds(20)) return;
    // Still fading out from the last time: just bring it back.
    if (mMusic && mMusic->FileOffset == best->Offset && !mMusic->Finished) {
        mMusic->FadeTarget = 1;
        return;
    }
    auto stream = std::make_unique<Stream>();
    if (!stream->Open(*mRomFs, best->Offset, best->Size)) return;
    // The game reads a stream a few blocks ahead of what it plays: start
    // about two blocks before the last one it read.
    const uint64_t block = best->LastRead > stream->DataAt
                               ? (best->LastRead - stream->DataAt) / (uint64_t(stream->BlockSize) * stream->Channels)
                               : 0;
    const uint32_t from = uint32_t(block >= 2 ? block - 2 : 0);
    if (!stream->Load(std::min(from, stream->BlockCount - 1))) return;
    stream->Fade = 0;
    stream->FadeTarget = 1;
    stream->Gain = best->Volume / 127.0f;
    mMusic = std::move(stream);
}

void GameSound::StopMusic() {
    if (mMusic) mMusic->FadeTarget = 0;
}

void GameSound::Mix(int16_t* samples, size_t frames, float effectsGain, float musicGain) {
    if (mVoices.empty() && !mMusic) return;
    std::vector<float>& mix = mMixBuffer;
    mix.assign(frames * 2, 0.0f);
    for (auto& v : mVoices) {
        const size_t n = std::min(frames * 2, v.Samples->size() - v.Position);
        for (size_t i = 0; i < n; ++i) mix[i] += (*v.Samples)[v.Position + i] * effectsGain;
        v.Position += n;
    }
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(),
                                 [](const Voice& v) { return v.Position >= v.Samples->size(); }),
                  mVoices.end());
    if (mMusic) {
        mMusic->Mix(mix.data(), frames, musicGain);
        if (mMusic->Finished) mMusic.reset();
    }
    for (size_t i = 0; i < frames * 2; ++i)
        samples[i] = int16_t(std::clamp(float(samples[i]) + mix[i], -32768.0f, 32767.0f));
}

}  // namespace albw
