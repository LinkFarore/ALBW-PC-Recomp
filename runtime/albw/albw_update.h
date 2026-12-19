// Updating the port from its GitHub Releases page.
//
// Check() asks GitHub for the latest release (in the background) and compares
// its tag with this build's version.  Install() downloads the release's
// "...-windows-x64.zip", unpacks it into update/staging/ and then swaps the
// program's own files in: the running albw.exe is renamed to albw.exe.old
// (Windows allows renaming a running program) and the new one put in its
// place; the other files are replaced.  Saves, settings, save states, texture
// packs and the dump are never touched.  If the release's process manifest
// differs, data/ is removed so the next start prepares it again from the dump.
// Relaunch() starts the new program; the caller then quits.
//
// Windows only for now (WinHTTP); elsewhere Check() reports that.
//
// Threads: each Check() or Install() runs on a worker.  The worker touches
// the Updater only while it holds its Job's lock and the owner is still
// there, so quitting mid-check or mid-download doesn't wait for the network:
// the destructor marks the Job abandoned and lets the worker finish on its
// own.  Unpacking and swapping the files happen under that lock, so quitting
// then waits for them to finish.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace albw {

class Updater {
public:
    // ReleasesOnly: a newer version is out but can't be installed from here
    // (no Windows download, or no checksum to check it with); Error() says
    // which, and the Releases page has it.
    enum class State { Idle, Checking, UpToDate, Available, ReleasesOnly, Downloading, Ready, Failed };

    Updater(std::filesystem::path baseDir, std::string currentVersion);
    ~Updater();

    // Removes what a previous update left behind (albw.exe.old, update/).
    void CleanUp();

    void Check();
    void Install();
    bool Relaunch();  // starts the new albw.exe; false if it couldn't

    State GetState() const { return mState; }
    float Progress() const;        // 0..1 while downloading
    std::string Latest() const;    // e.g. "0.9.2"
    std::string Notes() const;     // the release notes (Markdown)
    std::string Error() const;     // why it failed, or why it's ReleasesOnly
    std::string ReleasesPage() const;
    // A newer version with a Windows download that can be checked.
    bool CanInstall() const;
    uint64_t DownloadSize() const;  // bytes, as the release lists it (0 if not)
    bool Busy() const { return mState == State::Checking || mState == State::Downloading; }

private:
    struct Job {
        std::mutex Lock;                 // held while the worker touches the Updater
        bool OwnerGone = false;          // set (under Lock) by the destructor
        std::atomic<bool> Cancel{false}; // stops the download between reads
        std::atomic<float> Progress{0};
    };
    void Run(void (Updater::*job)(Job&));
    void DoCheck(Job& job);
    void DoInstall(Job& job);
    void Fail(const std::string& error);

    std::filesystem::path mBase;
    std::string mCurrent;
    std::atomic<State> mState{State::Idle};
    mutable std::mutex mMutex;
    std::string mLatest, mNotes, mError, mAssetUrl, mAssetName, mAssetSha256;
    uint64_t mAssetSize = 0;
    std::shared_ptr<Job> mJob;  // the latest worker's
    std::thread mThread;
};

// "0.9.10" > "0.9.2"; a leading "v" is ignored.
int CompareVersions(const std::string& a, const std::string& b);

}  // namespace albw
