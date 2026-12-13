// The line protocol shared with the reference harness (tools/ref): drives a
// Session from stdin, answers on stdout.
//   frames N | hold KEYS | release | stick X Y | touch X Y | untouch
//   read ADDR LEN | write ADDR HEX | regs | shot PATH | threads | render on|off
//   save PATH | load PATH | wav PATH|off | quit
#include "albw_control.h"
#include "albw_utf8.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace albw {

// A command's file name: the rest of the line, so a folder with spaces in its
// name (C:\Users\Jane Doe\...) works.
std::string ReadPath(std::istream& in) {
    std::string path;
    std::getline(in >> std::ws, path);
    while (!path.empty() && (path.back() == '\r' || path.back() == ' ' || path.back() == '\t')) path.pop_back();
    return path;
}

namespace {

// A WAV file being recorded from the game's audio.
class WavRecorder {
public:
    bool Open(const std::string& path) {
        Close();
        mFile = OpenFile(path, "wb");
        if (!mFile) return false;
        uint8_t header[44] = {};
        std::fwrite(header, 1, sizeof header, mFile);  // patched on close
        mBytes = 0;
        return true;
    }
    void Write(const std::vector<int16_t>& samples) {
        if (!mFile) return;
        std::fwrite(samples.data(), sizeof(int16_t), samples.size(), mFile);
        mBytes += static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    }
    void Close() {
        if (!mFile) return;
        const uint32_t rate = Session::AudioSampleRate;
        auto le32 = [](uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); };
        auto le16 = [](uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); };
        uint8_t h[44];
        std::memcpy(h, "RIFF", 4); le32(h + 4, 36 + mBytes); std::memcpy(h + 8, "WAVEfmt ", 8);
        le32(h + 16, 16); le16(h + 20, 1); le16(h + 22, 2); le32(h + 24, rate); le32(h + 28, rate * 4);
        le16(h + 32, 4); le16(h + 34, 16); std::memcpy(h + 36, "data", 4); le32(h + 40, mBytes);
        std::fseek(mFile, 0, SEEK_SET);
        std::fwrite(h, 1, sizeof h, mFile);
        std::fclose(mFile);
        mFile = nullptr;
    }
    ~WavRecorder() { Close(); }

private:
    FILE* mFile = nullptr;
    uint32_t mBytes = 0;
};

}  // namespace

