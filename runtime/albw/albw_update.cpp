// See albw_update.h.
#include "albw_update.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

#include <lodepng.h>
#include <cryptopp/sha.h>

#ifndef ALBW_UPDATE_REPO
#define ALBW_UPDATE_REPO "LinkFarore/ALBW-PC-Recomp"
#endif

namespace fs = std::filesystem;

namespace albw {

int CompareVersions(const std::string& a, const std::string& b) {
    auto parts = [](std::string s) {
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
        std::vector<int> out;
        std::stringstream in(s);
        std::string piece;
        while (std::getline(in, piece, '.')) out.push_back(std::atoi(piece.c_str()));
        while (out.size() < 3) out.push_back(0);
        return out;
    };
    const auto x = parts(a), y = parts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

namespace {

// ---- Zip (store and deflate, as made by `zip`) ----

uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

// Calls `file(name, data)` for every file in the archive; "" or an error.
std::string ReadZip(const std::vector<uint8_t>& zip,
                    const std::function<std::string(const std::string&, const std::vector<uint8_t>&)>& file) {
    const size_t n = zip.size();
    if (n < 22) return "the download isn't a zip file";
    size_t eocd = std::string::npos;
    for (size_t i = n - 22 + 1; i-- > 0 && n - i <= 22 + 65535;)
        if (U32(&zip[i]) == 0x06054B50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return "the download isn't a zip file";
    const uint16_t count = U16(&zip[eocd + 10]);
    size_t at = U32(&zip[eocd + 16]);
    for (uint16_t e = 0; e < count; ++e) {
        if (at + 46 > n || U32(&zip[at]) != 0x02014B50) return "the zip file is damaged";
        const uint16_t method = U16(&zip[at + 10]);
        const uint32_t crc = U32(&zip[at + 16]);
        const uint32_t packed = U32(&zip[at + 20]), size = U32(&zip[at + 24]);
        const uint16_t nameLen = U16(&zip[at + 28]), extraLen = U16(&zip[at + 30]), commentLen = U16(&zip[at + 32]);
        const uint32_t local = U32(&zip[at + 42]);
        if (at + 46 + nameLen > n) return "the zip file is damaged";
        const std::string name(reinterpret_cast<const char*>(&zip[at + 46]), nameLen);
        at += 46 + nameLen + extraLen + commentLen;
        if (name.empty() || name.back() == '/') continue;  // a folder
        if (local + 30 > n || U32(&zip[local]) != 0x04034B50) return "the zip file is damaged";
        const size_t data = local + 30 + U16(&zip[local + 26]) + U16(&zip[local + 28]);
        if (data + packed > n) return "the zip file is damaged";
        std::vector<uint8_t> out;
        if (method == 0) {
            out.assign(zip.begin() + data, zip.begin() + data + packed);
        } else if (method == 8) {
            unsigned char* buffer = nullptr;
            size_t got = 0;
            LodePNGDecompressSettings settings;
            lodepng_decompress_settings_init(&settings);
            if (lodepng_inflate(&buffer, &got, &zip[data], packed, &settings) != 0) {
                std::free(buffer);
                return "couldn't unpack " + name;
            }
            out.assign(buffer, buffer + got);
            std::free(buffer);
        } else {
            return "the zip file uses an unknown compression (" + name + ")";
        }
        if (out.size() != size || lodepng_crc32(out.data(), out.size()) != crc)
            return name + " is damaged (the download may be incomplete)";
        if (auto error = file(name, out); !error.empty()) return error;
    }
    return "";
}

#ifdef _WIN32

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string LastError(const char* what) {
    return std::string(what) + " (error " + std::to_string(GetLastError()) + ")";
}

// GET `url` into `out` (redirects followed).  "" or an error.  `cancel`
// stops it between reads (WinHTTP's synchronous calls mustn't have their
// handle closed from another thread).
std::string HttpGet(const std::string& url, std::vector<uint8_t>& out, const wchar_t* accept,
                    const std::atomic<bool>& cancel,
                    const std::function<void(uint64_t done, uint64_t total)>& progress = {}) {
    out.clear();
    std::wstring wurl = Wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    wchar_t host[256] = {}, path[4096] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) return LastError("bad address");
    const std::wstring agent = Wide(std::string("ALBW-PC-Recomp/") +
#ifdef ALBW_VERSION
                                    ALBW_VERSION
#else
                                    "dev"
#endif
    );
    HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)  // before Windows 8.1
        session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return LastError("couldn't start the connection");
    WinHttpSetTimeouts(session, 15000, 15000, 30000, 60000);
    std::string error;
    HINTERNET connect = WinHttpConnect(session, host, parts.nPort, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                                : nullptr;
    std::wstring headers = std::wstring(L"Accept: ") + accept + L"\r\n";
    if (!request) {
        error = LastError("couldn't reach the server");
    } else if (!WinHttpSendRequest(request, headers.c_str(), DWORD(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
               !WinHttpReceiveResponse(request, nullptr)) {
        error = LastError("couldn't reach the server (are you online?)");
    } else {
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &size, WINHTTP_NO_HEADER_INDEX);
        DWORD length = 0;
        size = sizeof length;
        const bool haveLength =
            WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &length, &size, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) {
            error = "the server answered " + std::to_string(status);
        } else {
            if (haveLength) out.reserve(length);
            for (;;) {
                if (cancel) {
                    error = "cancelled";
                    break;
                }
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available)) {
                    error = LastError("the download was cut off");
                    break;
                }
                if (available == 0) break;
                const size_t old = out.size();
                out.resize(old + available);
                DWORD got = 0;
                if (!WinHttpReadData(request, out.data() + old, available, &got)) {
                    error = LastError("the download was cut off");
                    break;
                }
                out.resize(old + got);
                if (progress) progress(out.size(), haveLength ? length : 0);
            }
            if (error.empty() && haveLength && out.size() != length) error = "the download was cut off";
        }
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return error;
}

fs::path ProgramPath() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (n < buffer.size()) {
            buffer.resize(n);
            return fs::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
}

#endif

// A JSON field as a string / number, or the fallback when it's missing,
// null or another type (GitHub sends null for an asset without a digest).
std::string Str(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}
uint64_t U64(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number_unsigned() ? it->get<uint64_t>() : 0;
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

#ifdef _WIN32
std::string Sha256Hex(const std::vector<uint8_t>& data) {
    CryptoPP::SHA256 hash;
    uint8_t digest[CryptoPP::SHA256::DIGESTSIZE];
    hash.CalculateDigest(digest, data.data(), data.size());
    static const char* kHex = "0123456789abcdef";
    std::string out;
    for (uint8_t b : digest) out += kHex[b >> 4], out += kHex[b & 15];
    return out;
}
#endif

}  // namespace

Updater::Updater(fs::path baseDir, std::string currentVersion)
    : mBase(std::move(baseDir)), mCurrent(std::move(currentVersion)) {}

Updater::~Updater() {
    if (mJob) {
        // Waits only if the worker is unpacking or swapping files (it holds
        // the lock then); a worker still on the network finishes by itself.
        std::lock_guard lock(mJob->Lock);
        mJob->OwnerGone = true;
        mJob->Cancel = true;
    }
    if (mThread.joinable()) mThread.detach();
}

void Updater::CleanUp() {
    std::error_code ec;
#ifdef _WIN32
    fs::path old = ProgramPath();
    old += ".old";
    fs::remove(old, ec);
#endif
    fs::remove_all(mBase / "update", ec);
}

std::string Updater::Latest() const {
    std::lock_guard lock(mMutex);
    return mLatest;
}
bool Updater::CanInstall() const {
    std::lock_guard lock(mMutex);
    return !mAssetUrl.empty() && mAssetSha256.size() == 64 && CompareVersions(mLatest, mCurrent) > 0;
}
uint64_t Updater::DownloadSize() const {
    std::lock_guard lock(mMutex);
    return mAssetSize;
}
float Updater::Progress() const { return mJob ? mJob->Progress.load() : 0.0f; }
std::string Updater::Notes() const {
    std::lock_guard lock(mMutex);
    return mNotes;
}
std::string Updater::Error() const {
    std::lock_guard lock(mMutex);
    return mError;
}
std::string Updater::ReleasesPage() const { return "https://github.com/" ALBW_UPDATE_REPO "/releases/latest"; }

void Updater::Fail(const std::string& error) {
    {
        std::lock_guard lock(mMutex);
        mError = error;
    }
    std::fprintf(stderr, "[update] %s\n", error.c_str());
    mState = State::Failed;
}

void Updater::Run(void (Updater::*job)(Job&)) {
    if (mThread.joinable()) mThread.join();  // the last one has finished (not Busy)
    auto shared = std::make_shared<Job>();
    mJob = shared;
    mThread = std::thread([this, shared, job] {
        try {
            (this->*job)(*shared);
        } catch (const std::exception& e) {
            std::lock_guard lock(shared->Lock);
            if (!shared->OwnerGone) Fail(std::string("Something went wrong with the update: ") + e.what() + ".");
        }
    });
}

void Updater::Check() {
    if (Busy()) return;
    mState = State::Checking;
    Run(&Updater::DoCheck);
}

void Updater::Install() {
    if (Busy() || (mState != State::Available && mState != State::Failed)) return;
    {
        // Nothing to fetch, or nothing to check it against (the check said so).
        std::lock_guard lock(mMutex);
        if (mAssetUrl.empty() || mAssetSha256.size() != 64) return;
    }
    mState = State::Downloading;
    Run(&Updater::DoInstall);
}

void Updater::DoCheck(Job& job) {
#ifdef _WIN32
    std::string api = "https://api.github.com/repos/" ALBW_UPDATE_REPO "/releases/latest";
#ifdef ALBW_TEST_HOOKS
    // Test builds only: a local feed in place of GitHub.
    if (const char* feed = std::getenv("ALBW_UPDATE_API")) api = feed;
#endif
    std::vector<uint8_t> body;
    const std::string error = HttpGet(api, body, L"application/vnd.github+json", job.Cancel);
    std::lock_guard owner(job.Lock);
    if (job.OwnerGone) return;
    if (!error.empty()) return Fail("Couldn't check for updates: " + error + ".");
    const auto json = nlohmann::json::parse(body.begin(), body.end(), nullptr, false);
    if (json.is_discarded() || !json.is_object()) return Fail("Couldn't check for updates: an unexpected answer.");
    const std::string tag = Str(json, "tag_name");
    std::string url, name, sha256;
    uint64_t size = 0;
    if (auto assets = json.find("assets"); assets != json.end() && assets->is_array())
        for (const auto& a : *assets) {
            if (!a.is_object()) continue;
            const std::string n = Str(a, "name");
            if (n.size() > 16 && n.compare(n.size() - 16, 16, "-windows-x64.zip") == 0) {
                name = n;
                url = Str(a, "browser_download_url");
                size = U64(a, "size");
                // GitHub publishes each asset's SHA-256 ("sha256:<hex>"); the
                // download must match it before anything is replaced.
                const std::string digest = Str(a, "digest");
                sha256 = digest.rfind("sha256:", 0) == 0 ? Lower(digest.substr(7)) : "";
                if (sha256.size() != 64 || sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
                    sha256.clear();
            }
        }
    const std::string latest = tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
    {
        std::lock_guard lock(mMutex);
        mLatest = latest;
        mNotes = Str(json, "body");
        mAssetUrl = url;
        mAssetName = name;
        mAssetSha256 = sha256;
        mAssetSize = size;
        mError.clear();
    }
    if (tag.empty()) return Fail("Couldn't check for updates: no release found.");
    if (CompareVersions(tag, mCurrent) <= 0) {
        mState = State::UpToDate;
        return;
    }
    std::fprintf(stderr, "[update] version %s is available\n", latest.c_str());
    if (url.empty() || sha256.empty()) {
        std::lock_guard lock(mMutex);
        mError = url.empty() ? "There's no Windows download for it yet."
                             : "It can't be installed from here (the download has no checksum to check it with).";
        mState = State::ReleasesOnly;
        return;
    }
    mState = State::Available;
#else
    (void)job;
    Fail("Updating from inside the game is only on Windows for now: get the new version from the Releases page.");
#endif
}

void Updater::DoInstall(Job& job) {
#ifdef _WIN32
    std::string url, expected;
    {
        std::lock_guard owner(job.Lock);
        if (job.OwnerGone) return;
        std::lock_guard lock(mMutex);
        url = mAssetUrl;
        expected = mAssetSha256;
    }
    std::vector<uint8_t> zip;
    auto error = HttpGet(url, zip, L"application/octet-stream", job.Cancel, [&job](uint64_t done, uint64_t total) {
        if (total) job.Progress = float(double(done) / double(total));
    });
    // From here on the files change: quitting waits until this is done.
    std::lock_guard owner(job.Lock);
    if (job.OwnerGone) return;
    if (!error.empty()) return Fail("The download failed: " + error + ".");
    job.Progress = 1;
    if (Sha256Hex(zip) != expected)
        return Fail("The download doesn't match the release's checksum, so nothing was changed. "
                    "Try again, or get the new version from the Releases page.");

    // Unpack everything (the release's top folder dropped) into update/staging/.
    const fs::path staging = mBase / "update" / "staging";
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    std::vector<fs::path> files;
    error = ReadZip(zip, [&](const std::string& name, const std::vector<uint8_t>& data) -> std::string {
        const size_t slash = name.find('/');
        std::string rel = slash == std::string::npos ? name : name.substr(slash + 1);
        if (rel.empty() || rel.rfind("save/", 0) == 0) return "";  // never the player's saves
        const fs::path relPath = fs::u8path(rel).lexically_normal();
        if (relPath.is_absolute() || relPath.empty() || *relPath.begin() == "..") return "a bad file name in the zip";
        const fs::path dest = staging / relPath;
        fs::create_directories(dest.parent_path(), ec);
        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        if (!out) return "couldn't write " + dest.string() + " (is the disk full?)";
        files.push_back(relPath);
        return "";
    });
    zip.clear();
    zip.shrink_to_fit();
    if (!error.empty()) return Fail("Couldn't unpack the update: " + error + ".");
    if (!fs::exists(staging / "albw.exe")) return Fail("The update has no albw.exe in it.");

    // A changed process template (one per region): data/ is prepared again on
    // the next start.  A template that's new (a region added) changes nothing.
    auto read = [](const fs::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    bool resetData = false;
    for (const auto& entry : fs::directory_iterator(staging, ec)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("albw-", 0) != 0 || entry.path().extension() != ".json") continue;
        if (fs::exists(mBase / name, ec) && read(entry.path()) != read(mBase / name)) resetData = true;
    }

    // Swap the files in: the running program by renaming it out of the way.
    const fs::path program = ProgramPath();
    fs::path old = program;
    old += ".old";
    fs::remove(old, ec);
    if (!MoveFileExW(program.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING))
        return Fail(LastError("Couldn't replace albw.exe: is the folder read-only?"));
    if (!MoveFileExW((staging / "albw.exe").c_str(), program.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        const std::string why = LastError("Couldn't put the new albw.exe in place");
        MoveFileExW(old.c_str(), program.c_str(), MOVEFILE_REPLACE_EXISTING);  // put the old one back
        return Fail(why);
    }
    for (const auto& rel : files) {
        if (rel == "albw.exe") continue;
        const fs::path target = mBase / rel;
        fs::create_directories(target.parent_path(), ec);
        if (!MoveFileExW((staging / rel).c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
            std::fprintf(stderr, "[update] couldn't replace %s\n", rel.string().c_str());
    }
    if (resetData) fs::remove_all(mBase / "data", ec);
    fs::remove_all(mBase / "update", ec);
    std::fprintf(stderr, "[update] installed version %s\n", Latest().c_str());
    mState = State::Ready;
#else
    (void)job;
    Fail("Updating from inside the game is only on Windows for now.");
#endif
}

bool Updater::Relaunch() {
#ifdef _WIN32
    const fs::path program = ProgramPath();
    // --after: the new program waits for this one to quit before it takes
    // over the log and the save files.
    std::wstring command = L"\"" + program.wstring() + L"\" --after " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, mBase.c_str(), &startup,
                        &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    return false;
#endif
}

}  // namespace albw
