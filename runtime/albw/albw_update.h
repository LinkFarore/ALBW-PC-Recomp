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
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace albw {

class Updater {
public:
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed };

    Updater(std::filesystem::path baseDir, std::string currentVersion);
    ~Updater();

    // Removes what a previous update left behind (albw.exe.old, update/).
    void CleanUp();

    void Check();
    void Install();
    bool Relaunch();  // starts the new albw.exe; false if it couldn't

    State GetState() const { return mState; }
    float Progress() const { return mProgress; }  // 0..1 while downloading
    std::string Latest() const;    // e.g. "0.9.2"
    std::string Notes() const;     // the release notes (Markdown)
    std::string Error() const;
    std::string ReleasesPage() const;
    bool Busy() const { return mState == State::Checking || mState == State::Downloading; }

private:
    void Run(void (Updater::*job)());
    void DoCheck();
    void DoInstall();
    void Fail(const std::string& error);

    std::filesystem::path mBase;
    std::string mCurrent;
    std::atomic<State> mState{State::Idle};
    std::atomic<float> mProgress{0};
    mutable std::mutex mMutex;
    std::string mLatest, mNotes, mError, mAssetUrl, mAssetName;
    std::thread mThread;
};

// "0.9.10" > "0.9.2"; a leading "v" is ignored.
int CompareVersions(const std::string& a, const std::string& b);

}  // namespace albw
