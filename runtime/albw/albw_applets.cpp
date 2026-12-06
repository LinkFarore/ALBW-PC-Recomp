// Library applets ALBW starts through APT:U.  Only the software keyboard
// (applet 0x401), which the game opens to rename a save file.  The flow
// follows Azahar's applet manager and HLE keyboard
// (core/hle/service/apt/applet_manager.cpp, core/hle/applets/swkbd.cpp):
//
//   app  PrepareToStartLibraryApplet(0x401)
//   app  SendParameter(-> 0x401, Request, capture-buffer info)
//   host parameter (0x401 -> app, Response, a capture shared-memory block)
//   app  StartLibraryApplet(0x401, text shared memory, SoftwareKeyboardConfig)
//   host runs the frontend, writes the UTF-16 text to the shared memory
//   [if the game filters input: host Message(config), app SendParameter(Message,
//    config with the callback result) -> done, or ask again]
//   host parameter (0x401 -> app, WakeupByExit, the updated config)
#include "oot3d_native_a32_ctr_host_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Oot3dNativeGame {

namespace {

constexpr uint32_t kAppletSoftwareKeyboard = 0x401;
constexpr uint32_t kSignalRequest = 2, kSignalResponse = 3, kSignalMessage = 5, kSignalWakeupByExit = 10;

// SoftwareKeyboardConfig (0x400 bytes; Azahar core/hle/applets/swkbd.h).
constexpr uint32_t kConfigSize = 0x400;
constexpr uint32_t kCfgButtons = 0x04;       // 0 one, 1 two, 2 three, 3 none
constexpr uint32_t kCfgFilterFlags = 0x18;   // bit 5: the game checks the text
constexpr uint32_t kCfgMaxLength = 0x20;     // u16
constexpr uint32_t kCfgButtonText = 0x26;    // 3 x 17 u16
constexpr uint32_t kCfgHintText = 0x90;      // 65 u16
constexpr uint32_t kCfgInitialTextOffset = 0x120;
constexpr uint32_t kCfgReturnCode = 0x138;   // s32
constexpr uint32_t kCfgTextOffset = 0x144;
constexpr uint32_t kCfgTextLength = 0x148;   // u16
constexpr uint32_t kCfgCallbackResult = 0x14C;  // 0 OK, 1 close, 2 continue
constexpr uint32_t kCfgCallbackMessage = 0x150;  // 257 u16
constexpr uint32_t kFilterCallback = 1U << 5;

uint32_t Get32(const std::vector<uint8_t>& b, uint32_t at) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
void Put32(std::vector<uint8_t>& b, uint32_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); }
void Put16(std::vector<uint8_t>& b, uint32_t at, uint16_t v) { std::memcpy(b.data() + at, &v, 2); }

std::u16string Utf16At(const std::vector<uint8_t>& b, uint32_t at, uint32_t maxChars) {
    std::u16string s;
    for (uint32_t i = 0; i < maxChars && at + 2 * i + 1 < b.size(); ++i) {
        const char16_t c = char16_t(b[at + 2 * i] | (b[at + 2 * i + 1] << 8));
        if (!c) break;
        s.push_back(c);
    }
    return s;
}

}  // namespace

void NativeA32CtrHostServices::PostAlbwAptParameter(AlbwAptParameter parameter) {
    mAlbwAptParameter = std::move(parameter);
    if (mAptParameterEvent) {
        mAptParameterEvent->AvailableCount = 1;
        WakeSynchronizationWaiters();
    }
}

