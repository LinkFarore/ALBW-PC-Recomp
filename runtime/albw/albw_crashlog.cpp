// See albw_crashlog.h.
#include "albw_crashlog.h"

#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <exception>
#include <cstdlib>
#include <cstdio>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace albw {
namespace {

// ---- Naming the game functions on a crash's stack ----
// albw-functions.map next to the program (tools/make_function_map.py, made
// from the unstripped build when packaging) lists where each recompiled game
// function lies in the program. Read here with open/read and fixed buffers
// only: this runs inside the crash handler.
constexpr int kMaxFrames = 48;
struct GameName {
    char Text[120] = {};  // "game function nnMain at 0x00100C90 (usa)"; empty: not in one
};

enum class MapState { Missing, OtherBuild, CutShort, Read };

int ReadSome(int fd, char* buffer, unsigned size) {
#ifdef _WIN32
    return _read(fd, buffer, size);
#else
    return int(::read(fd, buffer, size));
#endif
}

uint64_t ParseHex(const char*& p) {
    uint64_t value = 0;
    for (;; ++p) {
        const char c = *p;
        if (c >= '0' && c <= '9') value = value * 16 + uint64_t(c - '0');
        else if (c >= 'a' && c <= 'f') value = value * 16 + uint64_t(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') value = value * 16 + uint64_t(c - 'A' + 10);
        else return value;
    }
}

// One entry line: sets the name of every offset at or past it (lines are
// sorted, so the last line at or before an offset is its own).
void MapLine(const char* line, const uint64_t* offsets, int count, GameName* names) {
    const char* p = line;
    const uint64_t start = ParseHex(p);
    if (p == line || std::strncmp(p, " -", 2) != 0) return;
    p += 2;
    char text[sizeof(GameName::Text)] = {};
    if (*p == ' ') {
        // " <region> <address> <name>"
        char region[8] = {}, address[12] = {}, name[80] = {};
        int field = 0;
        size_t length = 0;
        for (++p; *p; ++p) {
            if (*p == ' ' && field < 2) {
                ++field, length = 0;
                continue;
            }
            char* dst = field == 0 ? region : field == 1 ? address : name;
            const size_t cap = field == 0 ? sizeof region : field == 1 ? sizeof address : sizeof name;
            if (length + 1 < cap) dst[length++] = *p;
        }
        std::snprintf(text, sizeof text, "game function %s at 0x%s (%s)", name, address, region);
    }
    for (int i = 0; i < count; ++i)
        if (offsets[i] != UINT64_MAX && start <= offsets[i]) std::memcpy(names[i].Text, text, sizeof text);
}

// Reads the map from `fd` and names each offset (UINT64_MAX: not in the
// program). `anchor` is InstallCrashHandler's offset and `codeSize` the
// program's code size: both must match the map's first line.
MapState NameGameFrames(int fd, uint64_t anchor, uint64_t codeSize, const uint64_t* offsets, int count,
                        GameName* names) {
    if (fd < 0) return MapState::Missing;
    static char buffer[1 << 16];
    static char line[512];
    size_t length = 0;
    bool header = true;
    uint64_t last = 0;
    for (int i = 0; i < count; ++i)
        if (offsets[i] != UINT64_MAX && offsets[i] > last) last = offsets[i];
    // One whole line (no line ending); false once nothing more is needed.
    MapState result = MapState::CutShort;
    auto take = [&]() -> bool {
        line[length] = 0;
        length = 0;
        if (header) {
            static const char kHeader[] = "albw-function-map 2 ";
            if (std::strncmp(line, kHeader, sizeof kHeader - 1) != 0) {
                result = MapState::OtherBuild;
                return false;
            }
            const char* p = line + sizeof kHeader - 1;
            const uint64_t mapAnchor = ParseHex(p);
            if (*p == ' ') ++p;
            if (mapAnchor != anchor || ParseHex(p) != codeSize) {
                result = MapState::OtherBuild;
                return false;
            }
            header = false;
            return true;
        }
        if (std::strncmp(line, "end ", 4) == 0) {
            // Past the program's code: those frames aren't the game's.
            const char* p = line + 4;
            const uint64_t end = ParseHex(p);
            for (int i = 0; i < count; ++i)
                if (offsets[i] != UINT64_MAX && offsets[i] >= end) names[i].Text[0] = 0;
            result = MapState::Read;
            return false;
        }
        const char* p = line;
        if (ParseHex(p) > last) {
            result = MapState::Read;  // past every offset asked about
            return false;
        }
        MapLine(line, offsets, count, names);
        return true;
    };
    for (;;) {
        const int got = ReadSome(fd, buffer, sizeof buffer);
        if (got <= 0) break;
        for (int i = 0; i < got; ++i) {
            const char c = buffer[i];
            if (c == '\r') continue;
            if (c != '\n') {
                if (length + 1 < sizeof line) line[length++] = c;
                continue;
            }
            if (!take()) return result;
        }
    }
    if (length > 0 && !take()) return result;  // a last line without a line ending
    return header ? MapState::OtherBuild : result;
}

// The summary line about the innermost game function on the stack
// (`crashFrame`: the frame of the instruction that crashed).
void GameSummary(MapState state, const GameName* names, int count, int crashFrame, char* out, size_t size) {
    switch (state) {
    case MapState::Missing:
        std::snprintf(out, size, "[crash] albw-functions.map isn't next to the program: game functions can't be named\n");
        return;
    case MapState::OtherBuild:
        std::snprintf(out, size, "[crash] albw-functions.map is from another build: game functions not named\n");
        return;
    case MapState::CutShort:
        std::snprintf(out, size, "[crash] albw-functions.map is incomplete: game functions not named\n");
        return;
    case MapState::Read: break;
    }
    for (int i = 0; i < count; ++i)
        if (names[i].Text[0]) {
            if (i <= crashFrame)
                std::snprintf(out, size, "[crash] in the game's code: %s (frame #%02d)\n", names[i].Text, i);
            else
                std::snprintf(out, size, "[crash] in the port's code, called from the game's %s (frame #%02d)\n",
                              names[i].Text + 5, i);  // "function ..." without "game "
            return;
        }
    std::snprintf(out, size, "[crash] no game function on the stack: the crash is in the port's own code\n");
}

}  // namespace
}  // namespace albw

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>

