// See albw_session.h.
#include "albw_session.h"

#include "albw_font.h"

#include "albw_region.h"
#include "albw_utf8.h"

#include <cstdlib>

#include "albw_interp.h"
#include "oot3d_native_a32_dsp_memory_adapter.h"
#include "oot3d_native_whole_aot_runtime.h"

#include <nlohmann/json.hpp>
#include <zstd.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace Oot3dNativeGame {
Oot3dWholeAotStats AlbwWholeAotStats() noexcept;
}

namespace albw {

using namespace Oot3dNativeGame;

namespace {

const char* RunKindName(NativeA32ProcessRunKind kind) {
    switch (kind) {
    case NativeA32ProcessRunKind::Yielded: return "yielded";
    case NativeA32ProcessRunKind::Waiting: return "waiting";
    case NativeA32ProcessRunKind::Terminated: return "terminated";
    case NativeA32ProcessRunKind::Faulted: return "faulted";
    }
    return "?";
}

const char* ThreadStatusName(NativeA32ThreadStatus status) {
    switch (status) {
    case NativeA32ThreadStatus::Empty: return "empty";
    case NativeA32ThreadStatus::Ready: return "ready";
    case NativeA32ThreadStatus::Running: return "running";
    case NativeA32ThreadStatus::Waiting: return "waiting";
    case NativeA32ThreadStatus::Terminated: return "terminated";
    case NativeA32ThreadStatus::Faulted: return "faulted";
    }
    return "?";
}

}  // namespace

uint32_t ButtonBit(const std::string& name) {
    static const std::pair<const char*, uint32_t> map[] = {
        {"a", 1U << 0},     {"b", 1U << 1},    {"select", 1U << 2}, {"start", 1U << 3},
        {"right", 1U << 4}, {"left", 1U << 5}, {"up", 1U << 6},     {"down", 1U << 7},
        {"r", 1U << 8},     {"l", 1U << 9},    {"x", 1U << 10},     {"y", 1U << 11},
        {"zl", 1U << 14},   {"zr", 1U << 15},
    };
    for (const auto& [n, bit] : map)
        if (name == n) return bit;
    return 0;
}

Session::Session(const SessionOptions& options, const GpuFactory& makeGpu) {
    std::string error;
    mManifest = LoadNativeA32ProcessImageManifest(options.ManifestPath, &error);
    if (!mManifest) throw std::runtime_error("manifest: " + error);
    // The region whose recompiled code matches this code.bin.
    const RegionInfo* region = RegionForCodeSha256(mManifest->CodeBinSha256);
    if (!region) throw std::runtime_error("this game data isn't from a version of A Link Between Worlds the port knows");
    if (!SetActiveRegion(region->Region))
        throw std::runtime_error(std::string("this build doesn't include the ") + region->Name +
                                 " version of the game (it has: " + IncludedRegionNames() + ")");
    std::fprintf(stderr, "[albw] %s version (%s)\n", region->Name, region->TitleId);
    // A language this copy of the game doesn't have: its usual one.
    GameLanguage language = options.Language;
    if (!(region->Languages & (1U << static_cast<unsigned>(language))))
        language = static_cast<GameLanguage>(region->DefaultLanguage);
    NativeA32CtrHostConfig config{
        mManifest->ResourceLimitValues, mManifest->ResourceCurrentValues,
        mManifest->LinearHeapBaseAddress, mManifest->LinearHeapSize,
        mManifest->HeapBaseAddress, mManifest->HeapSize,
        mManifest->RomFsImagePath, mManifest->RomFsImageOffset, mManifest->RomFsImageSize,
    };
    config.SaveDataDirectory = options.SaveDir;
    config.AlbwExeFsDirectory = std::filesystem::absolute(options.ManifestPath).parent_path();
    config.SystemRegion = region->SystemRegion;
    config.SystemLanguage = static_cast<uint8_t>(language);
    config.RetainFullSvcHistory = options.TraceSvcs;
    config.AlbwKeyboard = options.Keyboard;
    {
        // Game data changed as it's read (the dump is never modified): the
        // single-screen HUD layout and the messages about the Touch Screen.
        auto patcher = std::make_shared<RomFsPatcher>();
        std::string patchError;
        if (patcher->Open(mManifest->RomFsImagePath, mManifest->RomFsImageOffset, mManifest->RomFsImageSize,
                          &patchError)) {
            if (options.HudPlaces || options.HideHearts || options.HideEnergy)
                std::fprintf(stderr, "[albw] %s\n",
                             AddHudLayoutPatches(*patcher, options.HudPlaces ? &*options.HudPlaces : nullptr,
                                                 options.HideHearts, options.HideEnergy)
                                 .c_str());
            // The game's own words for the port's menus, read before the text
            // patch replaces the archive they're in.
            if (options.HudArt)
                std::fprintf(stderr, "[albw] %s\n",
                             mText.Load(*patcher, TextFolder(language) + "/LanguageBoot.szs",
                                        {"is_", "cl_", "L_Item_00_T_Btn_00", "L_Collect_00_T_Btn_00", "Cancel", "OK", "loc_name_",
                                         "cmn_TelephoneCall_"}).c_str());
            if (options.TextPatch) std::fprintf(stderr, "[albw] %s\n", AddTextPatches(*patcher, language).c_str());
            if (options.Font != TextFont::Game || options.Icons.Use) {
                // The Japanese and Korean fonts are mostly kana, kanji and
                // hangul, which the built-in RocknRoll subset doesn't have
                // (and their many sheets, enlarged, would take a lot of
                // video memory just for the button icons).
                const std::string prefix = region->TextPrefix;
                if (prefix == "US_" || prefix == "EU_") {
                    std::string report;
                    mFont = BuildFontReplacement(*patcher, prefix.substr(0, 2), options.Font, &report, options.Icons);
                    // ALBW_DUMP_FONT=<file.pgm>: the first sheet's alpha (checking the icons).
                    if (const char* dump = std::getenv("ALBW_DUMP_FONT"); dump && !mFont.Sheets.empty()) {
                        const auto& sheet = mFont.Sheets.front();
                        if (FILE* f = OpenFile(dump, "wb")) {
                            std::fprintf(f, "P5\n%u %u\n255\n", sheet.Width, sheet.Height);
                            for (uint32_t y = 0; y < sheet.Height; ++y)  // stored bottom row first
                                for (uint32_t x = 0; x < sheet.Width; ++x)
                                    std::fputc(sheet.Rgba[(size_t(sheet.Height - 1 - y) * sheet.Width + x) * 4 + 3], f);
                            std::fclose(f);
                        }
                    }
                    std::fprintf(stderr, "[albw] %s\n", report.c_str());
                } else {
                    std::fprintf(stderr, "[albw] text font: kept the game's (not for this version)\n");
                }
            }
            if (options.HudArt) {
                UiArtList list = options.HudArt();
                list.Characters = mText.Characters();  // the game text's letters, for the menus' lettering
                list.GameFontFolder = std::string(region->TextPrefix).substr(0, 2);
                std::fprintf(stderr, "[albw] %s\n", mDungeons.Load(*patcher, list).c_str());
                std::fprintf(stderr, "[albw] %s\n", mArt.Build(*patcher, list).c_str());
            }
            mRomFs = patcher;
            std::fprintf(stderr, "[albw] %s\n", mSound.Load(*patcher).c_str());
            if (patcher->PatchCount() || mSound.Loaded()) {
                GameSound* sound = mSound.Loaded() ? &mSound : nullptr;
                config.AlbwRomFsReadHook = [patcher, sound](uint64_t offset, std::span<uint8_t> bytes) {
                    patcher->Apply(offset, bytes);
                    if (sound) sound->NoteRead(offset, bytes.size());
                };
                config.AlbwRomFsExtraSize = patcher->ExtraSize();
            }
        } else {
            std::fprintf(stderr, "[albw] RomFS patches: %s\n", patchError.c_str());
        }
    }
    mHost = std::make_unique<NativeA32CtrHostServices>(std::move(config));
    static const oot3d::recomp::a32::Registry kEmptyRegistry{};
    mProcess = std::make_unique<NativeA32Process>(kEmptyRegistry, *mHost);
    if (!MountNativeA32ProcessImage(*mProcess, *mManifest, options.CodePath, &error))
        throw std::runtime_error("mount: " + error);
    albw_gpu::GpuConfig gpu;
    gpu.LinearHeapVirtual = mManifest->LinearHeapBaseAddress;
    gpu.LinearHeapSize = mManifest->LinearHeapSize;
    for (const auto& region : mManifest->SystemRegions) {
        if (region.Name == "ctr_vram") {
            gpu.VramVirtual = region.Address;
            gpu.VramSize = region.MappedSize;
        }
    }
    mGpu = makeGpu(mProcess->Memory(), gpu);
    if (!mArt.Empty()) {
        if (mGpu->SetUiAtlas(uint32_t(mArt.Pixels().Width), uint32_t(mArt.Pixels().Height), mArt.Pixels().Rgba)) {
            mArt.ReleasePixels();
        } else {
            std::fprintf(stderr, "[albw] UI art: the GPU couldn't take it; the HUD uses the touch screen's pieces\n");
            mArt.Clear();
            mDungeons = {};
        }
    }
    for (auto& sheet : mFont.Sheets)
        mGpu->AddReplacementTexture(sheet.GuestBytes, sheet.GuestWidth, sheet.GuestHeight, sheet.Width, sheet.Height,
                                    std::move(sheet.Rgba));
    mFont = {};
    mDsp = std::make_unique<NativeA32DspHle>(BuildNativeA32DspPhysicalRegions(*mManifest));
    mHost->SetPicaBridgeForAlbw(mGpu.get());
    mResult = RunUntilWait();
}

Session::~Session() {
    // The host holds a pointer to the GPU; detach before the GPU goes.
    if (mHost) mHost->SetPicaBridgeForAlbw(nullptr);
}

bool Session::Alive() const {
    return mResult.Kind != NativeA32ProcessRunKind::Faulted && mResult.Kind != NativeA32ProcessRunKind::Terminated;
}

NativeA32ProcessRunResult Session::RunUntilWait() {
    auto result = mProcess->Run();
    while (result.Kind == NativeA32ProcessRunKind::Yielded) result = mProcess->Run();
    return result;
}

bool Session::Frame() {
    if (!Alive()) return false;
    constexpr uint64_t kTicksPerSecond = 268111856ULL;
    mRemainder += kTicksPerSecond;
    const uint64_t deadline = mHost->SystemTicks() + mRemainder / 60ULL;
    mRemainder %= 60ULL;
    while (Alive()) {
        const auto wake = mHost->NextSleepWakeTick();
        if (!wake || *wake > deadline) break;
        mHost->AdvanceSystemTicks(*wake > mHost->SystemTicks() ? *wake - mHost->SystemTicks() : 0);
        mResult = RunUntilWait();
    }
    if (!Alive()) return false;
    if (mHost->SystemTicks() < deadline) mHost->AdvanceSystemTicks(deadline - mHost->SystemTicks());
    for (uint32_t n = mHost->TakePendingDspAudioFrames(); n > 0; --n) {
        if (mAudioEnabled) {
            std::string error;
            if (!mDsp->ProcessFrame(mProcess->Memory(), mAudio, &error)) {
                std::fprintf(stderr, "[dsp] %s; audio off\n", error.c_str());
                mAudioEnabled = false;
            }
        }
        if (!mHost->SignalDspAudioFrame()) break;
        mResult = RunUntilWait();
    }
    const auto hid = mHost->AdvanceHidToCurrentTick(mProcess->Memory(), mInput);
    if (hid.EventsSignaled) mResult = RunUntilWait();
    mHost->SignalVBlank(mProcess->Memory());  // false before GSP is initialised: nothing to signal
    mResult = RunUntilWait();
    mGpu->VBlank();  // present
    ++mFrames;
    return Alive();
}

std::vector<uint8_t> Session::Screens400x480() {
    albw_gpu::Screen top, bottom;
    const bool haveTop = mGpu->ReadScreen(0, &top);
    const bool haveBottom = mGpu->ReadScreen(1, &bottom);
    std::vector<uint8_t> rgb(400 * 480 * 3, 0);
    auto blit = [&](const albw_gpu::Screen& sc, int ox, int oy) {
        for (int y = 0; y < sc.Height && y + oy < 480; ++y)
            for (int x = 0; x < sc.Width && x + ox < 400; ++x) {
                const uint32_t c = sc.Rgba[size_t(y) * sc.Width + x];
                uint8_t* d = &rgb[(size_t(y + oy) * 400 + x + ox) * 3];
                d[0] = c & 0xFF;
                d[1] = (c >> 8) & 0xFF;
                d[2] = (c >> 16) & 0xFF;
            }
    };
    if (haveTop) blit(top, 0, 0);
    if (haveBottom) blit(bottom, 40, 240);
    return rgb;
}

bool Session::WriteScreensPpm(const std::string& path) {
    const auto rgb = Screens400x480();
    FILE* f = OpenFile(path, "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n400 480\n255\n");
    std::fwrite(rgb.data(), 1, rgb.size(), f);
    std::fclose(f);
    return true;
}

std::string Session::SaveState(const std::string& path) {
    try {
        mGpu->FlushForSave();
        nlohmann::json doc = {
            {"format", "albw_savestate_v1"},
            {"frames", mFrames},
            {"tick_remainder", mRemainder},
            {"process", mProcess->CaptureState()},
            {"host", mHost->CaptureState()},
            {"gpu", nlohmann::json::binary(mGpu->CaptureState())},
            {"dsp", mDsp->CaptureState()},
        };
        const std::vector<uint8_t> cbor = nlohmann::json::to_cbor(doc);
        std::vector<uint8_t> packed(ZSTD_compressBound(cbor.size()));
        const size_t n = ZSTD_compress(packed.data(), packed.size(), cbor.data(), cbor.size(), 3);
        if (ZSTD_isError(n)) return ZSTD_getErrorName(n);
        std::ofstream out(Utf8Path(path), std::ios::binary);
        out.write(reinterpret_cast<const char*>(packed.data()), static_cast<std::streamsize>(n));
        return out.good() ? std::string{} : "can't write " + path;
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::string Session::LoadState(const std::string& path) {
    try {
        std::ifstream in(Utf8Path(path), std::ios::binary);
        if (!in) return "can't open " + path;
        const std::vector<uint8_t> packed((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const unsigned long long size = ZSTD_getFrameContentSize(packed.data(), packed.size());
        if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN) return "not a savestate";
        std::vector<uint8_t> cbor(size);
        const size_t n = ZSTD_decompress(cbor.data(), cbor.size(), packed.data(), packed.size());
        if (ZSTD_isError(n)) return ZSTD_getErrorName(n);
        const auto doc = nlohmann::json::from_cbor(cbor);
        if (doc.value("format", std::string{}) != "albw_savestate_v1") return "unknown savestate format";
        // All or nothing: a failed load puts the running game back as it was.
        const auto rollbackProcess = mProcess->CaptureState();
        const auto rollbackHost = mHost->CaptureState();
        const auto rollbackGpu = mGpu->CaptureState();
        const auto rollbackDsp = mDsp->CaptureState();
        auto rollback = [&](const std::string& what) {
            std::string ignored;
            mProcess->RestoreState(rollbackProcess, &ignored);
            mHost->RestoreState(rollbackHost, *mProcess, &ignored);
            mGpu->RestoreState(rollbackGpu);
            mDsp->RestoreState(rollbackDsp, &ignored);
            return what;
        };
        std::string error;
        if (!mProcess->RestoreState(doc.at("process"), &error)) return rollback("process: " + error);
        if (!mHost->RestoreState(doc.at("host"), *mProcess, &error)) return rollback("host: " + error);
        if (!mGpu->RestoreState(doc.at("gpu").get_binary())) return rollback("gpu state");
        if (doc.contains("dsp") && !mDsp->RestoreState(doc.at("dsp"), &error)) return rollback("dsp: " + error);
        mFrames = doc.at("frames").get<uint64_t>();
        mRemainder = doc.at("tick_remainder").get<uint64_t>();
        mResult = {};
        mResult.Kind = NativeA32ProcessRunKind::Waiting;
        ++mStateLoads;
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

void Session::PrintThreads(FILE* out) {
    for (uint32_t id = 0; id < mProcess->ThreadCount(); ++id) {
        const auto* s = mProcess->ThreadState(id);
        if (s == nullptr) continue;
        std::fprintf(out, "  thread %u %-10s pc=%08x lr=%08x sp=%08x r0=%08x cpsr=%08x\n", id,
                     ThreadStatusName(mProcess->ThreadStatus(id)), s->r[15], s->r[14], s->r[13], s->r[0], s->cpsr);
        std::fprintf(out, "    stack:");
        for (uint32_t off = 0; off < 0x400; off += 4) {
            uint32_t w = 0;
            if (!mProcess->Memory().Read32(s->r[13] + off, &w)) break;
            if (w >= 0x00100000U && w < ActiveRegion().RodataStart) std::fprintf(out, " %08x", w);
        }
        std::fprintf(out, "\n");
    }
}

void Session::Report(FILE* out, double seconds) {
    std::fprintf(out, "\n== %llu refreshes (%.2fs): %s\n", (unsigned long long)mFrames, seconds,
                 RunKindName(mResult.Kind));
    if (!mResult.Error.empty()) std::fprintf(out, "error: %s\n", mResult.Error.c_str());
    PrintThreads(out);
    const auto stats = AlbwWholeAotStats();
    const auto is = GetInterpStats();
    std::fprintf(out, "whole-AOT calls=%llu external=%llu svc=%llu faults=%llu unsupported=%llu\n",
                 (unsigned long long)stats.Calls, (unsigned long long)stats.ExternalCalls,
                 (unsigned long long)stats.SvcExits, (unsigned long long)stats.MemoryFaults,
                 (unsigned long long)stats.UnsupportedExits);
    std::fprintf(out, "thumb interp entries=%llu instructions=%llu\n", (unsigned long long)is.Entries,
                 (unsigned long long)is.Instructions);
    std::fprintf(out, "svc events=%llu  GPU command lists=%llu\n", (unsigned long long)mHost->SvcEventCount(),
                 (unsigned long long)mGpu->CommandListsProcessed());
}

void Session::WriteSvcTrace(const std::string& path) {
    if (FILE* f = OpenFile(path, "w")) {
        for (const auto& ev : mHost->SvcEvents())
            std::fprintf(f, "t%u svc %02x pc=%08x %s %s %08x\n", ev.ThreadId, ev.Immediate, ev.Pc,
                         ev.Handled ? "ok " : "ERR", ev.Name.c_str(), ev.Detail);
        std::fclose(f);
    }
}

}  // namespace albw