// Runs the keyboard frontend and either finishes the applet or, when the
// game filters input, hands it the text to check first.
void NativeA32CtrHostServices::RunAlbwKeyboard(NativeA32Memory& memory, const std::u16string& error) {
    auto& config = mAlbwSwkbdConfig;
    NativeA32CtrHostConfig::AlbwKeyboardRequest request;
    const uint32_t buttons = Get32(config, kCfgButtons);
    const uint32_t buttonCount = buttons <= 2 ? buttons + 1 : 0;
    for (uint32_t i = 0; i < buttonCount; ++i)
        request.Buttons.push_back(Utf16At(config, kCfgButtonText + i * 34, 16));
    request.HintText = Utf16At(config, kCfgHintText, 64);
    request.MaxLength = config[kCfgMaxLength] | (config[kCfgMaxLength + 1] << 8);
    request.Error = error;
    const uint32_t textAddress = mAlbwSwkbdText && mAlbwSwkbdText->MappedAddress ? *mAlbwSwkbdText->MappedAddress : 0;
    if (textAddress) {
        std::vector<uint8_t> initial(2 * (request.MaxLength + 1));
        memory.ReadBytes(textAddress + Get32(config, kCfgInitialTextOffset), initial);
        request.InitialText = Utf16At(initial, 0, request.MaxLength);
    }

    NativeA32CtrHostConfig::AlbwKeyboardResult result{request.InitialText, buttonCount ? buttonCount - 1 : 0};
    if (mConfig.AlbwKeyboard) result = mConfig.AlbwKeyboard(request);
    if (request.MaxLength && result.Text.size() > request.MaxLength) result.Text.resize(request.MaxLength);

    // The text, null-terminated, at the start of the shared memory.
    if (textAddress) {
        std::vector<uint8_t> bytes(2 * (result.Text.size() + 1), 0);
        for (size_t i = 0; i < result.Text.size(); ++i) {
            bytes[2 * i] = uint8_t(result.Text[i]);
            bytes[2 * i + 1] = uint8_t(result.Text[i] >> 8);
        }
        memory.WriteBytes(textAddress, bytes);
    }
    // Return codes: 0 for one button; 1, 2 for two; 3, 4, 5 for three; -1 none.
    int32_t code = -1;
    if (buttonCount == 1) code = 0;
    else if (buttonCount == 2) code = 1 + int32_t(std::min<uint32_t>(result.Button, 1));
    else if (buttonCount == 3) code = 3 + int32_t(std::min<uint32_t>(result.Button, 2));
    Put32(config, kCfgReturnCode, uint32_t(code));
    Put32(config, kCfgTextOffset, 0);
    Put16(config, kCfgTextLength, uint16_t(result.Text.size()));
    std::fprintf(stderr, "[swkbd] %zu characters, button %u\n", result.Text.size(), result.Button);

    const bool cancelled = buttonCount > 1 && result.Button == 0;
    if ((Get32(config, kCfgFilterFlags) & kFilterCallback) && !cancelled) {
        PostAlbwAptParameter({kAppletSoftwareKeyboard, kSignalMessage, config, nullptr});
    } else {
        PostAlbwAptParameter({kAppletSoftwareKeyboard, kSignalWakeupByExit, config, nullptr});
        mAlbwSwkbdText = nullptr;
    }
}