int RunControlLoop(Session& game, const ControlExtension& extension, const std::function<void()>& onFrame) {
    WavRecorder wav;
    std::printf("ok ready\n");
    std::fflush(stdout);
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        if (cmd == "frames") {
            long n = 0;
            in >> n;
            bool ok = true;
            for (long i = 0; i < n && ok; ++i) {
                if (onFrame) onFrame();
                ok = game.Frame();
                wav.Write(game.TakeAudio());
            }
            if (ok) std::printf("ok\n");
            else {
                game.Report(stderr, 0.0);
                std::printf("err guest stopped: %s\n", game.Error().c_str());
            }
        } else if (cmd == "hold") {
            uint32_t buttons = 0;
            std::string key;
            while (in >> key) buttons |= ButtonBit(key);
            game.Input().Buttons = buttons;
            std::printf("ok\n");
        } else if (cmd == "release") {
            game.Input() = Oot3dNativeGame::NativeA32HidState{};
            std::printf("ok\n");
        } else if (cmd == "stick") {
            // Same units as the reference (libretro analog, +-32767). The
            // 3DS circle pad reports +-156; y is up-positive there.
            long x = 0, y = 0;
            in >> x >> y;
            game.Input().CirclePadX = static_cast<int16_t>(x * 156 / 32767);
            game.Input().CirclePadY = static_cast<int16_t>(-y * 156 / 32767);
            std::printf("ok\n");
        } else if (cmd == "touch") {
            unsigned x = 0, y = 0;
            in >> x >> y;
            game.Input().TouchX = static_cast<uint16_t>(x);
            game.Input().TouchY = static_cast<uint16_t>(y);
            game.Input().TouchPressed = true;
            std::printf("ok\n");
        } else if (cmd == "untouch") {
            game.Input().TouchPressed = false;
            std::printf("ok\n");
        } else if (cmd == "read") {
            std::string a;
            unsigned long n = 0;
            in >> a >> n;
            const uint32_t addr = std::stoul(a, nullptr, 16);
            std::vector<uint8_t> bytes(std::min<unsigned long>(n, 1UL << 20));
            if (!game.Process().Memory().ReadBytes(addr, bytes)) {
                std::printf("err read\n");
            } else {
                for (uint8_t b : bytes) std::printf("%02x", b);
                std::printf("\nok\n");
            }
        } else if (cmd == "dump") {  // dump PATH ADDR LEN: raw guest memory to a file
            std::string path, a;
            unsigned long n = 0;
            in >> path >> a >> n;
            std::vector<uint8_t> bytes(n);
            if (!game.Process().Memory().ReadBytes(std::stoul(a, nullptr, 16), bytes)) {
                std::printf("err read\n");
            } else if (FILE* f = OpenFile(path, "wb")) {
                std::fwrite(bytes.data(), 1, bytes.size(), f);
                std::fclose(f);
                std::printf("ok\n");
            } else {
                std::printf("err write\n");
            }
        } else if (cmd == "write") {
            std::string a, hex;
            in >> a >> hex;
            std::vector<uint8_t> bytes(hex.size() / 2);
            for (size_t i = 0; i < bytes.size(); ++i)
                bytes[i] = static_cast<uint8_t>(std::stoul(hex.substr(2 * i, 2), nullptr, 16));
            std::printf(game.Process().Memory().WriteBytes(std::stoul(a, nullptr, 16), bytes)
                            ? "ok\n" : "err write\n");
        } else if (cmd == "regs") {
            const auto& s = game.Process().PrimaryThreadState();
            for (int i = 0; i < 16; ++i) std::printf("%08x%c", s.r[i], i == 15 ? '\n' : ' ');
            std::printf("ok\n");
        } else if (cmd == "shot") {
            const std::string path = ReadPath(in);
            game.WriteScreensPpm(path);
            std::printf("ok 400 480\n");
        } else if (cmd == "save" || cmd == "load") {
            const std::string path = ReadPath(in);
            const std::string error = cmd == "save" ? game.SaveState(path) : game.LoadState(path);
            if (error.empty()) std::printf("ok\n");
            else std::printf("err %s\n", error.c_str());
        } else if (cmd == "wav") {
            const std::string path = ReadPath(in);
            if (path == "off") {
                wav.Close();
                std::printf("ok\n");
            } else {
                std::printf(wav.Open(path) ? "ok\n" : "err can't write\n");
            }
        } else if (cmd == "picadump") {  // picadump PATH: PICA registers + lighting LUTs
            const std::string path = ReadPath(in);
            std::printf(game.Gpu().DumpPicaState(path) ? "ok\n" : "err\n");
        } else if (cmd == "tritrace") {  // tritrace PATH | tritrace off
            const std::string path = ReadPath(in);
            std::printf(game.Gpu().TraceTriangles(path == "off" ? std::string() : path) ? "ok\n" : "err\n");
        } else if (cmd == "render") {
            std::string mode;
            in >> mode;
            game.Gpu().SetRendering(mode != "off");
            std::printf("ok\n");
        } else if (cmd == "threads") {
            game.PrintThreads(stdout);
            std::printf("ok\n");
        } else if (cmd == "quit") {
            std::printf("ok\n");
            std::fflush(stdout);
            return 0;
        } else if (!cmd.empty() && !(extension && extension(cmd, in))) {
            std::printf("err unknown %s\n", cmd.c_str());
        }
        std::fflush(stdout);
    }
    std::fprintf(stderr, "[control] input ended (eof %d, fail %d, bad %d)\n", int(std::cin.eof()), int(std::cin.fail()),
                 int(std::cin.bad()));
    return 0;
}

}  // namespace albw
