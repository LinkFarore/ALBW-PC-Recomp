// See albw_selftest.h.  The parent process drives a child "albw --control"
// over its standard input and output (the same line protocol the development
// tools use) and checks what comes back.
#include "albw_selftest.h"

#include "albw_hud_profile.h"

#include <lodepng.h>

#include <algorithm>
#include <cstring>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <psapi.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace albw {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::string U8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// ---- The game, as a child process ----
class Child {
public:
    ~Child() { Kill(); }

    bool Start(const fs::path& exe, const std::vector<std::string>& args, const fs::path& log) {
#ifdef _WIN32
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE inRead = nullptr, outWrite = nullptr;
        if (!CreatePipe(&inRead, &mIn, &sa, 0) || !CreatePipe(&mOut, &outWrite, &sa, 0)) return false;
        SetHandleInformation(mIn, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(mOut, HANDLE_FLAG_INHERIT, 0);
        HANDLE err = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
        std::wstring cmd = L"\"" + exe.wstring() + L"\"";
        for (const auto& a : args) cmd += L" \"" + fs::u8path(a).wstring() + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = inRead;
        si.hStdOutput = outWrite;
        si.hStdError = err;
        SetEnvironmentVariableW(L"ALBW_NO_CRASH_DIALOG", L"1");
        // A name box (a new file) gets a name at once instead of waiting.
        SetEnvironmentVariableW(L"ALBW_KEYBOARD_TEXT", L"Link");
        const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr,
                                       exe.parent_path().wstring().c_str(), &si, &mProcess);
        CloseHandle(inRead);
        CloseHandle(outWrite);
        if (err != INVALID_HANDLE_VALUE) CloseHandle(err);
        return ok;
#else
        int in[2], out[2];
        if (pipe(in) || pipe(out)) return false;
        mPid = fork();
        if (mPid == 0) {
            dup2(in[0], 0);
            dup2(out[1], 1);
            const int fd = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) dup2(fd, 2);
            close(in[1]);
            close(out[0]);
            setenv("ALBW_NO_CRASH_DIALOG", "1", 1);
            setenv("ALBW_KEYBOARD_TEXT", "Link", 1);  // a name box gets a name at once
            std::vector<std::string> all{exe.string()};
            all.insert(all.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (auto& a : all) argv.push_back(a.data());
            argv.push_back(nullptr);
            if (chdir(exe.parent_path().c_str()) != 0) _exit(127);
            execv(exe.c_str(), argv.data());
            _exit(127);
        }
        close(in[0]);
        close(out[1]);
        mInFd = in[1];
        mOutFd = out[0];
        return mPid > 0;
#endif
    }

