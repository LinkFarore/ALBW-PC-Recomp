// See albw_crashlog.h.
#include "albw_crashlog.h"

#include <csignal>
#include <cstdarg>
#include <exception>
#include <cstdlib>
#include <cstdio>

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
    for (int frame = 0; frame < 48; ++frame) {
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr);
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

#include <execinfo.h>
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

void OnSignal(int sig) {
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
    void* frames[48];
    const int count = backtrace(frames, 48);
    if (gLogFd >= 0) backtrace_symbols_fd(frames, count, gLogFd);
    if (gSessionFd >= 0) backtrace_symbols_fd(frames, count, gSessionFd);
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