#include <string>
#include <thread>

namespace albw {

namespace {

// CRT file descriptors: the original console (stderr) and the log file.
int gConsoleFd = -1;
int gLogFd = -1;
int gSessionFd = -1;  // the same text in logs/albw_<date-time>.log
volatile LONG gTeeRunning = 0;  // the thread copying the redirected stdout/stderr to both
std::wstring gLogName = L"albw.log";  // for the crash box

void WriteBoth(const char* data, unsigned size) {
    if (gConsoleFd >= 0) _write(gConsoleFd, data, size);
    if (gLogFd >= 0) _write(gLogFd, data, size);
    if (gSessionFd >= 0) _write(gSessionFd, data, size);
}

void Logf(const char* format, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n > 0) WriteBoth(buffer, unsigned(n < int(sizeof buffer) ? n : int(sizeof buffer) - 1));
}

// Module name and offset for an address ("albw.exe+0x123abc").
void Where(void* address, char* out, size_t size) {
    HMODULE module = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address), &module) && module) {
        char name[MAX_PATH] = {};
        GetModuleFileNameA(module, name, MAX_PATH);
        const char* base = name;
        for (const char* p = name; *p; ++p)
            if (*p == '\\' || *p == '/') base = p + 1;
        snprintf(out, size, "%s+0x%llx", base,
                 (unsigned long long)(static_cast<char*>(address) - reinterpret_cast<char*>(module)));
    } else {
        snprintf(out, size, "%p", address);
    }
}

LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
    static volatile LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    const auto* record = info->ExceptionRecord;
    char where[MAX_PATH + 32];
    Where(record->ExceptionAddress, where, sizeof where);
    Logf("\n[crash] exception 0x%08lX at %s (thread %lu)\n", record->ExceptionCode, where, GetCurrentThreadId());
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        Logf("[crash] %s address 0x%llx\n", record->ExceptionInformation[0] == 1 ? "writing" : "reading",
             (unsigned long long)record->ExceptionInformation[1]);
    // Walk the faulting thread's stack (x64 unwind data, no symbols needed).
    CONTEXT context = *info->ContextRecord;
    DWORD64 frames[kMaxFrames] = {};
    int count = 0;
    for (int frame = 0; frame < kMaxFrames; ++frame) {
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr);
        frames[count++] = context.Rip;
        Where(reinterpret_cast<void*>(context.Rip), where, sizeof where);
        Logf("[crash]   #%02d %s\n", frame, where);
        if (!function) {
            // A leaf function: the return address is on top of the stack.
            if (!context.Rsp) break;
            context.Rip = *reinterpret_cast<DWORD64*>(context.Rsp);
            context.Rsp += 8;
        } else {
            void* handlerData = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, context.Rip, function, &context, &handlerData,
                             &establisher, nullptr);
        }
        if (!context.Rip) break;
    }
    // Which game function each frame is in (offsets into this program; a
    // return address is looked up one byte back, inside its call).
    const auto base = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
    uint64_t offsets[kMaxFrames];
    for (int i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        const bool ours = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                 GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                             reinterpret_cast<LPCWSTR>(frames[i]), &module) &&
                          reinterpret_cast<DWORD64>(module) == base;
        offsets[i] = ours ? frames[i] - base - (i > 0 ? 1 : 0) : UINT64_MAX;
    }
    static GameName names[kMaxFrames];
    wchar_t mapPath[MAX_PATH + 32] = {};
    const DWORD pathLength = GetModuleFileNameW(nullptr, mapPath, MAX_PATH);
    int mapFd = -1;
    if (pathLength > 0 && pathLength < MAX_PATH) {
        wchar_t* slash = wcsrchr(mapPath, L'\\');
        if (slash) {
            wcscpy(slash + 1, L"albw-functions.map");
            _wsopen_s(&mapFd, mapPath, _O_RDONLY | _O_BINARY, _SH_DENYNO, 0);
        }
    }
    const uint64_t anchor = reinterpret_cast<DWORD64>(&InstallCrashHandler) - base;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + DWORD64(dos->e_lfanew));
    const MapState state = NameGameFrames(mapFd, anchor, nt->OptionalHeader.SizeOfCode, offsets, count, names);
    if (mapFd >= 0) _close(mapFd);
    for (int i = 0; i < count; ++i)
        if (names[i].Text[0]) Logf("[crash]   #%02d %s\n", i, names[i].Text);
    char summary[200];
    GameSummary(state, names, count, 0, summary, sizeof summary);
    Logf("%s", summary);
    if (gLogFd >= 0) _commit(gLogFd);
    if (gSessionFd >= 0) _commit(gSessionFd);
    if (!std::getenv("ALBW_NO_CRASH_DIALOG")) {
        const std::wstring text = L"A Link Between Worlds crashed.\n\nThe log says where:\n" + gLogName +
                                  L"\n\nPlease send it along with what you were doing.";
        MessageBoxW(nullptr, text.c_str(), L"A Link Between Worlds", MB_OK | MB_ICONERROR);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

void StartLogFile(const std::filesystem::path& path, const std::filesystem::path& session) {
    // Keep the previous run's log (a crash report is in it when the player
    // starts again to see what happened).  A log that can't be moved aside
    // or opened is still in use (another copy of the game is running): this
    // run gets its own, albw-<process id>.log, rather than writing over it.
    std::error_code ec;
    auto previous = path;
    previous.replace_extension(".previous" + path.extension().string());
    bool inUse = false;
    if (std::filesystem::exists(path, ec)) {
        std::filesystem::rename(path, previous, ec);
        inUse = bool(ec);
    }
    auto open = [](const std::filesystem::path& p) {
        int fd = -1;
        // Others may read it while the game runs, but not write to it.
        _wsopen_s(&fd, p.wstring().c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _SH_DENYWR,
                  _S_IREAD | _S_IWRITE);
        return fd;
    };
    if (!inUse) gLogFd = open(path);
    if (gLogFd < 0) {
        auto own = path;
        own.replace_filename(path.stem().string() + "-" + std::to_string(GetCurrentProcessId()) +
                             path.extension().string());
        gLogFd = open(own);
    }
    if (gLogFd < 0) return;
    gLogName = path.wstring();
    if (!session.empty()) {
        std::error_code e;
        std::filesystem::create_directories(session.parent_path(), e);
        gSessionFd = open(session);
    }
    std::fflush(stdout);
    std::fflush(stderr);
    // A Windows (GUI) program started from Explorer has no stdout/stderr at
    // all (_fileno gives -2), and _dup2 onto them would fail: give them a
    // file first so they can be redirected into the log.
    if (_fileno(stdout) < 0) std::freopen("NUL", "w", stdout);
    if (_fileno(stderr) < 0) std::freopen("NUL", "w", stderr);
    gConsoleFd = _dup(_fileno(stderr));  // where stderr went: the console (or nowhere)
    // stdout and stderr into a pipe; a thread copies it to the console and the file.
    int fds[2];
    if (_pipe(fds, 1 << 16, _O_BINARY | _O_NOINHERIT) != 0) return;
    _dup2(fds[1], _fileno(stderr));
    _dup2(fds[1], _fileno(stdout));
    _close(fds[1]);
    setvbuf(stderr, nullptr, _IONBF, 0);
    setvbuf(stdout, nullptr, _IOLBF, 4096);
    gTeeRunning = 1;
    std::thread([readFd = fds[0]] {
        char buffer[4096];
        int n = 0;
        while ((n = _read(readFd, buffer, sizeof buffer)) > 0) WriteBoth(buffer, unsigned(n));
        InterlockedExchange(&gTeeRunning, 0);
    }).detach();
}

// abort() and std::terminate don't raise an exception: report them too.
void OnAbort(int) {
    Logf("\n[crash] the game aborted (abort or an unhandled C++ exception)\n");
    void* frames[48];
    const USHORT n = RtlCaptureStackBackTrace(1, 48, frames, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        char where[MAX_PATH + 32];
        Where(frames[i], where, sizeof where);
        Logf("[crash]   #%02u %s\n", unsigned(i), where);
    }
    if (gLogFd >= 0) _commit(gLogFd);
    if (gSessionFd >= 0) _commit(gSessionFd);
    _exit(3);
}

void InstallCrashHandler() {
    if (gConsoleFd < 0) gConsoleFd = _fileno(stderr);
    SetUnhandledExceptionFilter(OnCrash);
    std::signal(SIGABRT, OnAbort);
    std::set_terminate([] { OnAbort(0); });
    // A normal exit leaves a line too, so an unexpected close can be told
    // from a crash.
    std::atexit([] {
        // Let the copying thread finish what's still in the pipe first.
        if (gTeeRunning) {
            std::fflush(stdout);
            std::fflush(stderr);
            // The pipe's write ends are let go (onto NUL, not closed: a
            // destructor's open() could otherwise get these numbers).
            const int nul = _open("NUL", _O_WRONLY);
            if (nul >= 0) {
                _dup2(nul, _fileno(stdout));
                _dup2(nul, _fileno(stderr));
                _close(nul);
            }
            for (int i = 0; i < 50 && gTeeRunning; ++i) Sleep(10);  // at most half a second
        }
        Logf("[exit] the game closed normally\n");
    });
}

}  // namespace albw