    // Sends one command and waits for its "ok"/"err" line (with the lines
    // before it).  Nothing if the game exited or didn't answer in time.
    std::optional<std::vector<std::string>> Command(const std::string& command, int timeoutSeconds = 240) {
        const std::string line = command + "\n";
        if (!Write(line)) return std::nullopt;
        return ReadReply(timeoutSeconds);
    }
    std::optional<std::vector<std::string>> ReadReply(int timeoutSeconds) {
        std::vector<std::string> lines;
        const auto deadline = Clock::now() + std::chrono::seconds(timeoutSeconds);
        while (Clock::now() < deadline) {
            const auto nl = mBuffer.find('\n');
            if (nl != std::string::npos) {
                std::string l = mBuffer.substr(0, nl);
                mBuffer.erase(0, nl + 1);
                if (!l.empty() && l.back() == '\r') l.pop_back();
                lines.push_back(l);
                if (l.rfind("ok", 0) == 0 || l.rfind("err", 0) == 0) return lines;
                continue;
            }
            char chunk[4096];
            const int n = ReadSome(chunk, sizeof chunk);
            if (n < 0) {
                mHung = false;
                return std::nullopt;  // the game is gone
            }
            if (n == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            else mBuffer.append(chunk, size_t(n));
        }
        mHung = true;
        return std::nullopt;
    }
    bool Hung() const { return mHung; }
    // The game's memory use in MB (now, and the most so far); 0 if unknown.
    void Memory(int& nowMb, int& peakMb) {
        nowMb = peakMb = 0;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS c{};
        c.cb = sizeof c;
        if (mProcess.hProcess && K32GetProcessMemoryInfo(mProcess.hProcess, &c, sizeof c)) {
            nowMb = int(c.WorkingSetSize >> 20);
            peakMb = int(c.PeakWorkingSetSize >> 20);
        }
#else
        if (mPid <= 0) return;
        std::ifstream st("/proc/" + std::to_string(mPid) + "/status");
        std::string key;
        long kb = 0;
        while (st >> key) {
            if (key == "VmRSS:" && st >> kb) nowMb = int(kb >> 10);
            else if (key == "VmHWM:" && st >> kb) peakMb = int(kb >> 10);
        }
#endif
    }
    // How the game ended ("" while it runs).
    std::string ExitStatus() {
#ifdef _WIN32
        DWORD code = 0;
        if (!mProcess.hProcess || !GetExitCodeProcess(mProcess.hProcess, &code) || code == STILL_ACTIVE) return "";
        char text[48];
        std::snprintf(text, sizeof text, "exit code 0x%08lX", code);
        return text;
#else
        int status = 0;
        if (mPid <= 0 || waitpid(mPid, &status, WNOHANG) <= 0) return "";
        return WIFSIGNALED(status) ? "signal " + std::to_string(WTERMSIG(status))
                                   : "exit code " + std::to_string(WEXITSTATUS(status));
#endif
    }

    void Kill() {
#ifdef _WIN32
        if (mProcess.hProcess) {
            if (WaitForSingleObject(mProcess.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(mProcess.hProcess, 1);
            CloseHandle(mProcess.hProcess);
            CloseHandle(mProcess.hThread);
            mProcess = {};
        }
        if (mIn) CloseHandle(mIn), mIn = nullptr;
        if (mOut) CloseHandle(mOut), mOut = nullptr;
#else
        if (mPid > 0) {
            kill(mPid, SIGKILL);
            waitpid(mPid, nullptr, 0);
            mPid = -1;
        }
        if (mInFd >= 0) close(mInFd), mInFd = -1;
        if (mOutFd >= 0) close(mOutFd), mOutFd = -1;
#endif
    }
    // Lets the game quit by itself.
    void Quit() {
        Write("quit\n");
#ifdef _WIN32
        if (mProcess.hProcess) WaitForSingleObject(mProcess.hProcess, 20000);
#else
        for (int i = 0; i < 200 && mPid > 0 && waitpid(mPid, nullptr, WNOHANG) == 0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
#endif
        Kill();
    }

private:
    bool Write(const std::string& s) {
#ifdef _WIN32
        DWORD written = 0;
        return mIn && WriteFile(mIn, s.data(), DWORD(s.size()), &written, nullptr) && written == s.size();
#else
        return mInFd >= 0 && write(mInFd, s.data(), s.size()) == ssize_t(s.size());
#endif
    }
    // >0 bytes read, 0 nothing yet, <0 the game has exited.
    int ReadSome(char* buffer, int size) {
#ifdef _WIN32
        DWORD available = 0;
        if (!PeekNamedPipe(mOut, nullptr, 0, nullptr, &available, nullptr)) return -1;
        if (available == 0) return WaitForSingleObject(mProcess.hProcess, 0) == WAIT_OBJECT_0 ? -1 : 0;
        DWORD n = 0;
        if (!ReadFile(mOut, buffer, std::min<DWORD>(available, DWORD(size)), &n, nullptr)) return -1;
        return int(n);
#else
        pollfd p{mOutFd, POLLIN, 0};
        if (poll(&p, 1, 5) <= 0) return 0;
        const ssize_t n = read(mOutFd, buffer, size_t(size));
        return n > 0 ? int(n) : -1;
#endif
    }

#ifdef _WIN32
    PROCESS_INFORMATION mProcess{};
    HANDLE mIn = nullptr, mOut = nullptr;
#else
    pid_t mPid = -1;
    int mInFd = -1, mOutFd = -1;
#endif
    std::string mBuffer;
    bool mHung = false;
};

// ---- Pictures ----
struct Image {
    int W = 0, H = 0;
    std::vector<uint8_t> Rgb;
    bool Empty() const { return Rgb.empty(); }
};

Image LoadPpm(const fs::path& path) {
    Image img;
    std::ifstream in(path, std::ios::binary);
    std::string magic;
    int maxval = 0;
    in >> magic >> img.W >> img.H >> maxval;
    in.get();
    if (magic != "P6" || img.W <= 0 || img.H <= 0) return {};
    img.Rgb.resize(size_t(img.W) * img.H * 3);
    in.read(reinterpret_cast<char*>(img.Rgb.data()), std::streamsize(img.Rgb.size()));
    if (!in) return {};
    return img;
}

double MeanLuma(const Image& img) {
    if (img.Empty()) return 0;
    double sum = 0;
    for (size_t i = 0; i < img.Rgb.size(); i += 3) sum += 0.3 * img.Rgb[i] + 0.6 * img.Rgb[i + 1] + 0.1 * img.Rgb[i + 2];
    return sum / (img.Rgb.size() / 3);
}

// Mean absolute difference per channel (0-255).
double Difference(const Image& a, const Image& b) {
    if (a.Empty() || b.Empty() || a.W != b.W || a.H != b.H) return 255;
    double sum = 0;
    size_t n = 0;
    for (size_t i = 0; i < a.Rgb.size(); i += 3 * 7, ++n) sum += std::abs(int(a.Rgb[i]) - int(b.Rgb[i])) +
                                                             std::abs(int(a.Rgb[i + 1]) - int(b.Rgb[i + 1]));
    return n ? sum / (2.0 * n) : 0;
}

// Half size, as PNG, for the report.
bool SavePng(const Image& img, const fs::path& path) {
    const int w = img.W / 2, h = img.H / 2;
    if (w <= 0 || h <= 0) return false;
    std::vector<unsigned char> rgba(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                int s = 0;
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) s += img.Rgb[(size_t(2 * y + dy) * img.W + 2 * x + dx) * 3 + c];
                rgba[(size_t(y) * w + x) * 4 + c] = uint8_t(s / 4);
                rgba[(size_t(y) * w + x) * 4 + 3] = 255;
            }
    std::vector<unsigned char> png;
    if (lodepng::encode(png, rgba, unsigned(w), unsigned(h))) return false;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    return bool(out);
}

std::string Html(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '&': o += "&amp;"; break;
        default: o += c;
        }
    }
    return o;
}

// ---- The test ----
enum class Result { Pass, Warn, Fail, Info, Skip };

struct Step {
    std::string Name;
    Result Outcome = Result::Pass;
    std::vector<std::string> Notes;
    std::vector<std::string> Pictures;  // file names in the report folder
};

struct UiReading {
    std::string Context;
    int Mode = -1;
    bool Field() const { return Context == "field"; }
};

class SelfTest {
public:
    SelfTest(fs::path baseDir, int soakMinutes) : mBase(std::move(baseDir)), mSoakMinutes(soakMinutes) {
        mDir = mBase / "selftest";
    }

