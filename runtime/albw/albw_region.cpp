// See albw_region.h.
#include "albw_region.h"

#include "albw_interp.h"
#include "oot3d_native_a32_memory.h"
#include "oot3d_native_compiled_functions.h"
#include "oot3d_native_whole_aot_runtime.h"

namespace albw {

namespace {

#include "albw_region_tables.inc"

// Game addresses per region, found with tools/region/translate.py (every code
// reference to the USA address, mapped across, agrees).  EUR keeps its data
// where USA has it; only its code moved.
constexpr RegionInfo kRegions[] = {
    {GameRegion::Usa, "usa", "USA", 'E', "00040000000EC300",
     "f1fb7b5a601c89b8f7bd35b05c0ec5399e67af59ddd67ae0d36d91575ff7778f", 0b100110, 1, 1, "US_",
     0x007142C8, 0x006F1690, 0x006F6FFC, 0x0070FB60, 0x006D1A88, 0x00709DF8, 0x0070C8E0, 0x0070B728, 0x00693000, kThumbUsa},
    {GameRegion::Eur, "eur", "European", 'P', "00040000000EC400",
     "3c9c605be4d0788702b11e4da2a17a7fa8552147d0800f2e3da5916fa2e98b5e", 0b111110, 1, 2, "EU_",
     0x007142C8, 0x006F1690, 0x006F6FFC, 0x0070FB60, 0x006D1A88, 0x00709DF8, 0x0070C8E0, 0x0070B728, 0x00693000, kThumbEur},
    {GameRegion::Kor, "kor", "Korean", 'K', "0004000000115800",
     "b7cd156aab9ffa8fa2cd12e81684a9bdf0a69aea5498303db882ca70064aabb9", 1 << 7, 7, 5, "KR_",
     0x007142F8, 0x006F1690, 0x006F6FFC, 0x0070FB60, 0x006D1A88, 0x00709DF8, 0x0070C8E0, 0x0070B728, 0x00693000, kThumbKor},
    {GameRegion::Jpn, "jpn", "Japanese", 'J', "00040000000EC200",
     "ba7e08facfbff52e9f02ab2c2e7cb5948f5d5304d7edaedd3b38b2b603351cdd", 1 << 0, 0, 0, "JP_",
     0x007162D0, 0x006F3704, 0x006F9070, 0x00711B68, 0x006D3AEC, 0x0070BDF8, 0x0070E8E0, 0x0070D728, 0x00695000, kThumbJpn},
};

const RegionInfo* gActive = &kRegions[0];

}  // namespace

const RegionInfo& ActiveRegion() noexcept { return *gActive; }

const RegionInfo* RegionForProductLetter(char letter) noexcept {
    for (const auto& r : kRegions)
        if (r.ProductLetter == letter) return &r;
    return nullptr;
}

const RegionInfo* RegionForKey(const std::string& key) noexcept {
    for (const auto& r : kRegions)
        if (key == r.Key) return &r;
    return nullptr;
}

const RegionInfo* RegionForCodeSha256(const std::string& sha256) noexcept {
    for (const auto& r : kRegions)
        if (*r.CodeSha256 && sha256 == r.CodeSha256) return &r;
    return nullptr;
}

std::string IncludedRegionNames() {
    std::string out;
    for (const auto& r : kRegions) {
        if (!RegionIncluded(r.Region)) continue;
        if (!out.empty()) out += ", ";
        out += r.Name;
    }
    return out;
}

}  // namespace albw

// ---- Each region's generated code -------------------------------------------
// tools/prepare.py --suffix <region> names each copy's entry points
// ExecuteOot3dWholeAotFunction_<region> and Oot3dWholeAotEntryPoints_<region>;
// the unsuffixed names below forward to the active region's.

namespace Oot3dNativeGame {

#define ALBW_REGION_DECLARE(R)                                                                              \
    bool ExecuteOot3dWholeAotFunction_##R(                                                                  \
        uint32_t pc, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,                        \
        oot3d::recomp::a32::ExecutionResult* result, Oot3dWholeAotStats* stats,                             \
        Oot3dWholeAotExternalCall externalCall, uint32_t blockBudget, uint32_t* blocksConsumed,             \
        oot3d::recomp::a32::BlockEntryCallback blockEntry, void* blockEntryUser, const uint32_t* blockEntryPcs, \
        size_t blockEntryPcCount, const Oot3dAotBlockEntryFilter* blockEntryFilter, bool skipFirstBlockEntry,  \
        uint32_t stopPc);                                                                                   \
    std::span<const uint32_t> Oot3dWholeAotEntryPoints_##R() noexcept;

