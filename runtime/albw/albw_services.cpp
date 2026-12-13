// Host services ALBW needs that TriAevum's runtime does not provide.
//
// ptm:u (power/pedometer; ALBW reads Play Coins for the Hint Glasses) and
// cecd:u (StreetPass, used for Shadow Link battles) are answered with success
// and zeroed outputs.  Every request is logged once so the stubs can be
// replaced by real behaviour command by command.
#include "oot3d_native_a32_ctr_host_internal.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <ctime>
#include <optional>
#include <set>
#include <vector>

namespace Oot3dNativeGame {

NativeA32HostResult NativeA32CtrHostServices::HandleAlbwStubRequest(
    oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    NativeA32HostContext&, const std::optional<std::string>& sessionType,
    uint32_t commandBuffer, NativeA32CtrSvcEvent event) {
    const uint32_t header = event.Detail;
    const uint32_t command = header >> 16;
    const uint32_t normalWords = (header >> 6) & 0x3FU;
    static std::set<std::pair<std::string, uint32_t>> seen;
    if (seen.insert({*sessionType, command}).second) {
        std::fprintf(stderr, "[albw-stub] %s command 0x%04x (header %08x)\n",
                     sessionType->c_str(), command, header);
    }
    // Reply: header with one normal word (the result) plus zeroed outputs
    // covering at least as many words as the request carried.
    const uint32_t replyWords = normalWords < 2U ? 2U : normalWords;
    memory.Write32(commandBuffer, (command << 16) | (replyWords << 6));
    memory.Write32(commandBuffer + 4U, kResultSuccess);
    for (uint32_t i = 1; i < replyWords; ++i) memory.Write32(commandBuffer + 4U + 4U * i, 0U);
    state.r[0] = kResultSuccess;
    event.Name += ":stub:" + std::to_string(command);
    event.Handled = true;
    mSvcEvents.push_back(std::move(event));
    return {NativeA32HostAction::Resume};
}

}  // namespace Oot3dNativeGame