#else

#include <elf.h>
#include <execinfo.h>
// The ELF header: where this (position-independent) program was loaded.
extern "C" const char __ehdr_start[] __attribute__((weak));
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <thread>

namespace albw {

namespace {
int gConsoleFd = -1;
int gLogFd = -1;
int gSessionFd = -1;  // the same text in logs/albw_<date-time>.log
int gPipeRead = -1;   // the copying thread's end (drained by the crash handler)
std::atomic<bool> gTeeRunning{false};

void WriteAll(int fd, const char* data, size_t size) {
    while (fd >= 0 && size > 0) {
        const ssize_t n = ::write(fd, data, size);
        if (n <= 0) return;
        data += n;
        size -= size_t(n);
    }
}

// The size of the program's executable segment (as tools/make_function_map.py reads it).
uint64_t CodeSize() {
    const auto* header = reinterpret_cast<const Elf64_Ehdr*>(__ehdr_start);
    const auto* segments = reinterpret_cast<const Elf64_Phdr*>(__ehdr_start + header->e_phoff);
    for (int i = 0; i < header->e_phnum; ++i)
        if (segments[i].p_type == PT_LOAD && (segments[i].p_flags & PF_X)) return segments[i].p_memsz;
    return 0;
}

void OnSignal(int sig) {
    // A second thread crashing meanwhile waits: the buffers below are shared.
    static std::atomic<bool> once{false};
    if (once.exchange(true)) {
        for (;;) pause();
    }
    // What's still in the pipe first (the copying thread dies with _exit).
    if (gPipeRead >= 0) {
        fcntl(gPipeRead, F_SETFL, fcntl(gPipeRead, F_GETFL) | O_NONBLOCK);
        char buffer[4096];
        ssize_t got = 0;
        while ((got = ::read(gPipeRead, buffer, sizeof buffer)) > 0) {
            WriteAll(gLogFd, buffer, size_t(got));
            WriteAll(gSessionFd, buffer, size_t(got));
            WriteAll(gConsoleFd, buffer, size_t(got));
        }
    }
    char line[96];
    const int n = std::snprintf(line, sizeof line, "\n[crash] the game stopped on signal %d (%s)\n", sig,
                                sig == SIGSEGV ? "a bad memory access" : sig == SIGABRT ? "abort" : "fault");
    WriteAll(gLogFd, line, size_t(n));
    WriteAll(gSessionFd, line, size_t(n));
    WriteAll(gConsoleFd, line, size_t(n));
    void* frames[kMaxFrames];
    const int count = backtrace(frames, kMaxFrames);
    if (gLogFd >= 0) backtrace_symbols_fd(frames, count, gLogFd);
    if (gSessionFd >= 0) backtrace_symbols_fd(frames, count, gSessionFd);
    // Which game function each frame is in (see the Windows handler).
    const auto base = reinterpret_cast<uintptr_t>(__ehdr_start);
    if (base) {
        uint64_t offsets[kMaxFrames];
        for (int i = 0; i < count; ++i) {
            const auto address = reinterpret_cast<uintptr_t>(frames[i]);
            // Frames 0 and 1 are this handler and the signal trampoline, 2 the
            // instruction that crashed; later ones are return addresses,
            // looked up one byte back (inside their call).
            offsets[i] = address > base ? address - base - (i > 2 ? 1 : 0) : UINT64_MAX;
        }
        static GameName names[kMaxFrames];
        static char mapPath[4096 + 32];
        int mapFd = -1;
        const ssize_t pathLength = ::readlink("/proc/self/exe", mapPath, 4096);
        if (pathLength > 0) {
            mapPath[pathLength] = 0;
            char* slash = std::strrchr(mapPath, '/');
            if (slash) {
                std::strcpy(slash + 1, "albw-functions.map");
                mapFd = ::open(mapPath, O_RDONLY | O_CLOEXEC);
            }
        }
        const uint64_t anchor = reinterpret_cast<uintptr_t>(&InstallCrashHandler) - base;
        const MapState state = NameGameFrames(mapFd, anchor, CodeSize(), offsets, count, names);
        if (mapFd >= 0) ::close(mapFd);
        for (int i = 0; i < count; ++i)
            if (names[i].Text[0]) {
                char text[200];
                const int n = std::snprintf(text, sizeof text, "[crash]   #%02d %s\n", i, names[i].Text);
                WriteAll(gLogFd, text, size_t(n));
                WriteAll(gSessionFd, text, size_t(n));
            }
        char summary[200];
        GameSummary(state, names, count, 2, summary, sizeof summary);
        WriteAll(gLogFd, summary, std::strlen(summary));
        WriteAll(gSessionFd, summary, std::strlen(summary));
        WriteAll(gConsoleFd, summary, std::strlen(summary));
    }
    if (gLogFd >= 0) fsync(gLogFd);
    if (gSessionFd >= 0) fsync(gSessionFd);
    _exit(3);
}
}  // namespace

// Linux: the same as on Windows, without a console question: the terminal
// (if any) still gets everything, through a copying thread.
void StartLogFile(const std::filesystem::path& path, const std::filesystem::path& session) {
    // stdin/stdout/stderr closed at start: hold 0-2 so the log's number isn't one of them.
    for (int fd = ::open("/dev/null", O_RDWR); fd >= 0 && fd <= 2; fd = ::open("/dev/null", O_RDWR)) {}
    std::error_code ec;
    auto previous = path;
    previous.replace_extension(".previous" + path.extension().string());
    if (std::filesystem::exists(path, ec)) std::filesystem::rename(path, previous, ec);
    gLogFd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (gLogFd < 0) return;
    if (!session.empty()) {
        std::filesystem::create_directories(session.parent_path(), ec);
        gSessionFd = ::open(session.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    }
    std::signal(SIGPIPE, SIG_IGN);  // a closed terminal mustn't stop the game
    std::fflush(stdout);
    std::fflush(stderr);
    gConsoleFd = ::fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
    int fds[2];
    // Close-on-exec: programs the game starts (the file manager) don't keep the pipe.
    if (::pipe2(fds, O_CLOEXEC) != 0) return;
    gPipeRead = fds[0];
    ::dup2(fds[1], STDERR_FILENO);
    ::dup2(fds[1], STDOUT_FILENO);
    ::close(fds[1]);
    setvbuf(stderr, nullptr, _IONBF, 0);
    setvbuf(stdout, nullptr, _IOLBF, 4096);
    gTeeRunning = true;
    std::thread([readFd = fds[0]] {
        char buffer[4096];
        ssize_t n = 0;
        while ((n = ::read(readFd, buffer, sizeof buffer)) > 0) {
            WriteAll(gLogFd, buffer, size_t(n));
            WriteAll(gSessionFd, buffer, size_t(n));
            WriteAll(gConsoleFd, buffer, size_t(n));
        }
        gTeeRunning = false;
    }).detach();
}

void InstallCrashHandler() {
    if (gConsoleFd < 0) gConsoleFd = ::dup(STDERR_FILENO);
    {
        void* warm[2];
        backtrace(warm, 2);  // loads what it needs now, not inside the handler
    }
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) std::signal(sig, OnSignal);
    std::atexit([] {
        if (gTeeRunning) {
            std::fflush(stdout);
            std::fflush(stderr);
            // Onto /dev/null rather than closed (see the Windows version).
            const int null = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
            if (null >= 0) {
                ::dup2(null, STDOUT_FILENO);
                ::dup2(null, STDERR_FILENO);
                ::close(null);
            }
            for (int i = 0; i < 50 && gTeeRunning; ++i) usleep(10000);
        }
        static const char kLine[] = "[exit] the game closed normally\n";
        WriteAll(gLogFd, kLine, sizeof kLine - 1);
        WriteAll(gSessionFd, kLine, sizeof kLine - 1);
    });
}

}  // namespace albw

#endif

#include <algorithm>
#include <chrono>
#include <ctime>
#include <vector>

namespace albw {

std::filesystem::path SessionLogPath(const std::filesystem::path& folder) {
    const std::time_t now = std::time(nullptr);
    char stamp[32] = "unknown";
    if (const std::tm* local = std::localtime(&now)) std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H-%M-%S", local);
    return folder / (std::string("albw_") + stamp + ".log");
}

void PruneSessionLogs(const std::filesystem::path& folder, size_t keep) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> logs;
    for (const auto& entry : fs::directory_iterator(folder, ec))
        if (entry.is_regular_file(ec) && entry.path().extension() == ".log" &&
            entry.path().filename().string().rfind("albw_", 0) == 0)
            logs.push_back(entry.path());
    std::sort(logs.begin(), logs.end());  // the names sort by time
    while (logs.size() > keep) {
        fs::remove(logs.front(), ec);
        logs.erase(logs.begin());
    }
}

}  // namespace albw