std::optional<NativeA32HostResult> NativeA32CtrHostServices::HandleAlbwApplets(
    oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory, uint32_t commandBuffer,
    NativeA32CtrSvcEvent& event) {
    const uint32_t header = event.Detail;
    auto word = [&](uint32_t index) {
        uint32_t v = 0;
        memory.Read32(commandBuffer + 4U * index, &v);
        return v;
    };
    auto done = [&](uint32_t responseHeader, const std::string& name, std::vector<uint32_t> outputs = {}) {
        memory.Write32(commandBuffer, responseHeader);
        memory.Write32(commandBuffer + 4U, kResultSuccess);
        for (size_t i = 0; i < outputs.size(); ++i) memory.Write32(commandBuffer + 8U + 4U * uint32_t(i), outputs[i]);
        state.r[0] = kResultSuccess;
        event.Name += name;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    };

    switch (header) {
    case 0x00180040U:  // PrepareToStartLibraryApplet(appId)
    case 0x00160040U:  // PreloadLibraryApplet(appId)
        mAlbwAppletId = word(1);
        std::fprintf(stderr, "[apt] library applet 0x%03x\n", mAlbwAppletId);
        return done((header & 0xFFFF0000U) | 0x40U, ":PrepareLibraryApplet");
    case 0x00400042U:  // SendCaptureBufferInfo(size, buffer): where the applet would draw
        return done(0x00400040U, ":SendCaptureBufferInfo");
    case 0x00090040U:  // IsRegistered(appId)
        return done(0x00090080U, ":IsRegistered", {1});
    case 0x000C0104U: {  // SendParameter(src, dst, signal, size, handle desc, handle, buffer desc, buffer)
        const uint32_t destination = word(2), signal = word(3), size = std::min(word(4), 0x1000U);
        std::vector<uint8_t> buffer(size);
        memory.ReadBytes(word(8), buffer);
        if (destination == kAppletSoftwareKeyboard && signal == kSignalRequest) {
            // The capture buffer the applet would draw over: a block the app maps.
            // One block, reused (it stays mapped; see MapMemoryBlock in albw_svcs.cpp).
            uint64_t wanted = size >= 4 ? std::max<uint32_t>(Get32(buffer, 0), 0x1000U) : 0x1000U;
            wanted = (wanted + 0xFFFU) & ~0xFFFULL;
            if (!mAlbwAppletCapture || mAlbwAppletCapture->FileSize < wanted) {
                if (mAlbwAppletCapture && mAlbwAppletCapture->MappedAddress)
                    std::fprintf(stderr, "[apt] applet capture block grew; mapping a new one\n");
                mAlbwAppletCapture = std::make_shared<KernelObject>();
                mAlbwAppletCapture->Type = "shared_memory:applet_capture";
                mAlbwAppletCapture->FileSize = wanted;
            }
            PostAlbwAptParameter({kAppletSoftwareKeyboard, kSignalResponse, {}, mAlbwAppletCapture});
        } else if (destination == kAppletSoftwareKeyboard && signal == kSignalMessage &&
                   buffer.size() == kConfigSize && !mAlbwSwkbdConfig.empty()) {
            // The game checked the text: 0 accept, 1 give up, 2 ask again.
            mAlbwSwkbdConfig = buffer;
            const uint32_t verdict = Get32(buffer, kCfgCallbackResult);
            if (verdict == 2) {
                RunAlbwKeyboard(memory, Utf16At(buffer, kCfgCallbackMessage, 256));
            } else {
                if (verdict == 1) {
                    Put32(mAlbwSwkbdConfig, kCfgReturnCode, 30);  // banned input
                    Put16(mAlbwSwkbdConfig, kCfgTextLength, 0);
                }
                PostAlbwAptParameter({kAppletSoftwareKeyboard, kSignalWakeupByExit, mAlbwSwkbdConfig, nullptr});
                mAlbwSwkbdText = nullptr;
            }
        } else {
            std::fprintf(stderr, "[apt] SendParameter to 0x%03x signal %u (%u bytes) ignored\n", destination,
                         signal, size);
        }
        return done(0x000C0040U, ":SendParameter");
    }
    case 0x001E0084U: {  // StartLibraryApplet(appId, size, handle desc, handle, buffer desc, buffer)
        const uint32_t applet = word(1), size = std::min(word(2), 0x1000U);
        std::vector<uint8_t> buffer(size);
        memory.ReadBytes(word(6), buffer);
        if (applet != kAppletSoftwareKeyboard || size != kConfigSize) {
            std::fprintf(stderr, "[apt] StartLibraryApplet 0x%03x (%u bytes): unsupported, closing it\n", applet,
                         size);
            PostAlbwAptParameter({applet, kSignalWakeupByExit, buffer, nullptr});
            return done(0x001E0040U, ":StartLibraryApplet:unsupported");
        }
        const auto* text = LookupHandle(word(4));
        mAlbwSwkbdText = text ? text->Object : nullptr;
        mAlbwSwkbdConfig = buffer;
        // Reply first: the frontend may take a while, and the result arrives
        // as a parameter the game waits for.
        RunAlbwKeyboard(memory, {});
        return done(0x001E0040U, ":StartLibraryApplet:swkbd");
    }
    case 0x000D0080U:    // ReceiveParameter(appId, size)
    case 0x000E0080U: {  // GlanceParameter(appId, size)
        if (!mAlbwAptParameter) return std::nullopt;  // the Wakeup path
        const bool receive = header == 0x000D0080U;
        const uint32_t bufferSize = std::min(word(2), 0x1000U);
        uint32_t staticAddress = 0;
        memory.Read32(state.thread_pointer + 0x184U, &staticAddress);
        const auto& p = *mAlbwAptParameter;
        const uint32_t actual = std::min<uint32_t>(bufferSize, uint32_t(p.Buffer.size()));
        if (actual) memory.WriteBytes(staticAddress, std::span<const uint8_t>(p.Buffer.data(), actual));
        const uint32_t handle = p.Object ? CreateHandle(p.Object) : 0U;
        const uint32_t sender = p.Sender, signal = p.Signal;
        if (receive) mAlbwAptParameter.reset();
        return done(receive ? 0x000D0104U : 0x000E0104U, receive ? ":ReceiveParameter" : ":GlanceParameter",
                    {sender, signal, actual, kMoveHandleDescriptor, handle, (actual << 14) | 2U, staticAddress});
    }
    case 0x003B0040U:  // CancelLibraryApplet(exiting)
        mAlbwAptParameter.reset();
        mAlbwSwkbdText = nullptr;
        return done(0x003B0040U, ":CancelLibraryApplet");
    default: return std::nullopt;
    }
}

}  // namespace Oot3dNativeGame