namespace Oot3dNativeGame {

// IPC commands ALBW sends that TriAevum's service handlers do not cover.
std::optional<NativeA32HostResult> NativeA32CtrHostServices::HandleAlbwIpc(
    oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    NativeA32HostContext&, const std::string& sessionType, uint32_t commandBuffer,
    NativeA32CtrSvcEvent& event) {
    const uint32_t header = event.Detail;
    auto reply = [&](uint32_t responseHeader, uint32_t result, const char* name) {
        memory.Write32(commandBuffer, responseHeader);
        memory.Write32(commandBuffer + 4U, result);
        state.r[0] = kResultSuccess;
        event.Name += name;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    };
    if (sessionType == "client_session:cfg:u" && header == 0x00010082U) {  // GetConfigInfoBlk2
        uint32_t size = 0, block = 0;
        memory.Read32(commandBuffer + 4U, &size);
        memory.Read32(commandBuffer + 8U, &block);
        uint32_t descriptor = 0, address = 0;
        memory.Read32(commandBuffer + 12U, &descriptor);
        memory.Read32(commandBuffer + 16U, &address);
        // Defaults follow Azahar's config savegame for a USA console.
        std::vector<uint8_t> value;
        auto utf16 = [&](const char* text, size_t bytes) {
            value.assign(bytes, 0);
            for (size_t i = 0; text[i] && 2 * i + 1 < bytes; ++i) value[2 * i] = uint8_t(text[i]);
        };
        switch (block) {
        case 0x000A0000U: utf16("Player", 0x1C); break;            // user name
        case 0x000B0000U: value = {0, 0, 2, 49}; break;              // state, country (USA)
        case 0x000B0001U:                                            // country name x16 languages
        case 0x000B0002U: {                                          // state name x16 languages
            value.assign(0x800, 0);
            const char* name = block == 0x000B0001U ? "United States" : "";
            for (int lang = 0; lang < 16; ++lang)
                for (size_t i = 0; name[i]; ++i) value[lang * 0x80 + 2 * i] = uint8_t(name[i]);
            break;
        }
        case 0x000B0003U: value.assign(4, 0); break;                 // latitude/longitude
        case 0x000C0000U: value.assign(0xC0, 0); break;              // parental controls: none
        case 0x000D0000U: value = {0x7F, 0x7F, 0, 0}; break;         // EULA accepted
        default: break;
        }
        if (!value.empty() && value.size() == size) {
            memory.WriteBytes(address, value);
            memory.Write32(commandBuffer + 8U, descriptor);
            memory.Write32(commandBuffer + 12U, address);
            return reply(0x00010042U, kResultSuccess, ":GetConfigInfoBlk2");
        }
        if (block != 0x00070001U && block != 0x000A0002U && block != 0x00050005U)
            std::fprintf(stderr, "[cfg] unhandled block=%08x size=%u\n", block, size);
    }
    if (sessionType.starts_with("client_session:file:")) {
        if (header == 0x080A0040U) return reply(0x080A0040U, kResultSuccess, ":File:SetPriority");
        if (header == 0x080B0000U) {
            memory.Write32(commandBuffer + 8U, 0U);
            return reply(0x080B0080U, kResultSuccess, ":File:GetPriority");
        }
        if (header == 0x08090000U) return reply(0x08090040U, kResultSuccess, ":File:Flush");
    }
    if (sessionType.starts_with("client_session:file:") && header == 0x080C0000U) {
        // File::OpenLinkFile: a second session on the same file.
        const auto* record = LookupHandle(state.r[0]);
        if (record != nullptr) {
            const uint32_t handle = CreateHandle(record->Object);
            memory.Write32(commandBuffer + 8U, kMoveHandleDescriptor);
            memory.Write32(commandBuffer + 12U, handle);
            return reply(0x080C0042U, kResultSuccess, ":OpenLinkFile");
        }
    }
    if (sessionType == "client_session:fs:USER") {
        if (header == 0x08610042U) return reply(0x08610040U, kResultSuccess, ":InitializeWithSdkVersion");
        if (header == 0x080C00C2U) {  // OpenArchive
            uint32_t archive = 0, pathType = 0, pathSize = 0;
            memory.Read32(commandBuffer + 4U, &archive);
            memory.Read32(commandBuffer + 8U, &pathType);
            memory.Read32(commandBuffer + 12U, &pathSize);
            if (archive == 3U && pathType == 1U) {  // SelfNCCH (own RomFS), empty path
                const uint64_t handle = mNextArchiveHandle++;
                mArchives.push_back({handle, 3U, {}});
                uint32_t fault = 0;
                memory.Write64(commandBuffer + 8U, handle, &fault);
                return reply(0x080C00C0U, kResultSuccess, ":OpenArchive:SelfNCCH");
            }
            uint32_t pathAddress = 0, low = 0;
            memory.Read32(commandBuffer + 20U, &pathAddress);
            if (archive == 7U && pathType == 2U && pathSize == 12U) memory.Read32(pathAddress + 4U, &low);
            if (archive == 7U && low == 0xF000000BU) {
                // Shared extdata F000000B holds gamecoin.dat (Play Coins).  Same
                // default as Azahar: 42 coins.
                const auto root = mConfig.SaveDataDirectory.parent_path() / "extdata_f000000b";
                std::error_code ec;
                std::filesystem::create_directories(root, ec);
                const auto coins = root / "gamecoin.dat";
                if (!std::filesystem::exists(coins, ec)) {
                    const uint8_t data[20] = {0x00, 0x4F, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0,
                                              0, 0, 0, 0, 0xDE, 0x07, 12, 29};
                    std::ofstream(coins, std::ios::binary).write(reinterpret_cast<const char*>(data), 20);
                }
                const uint64_t handle = mNextArchiveHandle++;
                mArchives.push_back({handle, 7U, root});
                uint32_t fault = 0;
                memory.Write64(commandBuffer + 8U, handle, &fault);
                return reply(0x080C00C0U, kResultSuccess, ":OpenArchive:SharedExtData:F000000B");
            }
            std::fprintf(stderr, "[fs] OpenArchive id=%08x pathType=%u pathSize=%u low=%08x\n",
                         archive, pathType, pathSize, low);
        }
        if (header == 0x084500C2U || header == 0x084C0242U) {  // GetFormatInfo / FormatSaveData
            uint32_t archive = 0;
            memory.Read32(commandBuffer + 4U, &archive);
            if (archive == kFsSaveDataArchiveId) {
                const auto dir = mConfig.SaveDataDirectory;
                auto meta = dir;
                meta += ".metadata";
                std::error_code ec;
                if (header == 0x084C0242U) {
                    // FormatSaveData(archive, pathType, pathSize, blocks, dirs, files,
                    //                dirBuckets, fileBuckets, duplicate, ...): wipes the save.
                    uint32_t blocks = 0, dirs = 0, files = 0, duplicate = 0;
                    memory.Read32(commandBuffer + 16U, &blocks);
                    memory.Read32(commandBuffer + 20U, &dirs);
                    memory.Read32(commandBuffer + 24U, &files);
                    memory.Read32(commandBuffer + 36U, &duplicate);
                    // The game formats when it finds its saves missing or damaged
                    // (on a PC: an import without SaveCommon.bin, say). Keep the
                    // old files instead of deleting them.
                    if (std::filesystem::is_directory(dir, ec) && !std::filesystem::is_empty(dir, ec)) {
                        char stamp[32];
                        const std::time_t now = std::time(nullptr);
                        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
                        auto backup = dir;
                        backup += std::string("-backup-") + stamp;
                        std::filesystem::rename(dir, backup, ec);
                        if (ec) {
                            std::filesystem::copy(dir, backup, std::filesystem::copy_options::recursive, ec);
                            if (!ec) std::filesystem::remove_all(dir, ec);
                        }
                        std::fprintf(stderr, "[fs] the game reset its save data; the old files are in %s\n",
                                     backup.filename().string().c_str());
                    }
                    std::filesystem::remove_all(dir, ec);
                    std::filesystem::create_directories(dir, ec);
                    const uint32_t info[4] = {blocks * 512U, dirs, files, duplicate & 0xFFU};
                    std::ofstream(meta, std::ios::binary).write(reinterpret_cast<const char*>(info), 16);
                    std::fprintf(stderr, "[fs] FormatSaveData size=%u dirs=%u files=%u\n", blocks * 512U, dirs, files);
                    return reply(0x084C0040U, kResultSuccess, ":FormatSaveData");
                }
                uint32_t info[4] = {0x40000U, 1U, 4U, 1U};  // Azahar's values for ALBW
                bool formatted = std::filesystem::exists(meta, ec);
                if (formatted) {
                    std::ifstream(meta, std::ios::binary).read(reinterpret_cast<char*>(info), 16);
                } else if (std::filesystem::is_directory(dir, ec) && !std::filesystem::is_empty(dir, ec)) {
                    formatted = true;  // existing saves (e.g. imported): assume the standard format
                    std::ofstream(meta, std::ios::binary).write(reinterpret_cast<const char*>(info), 16);
                }
                if (!formatted) return reply(0x08450040U, 0xC8A04554U, ":GetFormatInfo:NotFormatted");
                memory.Write32(commandBuffer + 8U, info[0]);
                memory.Write32(commandBuffer + 12U, info[1]);
                memory.Write32(commandBuffer + 16U, info[2]);
                memory.Write32(commandBuffer + 20U, info[3] & 1U);
                return reply(0x08450140U, kResultSuccess, ":GetFormatInfo:SaveData");
            }
        }
        if (header == 0x08080202U) {  // CreateFile on the extdata archives we provide
            uint64_t archiveHandle = 0, size = 0;
            uint32_t pathType = 0, pathSize = 0, pathAddress = 0;
            memory.Read64(commandBuffer + 8U, &archiveHandle, nullptr);
            memory.Read32(commandBuffer + 16U, &pathType);
            memory.Read32(commandBuffer + 20U, &pathSize);
            memory.Read64(commandBuffer + 28U, &size, nullptr);
            memory.Read32(commandBuffer + 40U, &pathAddress);
            const auto archive = std::find_if(mArchives.begin(), mArchives.end(),
                [&](const ArchiveRecord& r) { return r.Handle == archiveHandle; });
            if (archive != mArchives.end() && archive->Id == 7U) {
                const auto relative = DecodeArchiveRelativePath(memory, pathType, pathSize, pathAddress);
                if (!relative) return reply(0x08080040U, 0xE0E046BEU, ":CreateFile:bad-path");
                const auto path = archive->Root / *relative;
                std::error_code ec;
                if (std::filesystem::exists(path, ec))
                    return reply(0x08080040U, 0xC82044BEU, ":CreateFile:exists");
                std::vector<char> zeros(static_cast<size_t>(std::min<uint64_t>(size, 1U << 20)), 0);
                std::ofstream(path, std::ios::binary).write(zeros.data(), zeros.size());
                return reply(0x08080040U, kResultSuccess, ":CreateFile:extdata");
            }
        }
        if (header == 0x080201C2U) {  // OpenFile: route SelfNCCH archives to the RomFS image
            uint64_t archiveHandle = 0;
            uint32_t pathType = 0, pathSize = 0, pathAddress = 0, fileType = 0xFFFFFFFFU;
            memory.Read64(commandBuffer + 8U, &archiveHandle, nullptr);
            memory.Read32(commandBuffer + 16U, &pathType);
            memory.Read32(commandBuffer + 20U, &pathSize);
            memory.Read32(commandBuffer + 36U, &pathAddress);
            const auto archive = std::find_if(mArchives.begin(), mArchives.end(),
                [&](const ArchiveRecord& r) { return r.Handle == archiveHandle; });
            if (archive != mArchives.end() && archive->Id == 3U) {
                if (pathType == 2U && pathSize == 12U) memory.Read32(pathAddress, &fileType);
                if (fileType == 2U) {  // ExeFS file by name ("icon", "banner", "logo")
                    char name[9] = {};
                    for (uint32_t i = 0; i < 8; ++i) {
                        uint8_t c = 0;
                        memory.Read8(pathAddress + 4U + i, &c);
                        name[i] = static_cast<char>(c);
                    }
                    const auto dir = mConfig.AlbwExeFsDirectory.empty() ? mConfig.RomFsImagePath.parent_path()
                                                                         : mConfig.AlbwExeFsDirectory;
                    const auto path = dir / (std::string("exefs_") + name);
                    std::error_code ec;
                    if (std::filesystem::is_regular_file(path, ec)) {
                        auto file = std::make_shared<KernelObject>();
                        file->Type = "client_session:file:savedata";
                        file->FilePath = path;
                        file->FileOffset = 0;
                        file->FileSize = std::filesystem::file_size(path, ec);
                        file->FileOpenMode = 1;
                        const uint32_t handle = CreateHandle(file);
                        memory.Write32(commandBuffer + 8U, kMoveHandleDescriptor);
                        memory.Write32(commandBuffer + 12U, handle);
                        return reply(kFsOpenFileResponse, kResultSuccess, ":OpenFile:SelfNCCH:ExeFS");
                    }
                    std::fprintf(stderr, "[fs] ExeFS file '%s' not found next to the RomFS image\n", name);
                    return reply(0x08020040U, 0xC8804478U, ":OpenFile:SelfNCCH:ExeFS:missing");
                }
                if (fileType != 0U || mConfig.RomFsImageSize == 0U) {
                    uint32_t w[3] = {};
                    for (int i = 0; i < 3; ++i) memory.Read32(pathAddress + 4U * i, &w[i]);
                    std::fprintf(stderr, "[fs] SelfNCCH OpenFile path %08x %08x %08x (only RomFS)\n",
                                 w[0], w[1], w[2]);
                    return reply(0x08020040U, 0xC8804464U, ":OpenFile:SelfNCCH:unsupported");
                }
                auto file = std::make_shared<KernelObject>();
                file->Type = "client_session:file:romfs";
                file->FileOffset = mConfig.RomFsImageOffset;
                file->FileSize = mConfig.RomFsImageSize;
                file->FilePath = mConfig.RomFsImagePath;
                file->RomFsBacking = std::make_shared<RomFsBackingFile>(file->FilePath);
                const uint32_t handle = CreateHandle(file);
                memory.Write32(commandBuffer + 8U, kMoveHandleDescriptor);
                memory.Write32(commandBuffer + 12U, handle);
                return reply(kFsOpenFileResponse, kResultSuccess, ":OpenFile:SelfNCCH:RomFS");
            }
        }
        if (header == 0x08620040U) {
            memory.Read32(commandBuffer + 4U, &mAlbwFsPriority);
            return reply(0x08620040U, kResultSuccess, ":SetPriority");
        }
        if (header == 0x08630000U) {  // GetPriority
            memory.Write32(commandBuffer + 8U, mAlbwFsPriority);
            return reply(0x08630080U, kResultSuccess, ":GetPriority");
        }
    }
    if (sessionType == "client_session:gsp::Gpu") {
        // Around a library applet the app saves and restores the VRAM the
        // system uses; nothing else touches VRAM here.
        if (header == 0x00190000U) return reply(0x00190040U, kResultSuccess, ":SaveVramSysArea");
        if (header == 0x001A0000U) return reply(0x001A0040U, kResultSuccess, ":RestoreVramSysArea");
        if (header == 0x00170000U) return reply(0x00170040U, kResultSuccess, ":ReleaseRight");
        if (header == 0x00180000U) {  // ImportDisplayCaptureInfo: the shown framebuffers
            for (uint32_t screen = 0; screen < 2; ++screen) {
                const auto& slot = mGspScreens[screen].Slots[mGspScreens[screen].ShownBuffer & 1U];
                const uint32_t at = commandBuffer + 8U + 16U * screen;
                memory.Write32(at, slot.AddressLeft);
                memory.Write32(at + 4U, slot.AddressRight);
                memory.Write32(at + 8U, slot.Format);
                memory.Write32(at + 12U, slot.Stride);
            }
            return reply(0x00180240U, kResultSuccess, ":ImportDisplayCaptureInfo");
        }
    }
    if (sessionType == "client_session:dsp::DSP") {
        // Cache maintenance on buffers shared with the DSP: memory is coherent here.
        if (header == 0x00130082U) return reply(0x00130040U, kResultSuccess, ":FlushDataCache");
        if (header == 0x00140082U) return reply(0x00140040U, kResultSuccess, ":InvalidateDataCache");
    }
    if (sessionType == "client_session:ndm:u") {
        // 0x0006 SuspendDaemons, 0x0007 ResumeDaemons, 0x0014 ClearHalfAwakeMacFilter
        const uint32_t command = header >> 16;
        if (command == 0x0006U || command == 0x0007U || command == 0x0014U) {
            return reply((command << 16) | 0x40U, kResultSuccess, ":daemon-control");
        }
    }
    if (sessionType == "client_session:err:f") {
        // ThrowFatalError: dump the report and stop the guest.
        std::fprintf(stderr, "[err:f] fatal error report (header %08x):\n", header);
        for (uint32_t i = 0; i < 32; ++i) {
            uint32_t w = 0;
            memory.Read32(commandBuffer + 4U * i, &w);
            std::fprintf(stderr, "%s%08x", (i % 8) ? " " : "\n  ", w);
        }
        std::fprintf(stderr, "\n");
        event.Name += ":ThrowFatalError";
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Fault, std::nullopt, 0, "guest fatal error (err:f)"};
    }
    if (sessionType == "client_session:APT:U") {
        if (auto applet = HandleAlbwApplets(state, memory, commandBuffer, event)) return applet;
        if (header == 0x004F0080U) {  // SetApplicationCpuTimeLimit
            return reply(0x004F0040U, kResultSuccess, ":SetApplicationCpuTimeLimit");
        }
        if (header == 0x003E0080U) {  // ReplySleepQuery
            return reply(0x003E0040U, kResultSuccess, ":ReplySleepQuery");
        }
        if (header == 0x000E0080U) {  // GlanceParameter(appId, size)
            if (!mAptWakeupPending) {
                return reply(0x000E0040U, 0xC8A0CFEFU, ":GlanceParameter:NoData");
            }
            uint32_t bufferSize = 0, staticDescriptor = 0, staticAddress = 0;
            const uint32_t table = state.thread_pointer + 0x180U;
            memory.Read32(commandBuffer + 8U, &bufferSize);
            memory.Read32(table, &staticDescriptor);
            memory.Read32(table + 4U, &staticAddress);
            if (bufferSize > 0x1000U) bufferSize = 0x1000U;
            memory.Fill(staticAddress, bufferSize, 0);
            memory.Write32(commandBuffer + 8U, 0U);   // sender
            memory.Write32(commandBuffer + 12U, 1U);  // signal: Wakeup
            memory.Write32(commandBuffer + 16U, 0U);  // actual size
            memory.Write32(commandBuffer + 20U, kMoveHandleDescriptor);
            memory.Write32(commandBuffer + 24U, 0U);
            memory.Write32(commandBuffer + 28U, (bufferSize << 14U) | 2U);
            memory.Write32(commandBuffer + 32U, staticAddress);
            return reply(0x000E0104U, kResultSuccess, ":GlanceParameter:Wakeup");
        }
    }
    return std::nullopt;
}

}  // namespace Oot3dNativeGame