    int Run();

private:
    // A step's checks.
    Step& Begin(const std::string& name) {
        mSteps.push_back({name});
        if (mStopped) {  // the game is gone: the rest isn't run
            mSteps.back().Outcome = Result::Skip;
            mSteps.back().Notes.push_back("Not run: the game had stopped.");
        } else {
            std::fprintf(stderr, "[selftest] %s\n", name.c_str());
        }
        return mSteps.back();
    }
    void Note(Result r, const std::string& text) {
        Step& s = mSteps.back();
        if (s.Outcome == Result::Skip) return;
        if (int(r) > int(s.Outcome) && r != Result::Info) s.Outcome = r;
        if (r == Result::Fail && s.Outcome != Result::Fail) s.Outcome = Result::Fail;
        s.Notes.push_back((r == Result::Fail ? "FAIL: " : r == Result::Warn ? "Warning: " : "") + text);
    }
    // Sends a command; on a crash or hang records it and stops the test.
    bool Do(const std::string& command, int timeout = 240) {
        if (mStopped) return false;
        auto reply = mGame.Command(command, timeout);
        if (!reply) {
            mStopped = true;
            std::string status;
            for (int i = 0; i < 20 && status.empty() && !mGame.Hung(); ++i) {
                status = mGame.ExitStatus();
                if (status.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            Note(Result::Fail, mGame.Hung() ? "The game stopped responding during \"" + command + "\"."
                                            : "The game closed or crashed during \"" + command + "\"" +
                                                  (status.empty() ? std::string(".") : " (" + status + ")."));
            if (mPeakMb > 0)
                Note(Result::Info, "It had used up to " + std::to_string(mPeakMb) +
                                       " MB of memory (a game closing with exit code 0 and no crash report can "
                                       "mean the system ran out of memory).");
            mCrashed = true;
            return false;
        }
        mLastReply = *reply;
        int now = 0, peak = 0;
        mGame.Memory(now, peak);
        mPeakMb = std::max(mPeakMb, peak);
        mNowMb = now;
        if (!reply->empty() && reply->back().rfind("err", 0) == 0) {
            Note(Result::Warn, "\"" + command + "\" answered: " + reply->back());
            return false;
        }
        return true;
    }
    UiReading Ui() {
        UiReading r;
        if (!Do("ui") || mLastReply.size() < 2) return r;
        const std::string& line = mLastReply[mLastReply.size() - 2];
        const auto space = line.rfind(' ');
        if (space == std::string::npos) return r;
        r.Context = line.substr(0, space);
        r.Mode = std::atoi(line.c_str() + space + 1);
        return r;
    }
    // A picture of the window: checked for black, kept for the report.
    Image Shot(const std::string& name, bool keep = true) {
        const fs::path ppm = mDir / (name + ".ppm");
        if (!Do("wshot " + U8(ppm))) return {};
        Image img = LoadPpm(ppm);
        std::error_code ec;
        fs::remove(ppm, ec);
        if (img.Empty()) {
            Note(Result::Warn, "couldn't read the picture " + name);
            return img;
        }
        if (keep && SavePng(img, mDir / (name + ".png"))) mSteps.back().Pictures.push_back(name + ".png");
        return img;
    }
    bool NotBlack(const Image& img, const std::string& what) {
        if (img.Empty()) return false;
        if (MeanLuma(img) < 6) {
            Note(Result::Fail, what + " is black.");
            return false;
        }
        return true;
    }
    // A touch-screen menu (Items: mode 5, or 4 before Irene's bell; Gear: 1, or 0).
    void ExpectMenu(std::initializer_list<int> modes, const std::string& what) {
        const auto ui = Ui();
        if (mStopped) return;
        const bool ok = std::find(modes.begin(), modes.end(), ui.Mode) != modes.end();
        if (ok) Note(Result::Pass, what + " (lower-screen mode " + std::to_string(ui.Mode) + ").");
        else
            Note(Result::Fail, what + ": got lower-screen mode " + std::to_string(ui.Mode) + " (" + ui.Context + ").");
    }
    void ExpectField(const std::string& what) {
        const auto ui = Ui();
        if (mStopped) return;
        if (ui.Field()) Note(Result::Pass, what);
        else Note(Result::Fail, what + ": not back in the field (mode " + std::to_string(ui.Mode) + ", " + ui.Context + ").");
    }

    void Soak();
    void WriteReport(double seconds);

    fs::path mBase, mDir;
    int mSoakMinutes;
    int mPeakMb = 0, mNowMb = 0;
    Child mGame;
    std::vector<Step> mSteps;
    std::vector<std::string> mLastReply;
    bool mStopped = false, mCrashed = false, mInGame = false;
    std::string mGpu;
    double mFps = 0;
};

void SelfTest::Soak() {
    Begin("Random play (" + std::to_string(mSoakMinutes) + " min)");
    std::mt19937 rng(uint32_t(std::time(nullptr)));
    auto pick = [&](int n) { return int(rng() % uint32_t(n)); };
    const auto end = Clock::now() + std::chrono::minutes(mSoakMinutes);
    auto nextCheck = Clock::now() + std::chrono::seconds(15);
    int actions = 0, checks = 0, blackInARow = 0, sameInARow = 0;
    const int startMb = mNowMb;
    Image last;
    while (!mStopped && Clock::now() < end) {
        switch (pick(10)) {
        case 0: case 1: case 2: {  // walk somewhere
            const double angle = pick(360) * 3.14159 / 180;
            Do("stick " + std::to_string(int(32767 * std::cos(angle))) + " " +
               std::to_string(int(32767 * std::sin(angle))));
            Do("follow " + std::to_string(30 + pick(90)));
            Do("stick 0 0");
            break;
        }
        case 3: Do(std::string("act ") + "abxy"[pick(4)] + " 6"); Do("follow 20"); break;
        case 4: Do("act items 12"); Do("follow 40"); Do("act b 6"); Do("follow 30"); break;
        case 5: Do("act gear 12"); Do("follow 40"); Do("act b 6"); Do("follow 30"); break;
        case 6: Do("act map_zoom 10"); Do("follow 20"); break;
        case 7: Do("rstick " + std::to_string((pick(200) - 100) / 100.0) + " " + std::to_string((pick(200) - 100) / 100.0) + " 15"); break;
        case 8: Do("act a 6"); Do("follow 60"); Do("act a 6"); Do("follow 30"); break;  // talk / read through
        case 9: Do("menu open"); Do("menu close"); break;
        }
        ++actions;
        if (Clock::now() >= nextCheck) {
            nextCheck = Clock::now() + std::chrono::seconds(15);
            ++checks;
            const auto ui = Ui();
            // Left in a menu: close it so the walking goes on.
            if (!ui.Field() && ui.Mode >= 0 && ui.Mode <= 5) Do("act b 6");
            Image img = Shot("soak-" + std::to_string(checks), checks % 4 == 1);
            blackInARow = MeanLuma(img) < 6 ? blackInARow + 1 : 0;
            sameInARow = !last.Empty() && Difference(img, last) < 0.05 ? sameInARow + 1 : 0;
            if (blackInARow == 3) Note(Result::Warn, "The picture was black for 45 seconds.");
            if (sameInARow == 3) Note(Result::Warn, "The picture didn't change for 45 seconds of input (frozen?).");
            last = std::move(img);
        }
    }
    if (!mStopped) {
        Note(Result::Pass, std::to_string(actions) + " random actions, " + std::to_string(checks) + " checks, no crash.");
        if (startMb > 0)
            Note(Result::Info, "Memory: " + std::to_string(startMb) + " MB when it started, " + std::to_string(mNowMb) +
                                   " MB at the end (the most: " + std::to_string(mPeakMb) + " MB).");
    }
}

int SelfTest::Run() {
    const auto start = Clock::now();
    std::error_code ec;
    fs::remove_all(mDir, ec);
    fs::create_directories(mDir / "save", ec);
    // The test plays on a copy of the saves.  A fresh install has none: then
    // there is no file to go into, and the in-game steps wait for one.
    bool haveSaves = false;
    for (const auto& e : fs::directory_iterator(mBase / "save", ec)) {
        if (!e.is_regular_file()) continue;
        fs::copy_file(e.path(), mDir / "save" / e.path().filename(), ec);
        if (e.path().filename().string().rfind("Save_", 0) == 0) haveSaves = true;
    }

#ifdef _WIN32
    wchar_t exeName[MAX_PATH];
    GetModuleFileNameW(nullptr, exeName, MAX_PATH);
    const fs::path exe = exeName;
#else
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
#endif
    // HUD profiles: every preset fits, and the placement never claims a fit
    // that overlaps (thousands of random profiles, every minimap size).
    {
        Begin("HUD profiles");
        int bad = 0, fitting = 0;
        for (const auto& p : HudPresets())
            for (float k : {0.6f, 0.8f, 1.0f})
                if (!PlaceHud(p, DefaultHudSizes(k)).Fits) {
                    Note(Result::Fail, p.Name + " doesn't fit with the minimap at " + std::to_string(k) + "x.");
                    ++bad;
                }
        std::mt19937 rng(12345);
        for (int n = 0; n < 4000; ++n) {
            HudProfile p;
            for (int i = 0; i < kHudPieceCount; ++i) {
                p.Spot[size_t(i)] = HudSpot(rng() % kHudSpotCount);
                p.Order[size_t(i)] = uint8_t(rng() % 5);
            }
            for (int c = 0; c < kHudSpotCount; ++c) p.StackDown[size_t(c)] = rng() & 1;
            const HudSizes z = DefaultHudSizes(0.6f + 0.05f * float(rng() % 21));
            const HudPlacement pl = PlaceHud(p, z);
            if (!pl.Fits) continue;
            ++fitting;
            for (int i = 0; i < kHudPieceCount; ++i) {
                const HudBox& b = pl.Box[size_t(i)];
                bool wrong = b.X < 0 || b.Y < 0 || b.X + b.W > kHudScreenW || b.Y + b.H > kHudScreenH;
                for (int j = i + 1; j < kHudPieceCount; ++j) wrong |= b.Overlaps(pl.Box[size_t(j)]);
                if (wrong && bad++ < 3) Note(Result::Fail, "A profile said to fit has pieces overlapping or off the screen.");
            }
        }
        if (!bad)
            Note(Result::Pass, "The four presets fit, and " + std::to_string(fitting) +
                                   " random layouts that fit have no pieces overlapping or off the screen.");
    }

    Begin("Start");
    // The player's own data folder (prepared game data, settings, texture
    // packs), wherever it is (RecompLauncher, --user-data).
    if (!mGame.Start(exe, {"--control", "--windowed", "--user-data", U8(mBase), "--save", U8(mDir / "save")},
                     mDir / "game.log")) {
        Note(Result::Fail, "couldn't start the game.");
        WriteReport(0);
        return 1;
    }
    if (!mGame.ReadReply(600)) {
        Note(Result::Fail, "the game didn't start (see game.log).");
        mStopped = mCrashed = true;
    }

    // Title screen (it takes a few seconds, more while shaders compile).
    if (!mStopped) {
        Do("follow 900", 900);
        NotBlack(Shot("01-title"), "The title screen");
        if (!mStopped && mSteps.back().Outcome == Result::Pass) Note(Result::Pass, "The title screen appeared.");
        // The weather vanes for the pause Map page (Irene's travel): nine in
        // Hyrule and thirteen in Lorule, from the game's field data.
        std::ifstream log(mDir / "game.log");
        bool vanes = false;
        for (std::string line; std::getline(log, line);)
            if (const size_t at = line.find("weather vanes: "); at != std::string::npos) {
                vanes = true;
                if (std::atoi(line.c_str() + at + 15) != 22)
                    Note(Result::Fail, "The game data gave " + line.substr(at + 15) + " weather vanes, not 22.");
            }
        if (!vanes) Note(Result::Fail, "The weather vanes weren't loaded (no \"weather vanes:\" line in game.log).");
    }

    if (!mStopped) {
        Begin("File select");
        Do("act a 6");
        Do("follow 240");
        if (NotBlack(Shot("02-file-select"), "The file select")) Note(Result::Pass, "The file select appeared.");
    }

    if (!mStopped && !haveSaves) {
        Begin("Into the game (the last file played)");
        Note(Result::Skip, "No saves yet, so there's no file to go into. Play until the game has saved once, "
                           "then run the self-test again for the in-game checks.");
    } else if (!mStopped) {
        Begin("Into the game (the last file played)");
        Do("act a 6");
        Do("follow 240");
        Do("act a 6");
        Do("follow 900", 600);
        auto ui = Ui();
        if (!ui.Field() && !mStopped) {
            Do("act a 6");
            Do("follow 600", 600);
            ui = Ui();
        }
        const Image img = Shot("03-in-game");
        mInGame = ui.Field();
        if (mInGame) {
            NotBlack(img, "The game");
            Note(Result::Pass, "In the field (lower-screen mode " + std::to_string(ui.Mode) + ").");
        } else if (!mStopped) {
            Note(Result::Warn, "Didn't reach the field (" + ui.Context + "). Is there a save file in the save "
                               "folder? The in-game tests are skipped.");
        }
    }

    const fs::path state = mDir / "start.state";
    if (mInGame && !mStopped) {
        Begin("Save state");
        if (Do("save " + U8(state))) Note(Result::Pass, "Saved.");

        Begin("Walking");
        const Image before = Shot("04-walk-before", false);
        for (const char* dir : {"0 32767", "32767 0", "0 -32767", "-32767 0"}) {
            Do(std::string("stick ") + dir);
            Do("follow 45");
        }
        Do("stick 0 0");
        Do("follow 10");
        const Image after = Shot("04-walk-after");
        if (!mStopped) {
            if (Difference(before, after) > 0.5) Note(Result::Pass, "The view changed as Link walked.");
            else Note(Result::Warn, "The picture barely changed while walking (blocked by a wall, or frozen?).");
        }

        Begin("HUD profiles in the game");
        for (int i = 0; i < int(HudPresets().size()) && !mStopped; ++i) {
            Do("set hud " + std::to_string(i));
            Do("follow 20");
            NotBlack(Shot("04-hud-" + std::to_string(i)), HudPresets()[size_t(i)].Name);
        }
        Do("set hud -1");  // the player's own again
        Do("follow 10");
        if (!mStopped && mSteps.back().Outcome == Result::Pass)
            Note(Result::Pass, "Each preset in the game (pictures).");

        Begin("Screen filters");
        bool vulkan = false;
        {
            std::ifstream log(mDir / "game.log");
            for (std::string line; std::getline(log, line);)
                if (line.find("[gpu] Vulkan:") != std::string::npos) vulkan = true;
        }
        if (!vulkan) Note(Result::Skip, "Needs Vulkan: the software renderer draws the picture without filters.");
        else {
            // Each look changes the picture but keeps its brightness (the
            // patterns are divided by their own mean). All on one game frame
            // (no frames run between the pictures), so off again must be
            // exactly as before.
            const Image off = Shot("04-filter-off", false);
            struct Case {
                const char* Key;
                int Value;
                const char* Name;
                double MaxDarker;  // how much darker it may be (CRT: its corners)
            };
            const Case cases[] = {{"look", 1, "Scanlines", 0.1}, {"look", 2, "LCD grid", 0.1}, {"look", 3, "CRT", 0.15},
                                  {"colours", 1, "3DS colours", 0.1}, {"glow", 2, "Strong glow", 0.05}};
            bool ok = !off.Empty();
            for (const auto& c : cases) {
                if (mStopped) break;
                const std::string key = c.Key;
                Do("set " + key + " " + std::to_string(c.Value));
                const Image img = Shot("04-filter-" + key + "-" + std::to_string(c.Value));
                const double ratio = MeanLuma(off) > 0 ? MeanLuma(img) / MeanLuma(off) : 0;
                if (img.Empty() || Difference(img, off) < 0.5) {
                    Note(Result::Fail, std::string(c.Name) + " didn't change the picture.");
                    ok = false;
                } else if (ratio < 1.0 - c.MaxDarker || ratio > 1.12) {
                    Note(Result::Fail, std::string(c.Name) + " changed the brightness to " +
                                           std::to_string(int(ratio * 100 + 0.5)) + "%.");
                    ok = false;
                }
                Do("set " + key + " 0");
            }
            if (!mStopped) {
                const Image back = Shot("04-filter-off-again", false);
                if (Difference(back, off) > 0.01) {
                    Note(Result::Fail, "With the filters off again the picture isn't as before.");
                    ok = false;
                }
                Do("set look_preset 1");  // Original 3DS: the 3D at 400x240, sharp pixels
                Do("follow 20");
                NotBlack(Shot("04-filter-original-3ds"), "Original 3DS");
                Do("set look_preset 0");
                Do("follow 20");
            }
            if (ok && !mStopped) Note(Result::Pass, "Each look changed the picture and kept its brightness; off again as before.");
        }

        Begin("Items menu (shortcut, then again to close)");
        Do("act items 12");
        Do("follow 40");
        ExpectMenu({5, 4}, "The Items menu opened");
        Shot("05-items");
        Do("act items 12");
        Do("follow 40");
        ExpectField("It closed again.");

        Begin("Gear menu (shortcut, then again to close)");
        Do("act gear 12");
        Do("follow 40");
        ExpectMenu({1, 0}, "The Gear menu opened");
        Shot("06-gear");
        Do("act gear 12");
        Do("follow 40");
        ExpectField("It closed again.");

        Begin("Items menu with Select, closed with B");
        Do("act select 6");
        Do("follow 40");
        ExpectMenu({5, 4}, "Select opened the Items menu");
        Do("act b 6");
        Do("follow 40");
        ExpectField("B closed it.");

        Begin("Map zoom (shortcut)");
        Do("act map_zoom 10");
        Do("follow 30");
        if (NotBlack(Shot("07-map-zoom"), "The picture")) Note(Result::Pass, "Zoomed (see the minimap).");
        Do("act map_zoom 10");
        Do("follow 30");

        Begin("Controller pointer");
        Do("rstick 0.6 0.4 20");
        if (NotBlack(Shot("08-pointer"), "The picture")) Note(Result::Pass, "The touch screen came up with the pointer.");
        Do("rstick 0 0 260");
        ExpectField("The pointer went away again.");
    }

    if (!mStopped) {
        Begin("The port's menu (every page)");
        for (int page = 0; page < 9 && !mStopped; ++page) {
            Do("menu page " + std::to_string(page));
            const Image img = Shot("09-menu-" + std::to_string(page), page == 0 || page == 1 || page == 4 || page == 7);
            if (!mStopped && MeanLuma(img) < 6) Note(Result::Fail, "Menu page " + std::to_string(page) + " is black.");
        }
        Do("menu close");
        if (!mStopped) Note(Result::Pass, "All nine pages drew.");

        Begin("Layouts");
        for (const char* layout : {"stacked", "side", "top", "single"}) {
            Do(std::string("layout ") + layout);
            Do("follow 30");
            NotBlack(Shot(std::string("10-layout-") + layout, std::string(layout) != "single"), std::string("The ") + layout + " layout");
        }
        if (!mStopped) Note(Result::Pass, "Single screen, stacked, side by side, top only.");

        Begin("Resolution, texture filter, texture packs");
        Do("set scale 1");
        Do("follow 60");
        NotBlack(Shot("11-scale-1x"), "At 1x");
        Do("set scale 0");
        Do("follow 60");
        Do("set filter 4");
        Do("follow 60");
        NotBlack(Shot("11-xbrz"), "With the xBRZ filter");
        Do("set filter 0");
        Do("set packs 0");
        Do("follow 30");
        Do("set packs 1");
        Do("follow 30");
        if (!mStopped) Note(Result::Pass, "Changed while playing without trouble.");
    }

    if (mInGame && !mStopped) {
        Begin("Load state");
        if (Do("load " + U8(state), 120)) {
            Do("follow 60");
            ExpectField("Back where the state was saved.");
            Shot("12-state-loaded");
        }
    }

    if (mInGame && !mStopped && mSoakMinutes > 0) Soak();

    if (!mStopped) {
        Begin("Speed");
        const auto t0 = Clock::now();
        Do("follow 600");
        const double s = std::chrono::duration<double>(Clock::now() - t0).count();
        mFps = s > 0 ? 600 / s : 0;
        char text[160];
        std::snprintf(text, sizeof text,
                      "600 frames in %.1f s: %.0f frames per second flat out (the game needs 60).", s, mFps);
        Note(mFps >= 60 ? Result::Pass : Result::Warn, text);
        mGame.Quit();
    } else {
        mGame.Kill();
    }
    WriteReport(std::chrono::duration<double>(Clock::now() - start).count());
    return mCrashed ? 2 : 0;
}

void SelfTest::WriteReport(double seconds) {
    // The game's log: the graphics card, and the crash lines if it crashed.
    std::vector<std::string> crashLines;
    {
        std::ifstream log(mDir / "game.log");
        std::string line;
        while (std::getline(log, line)) {
            // (On Linux a colour code from the line before may lead it.)
            if (const size_t at = line.find("[gpu] Vulkan:"); at != std::string::npos) mGpu = line.substr(at + 14);
            if (line.rfind("[crash]", 0) == 0 || line.find("fatal") != std::string::npos ||
                line.find("the game stopped") != std::string::npos)
                crashLines.push_back(line);
        }
    }
    int pass = 0, warn = 0, fail = 0, skipped = 0;
    for (const auto& s : mSteps)
        (s.Outcome == Result::Fail ? fail : s.Outcome == Result::Warn ? warn : s.Outcome == Result::Skip ? skipped : pass)++;
    const char* verdict = fail      ? "Problems found"
                          : warn    ? "Passed with warnings"
                          : skipped ? "Passed (some steps weren't run)"
                                    : "All tests passed";
    const char* verdictClass = fail ? "fail" : warn ? "warn" : "pass";

    std::ofstream o(mDir / "report.html");
    o << R"(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ALBW self-test</title><style>
:root{--bg:#0f1115;--card:#171a21;--line:#2a2f3a;--text:#e7e9ee;--dim:#9aa1ad;--pass:#4cc38a;--warn:#e6b450;--fail:#f06a6a}
body{margin:0;background:var(--bg);color:var(--text);font:15px/1.5 system-ui,Segoe UI,Roboto,sans-serif}
main{max-width:1100px;margin:0 auto;padding:24px 16px 64px}
h1{font-size:24px;margin:0 0 4px} .dim{color:var(--dim)}
.verdict{display:inline-block;padding:4px 12px;border-radius:999px;font-weight:600;margin:12px 0}
.pass{color:var(--pass)} .warn{color:var(--warn)} .fail{color:var(--fail)} .skip{color:var(--dim)}
.verdict.pass{background:#4cc38a22}.verdict.warn{background:#e6b45022}.verdict.fail{background:#f06a6a22}
.step{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px;margin:12px 0}
.step h2{font-size:16px;margin:0 0 6px;display:flex;gap:10px;align-items:center}
.badge{font-size:12px;font-weight:700;border-radius:6px;padding:1px 8px;border:1px solid currentColor}
ul{margin:4px 0 0 18px;padding:0} .shots{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
.shots img{width:320px;max-width:100%;border-radius:6px;border:1px solid var(--line)}
pre{background:#0b0d11;border:1px solid var(--line);border-radius:8px;padding:10px;overflow:auto;font-size:13px}
</style></head><body><main>
<h1>A Link Between Worlds &mdash; self-test</h1>)";
    char when[64];
    const std::time_t now = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", std::localtime(&now));
    o << "<div class=dim>" << when << " &middot; " << Html(mGpu.empty() ? "graphics card not reported" : mGpu)
      << " &middot; " << int(seconds / 60) << " min " << int(seconds) % 60 << " s</div>\n";
    o << "<div class=\"verdict " << verdictClass << "\">" << verdict << "</div> <span class=dim>" << pass
      << " passed, " << warn << " with warnings, " << fail << " failed"
      << (skipped ? ", " + std::to_string(skipped) + " not run" : std::string()) << "</span>\n";
    if (!crashLines.empty()) {
        o << "<div class=step><h2 class=fail>Crash report</h2><p class=dim>Send this folder's game.log "
             "(it says where the game crashed).</p><pre>";
        for (const auto& l : crashLines) o << Html(l) << "\n";
        o << "</pre></div>\n";
    }
    for (const auto& s : mSteps) {
        const char* c = s.Outcome == Result::Fail ? "fail" : s.Outcome == Result::Warn ? "warn"
                      : s.Outcome == Result::Skip ? "skip" : "pass";
        const char* label = s.Outcome == Result::Fail ? "FAIL" : s.Outcome == Result::Warn ? "WARN"
                          : s.Outcome == Result::Skip ? "SKIP" : "PASS";
        o << "<div class=step><h2><span class=\"badge " << c << "\">" << label << "</span>" << Html(s.Name)
          << "</h2><ul>";
        for (const auto& n : s.Notes) o << "<li>" << Html(n) << "</li>";
        o << "</ul>";
        if (!s.Pictures.empty()) {
            o << "<div class=shots>";
            for (const auto& p : s.Pictures) o << "<a href=\"" << p << "\"><img src=\"" << p << "\" alt=\"\"></a>";
            o << "</div>";
        }
        o << "</div>\n";
    }
    o << "<p class=dim>The test played on a copy of your saves (selftest/save); your own saves weren't "
         "touched. game.log in this folder has the game's messages.</p></main></body></html>\n";
    o.close();
    std::fprintf(stderr, "[selftest] %s: %s\n", verdict, U8(mDir / "report.html").c_str());
}

}  // namespace

int RunSelfTest(const fs::path& baseDir, int soakMinutes) {
    SelfTest test(baseDir, soakMinutes);
    const int result = test.Run();
    const fs::path report = baseDir / "selftest" / "report.html";
#ifdef _WIN32
    if (!std::getenv("ALBW_NO_CRASH_DIALOG"))
        ShellExecuteW(nullptr, L"open", report.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
    return result;
}

}  // namespace albw