#ifdef ALBW_REGION_USA
ALBW_REGION_DECLARE(usa)
#endif
#ifdef ALBW_REGION_EUR
ALBW_REGION_DECLARE(eur)
#endif
#ifdef ALBW_REGION_KOR
ALBW_REGION_DECLARE(kor)
#endif
#ifdef ALBW_REGION_JPN
ALBW_REGION_DECLARE(jpn)
#endif

namespace {

using ExecuteFn = bool (*)(
    uint32_t, oot3d::recomp::a32::GuestState&, NativeA32Memory&, oot3d::recomp::a32::ExecutionResult*,
    Oot3dWholeAotStats*, Oot3dWholeAotExternalCall, uint32_t, uint32_t*, oot3d::recomp::a32::BlockEntryCallback,
    void*, const uint32_t*, size_t, const Oot3dAotBlockEntryFilter*, bool, uint32_t);
using EntryPointsFn = std::span<const uint32_t> (*)() noexcept;

struct RegionCode {
    ExecuteFn Execute = nullptr;
    EntryPointsFn EntryPoints = nullptr;
};

RegionCode CodeFor(albw::GameRegion region) noexcept {
    switch (region) {
#ifdef ALBW_REGION_USA
    case albw::GameRegion::Usa: return {&ExecuteOot3dWholeAotFunction_usa, &Oot3dWholeAotEntryPoints_usa};
#endif
#ifdef ALBW_REGION_EUR
    case albw::GameRegion::Eur: return {&ExecuteOot3dWholeAotFunction_eur, &Oot3dWholeAotEntryPoints_eur};
#endif
#ifdef ALBW_REGION_KOR
    case albw::GameRegion::Kor: return {&ExecuteOot3dWholeAotFunction_kor, &Oot3dWholeAotEntryPoints_kor};
#endif
#ifdef ALBW_REGION_JPN
    case albw::GameRegion::Jpn: return {&ExecuteOot3dWholeAotFunction_jpn, &Oot3dWholeAotEntryPoints_jpn};
#endif
    default: return {};
    }
}

RegionCode gCode = CodeFor(albw::GameRegion::Usa);

}  // namespace

bool ExecuteOot3dWholeAotFunction(
    uint32_t pc, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    oot3d::recomp::a32::ExecutionResult* result, Oot3dWholeAotStats* stats,
    Oot3dWholeAotExternalCall externalCall, uint32_t blockBudget, uint32_t* blocksConsumed,
    oot3d::recomp::a32::BlockEntryCallback blockEntry, void* blockEntryUser, const uint32_t* blockEntryPcs,
    size_t blockEntryPcCount, const Oot3dAotBlockEntryFilter* blockEntryFilter, bool skipFirstBlockEntry,
    uint32_t stopPc) {
    if (!gCode.Execute) return false;
    return gCode.Execute(pc, state, memory, result, stats, externalCall, blockBudget, blocksConsumed, blockEntry,
                         blockEntryUser, blockEntryPcs, blockEntryPcCount, blockEntryFilter, skipFirstBlockEntry,
                         stopPc);
}

std::span<const uint32_t> Oot3dWholeAotEntryPoints() noexcept {
    return gCode.EntryPoints ? gCode.EntryPoints() : std::span<const uint32_t>();
}

}  // namespace Oot3dNativeGame

namespace albw {

bool RegionIncluded(GameRegion region) noexcept { return Oot3dNativeGame::CodeFor(region).Execute != nullptr; }

bool SetActiveRegion(GameRegion region) noexcept {
    const auto code = Oot3dNativeGame::CodeFor(region);
    if (!code.Execute) return false;
    Oot3dNativeGame::gCode = code;
    for (const auto& r : kRegions)
        if (r.Region == region) gActive = &r;
    SetExternalRegions(gActive->Thumb);
    return true;
}

}  // namespace albw
