// albw-headless: runs the recompiled game without a window, on the software
// GPU (bit-exact with the reference harness).
//
//   albw-headless MANIFEST CODE.BIN [options]
//     --save DIR          save-data directory (Save_0.bin ...)
//     --vblanks N         batch mode: run N display refreshes, then report
//     --shots DIR         batch mode: dump screens every --shot-every refreshes
//     --svc-trace FILE    write the full SVC/IPC history at exit
//     --control           line protocol on stdin/stdout (see albw_control.cpp)
//
// Screens are written as 400x480 PPM, top above bottom (bottom centred), the
// layout the reference harness uses, so images compare directly.
#include "albw_control.h"
#include "albw_rom.h"
#include "albw_keyboard.h"
#include "albw_session.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    if (argc == 5 && !std::strcmp(argv[1], "--prepare")) {  // --prepare ROM TEMPLATE_DIR DATADIR
        const std::string error = albw::PrepareGameData(argv[2], argv[3], argv[4]);
        if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
        return error.empty() ? 0 : 1;
    }
    if (argc < 3) {
        std::fprintf(stderr, "usage: albw-headless MANIFEST CODE.BIN [--control] [--vblanks N] "
                             "[--save DIR] [--shots DIR] [--shot-every N] [--svc-trace FILE]\n");
        return 64;
    }
    albw::SessionOptions options;
    options.ManifestPath = argv[1];
    options.CodePath = argv[2];
    options.Keyboard = [](const albw::KeyboardRequest& request) { return albw::AskForText(nullptr, request); };
    uint32_t vblanks = 60, shotEvery = 60;
    std::string shotDir, svcTrace;
    bool control = false;
    for (int i = 3; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--vblanks") && i + 1 < argc) vblanks = std::stoul(argv[++i]);
        else if (!std::strcmp(argv[i], "--save") && i + 1 < argc) options.SaveDir = argv[++i];
        else if (!std::strcmp(argv[i], "--shots") && i + 1 < argc) shotDir = argv[++i];
        else if (!std::strcmp(argv[i], "--shot-every") && i + 1 < argc) shotEvery = std::stoul(argv[++i]);
        else if (!std::strcmp(argv[i], "--svc-trace") && i + 1 < argc) svcTrace = argv[++i];
        else if (!std::strcmp(argv[i], "--control")) control = true;
        else if (!std::strcmp(argv[i], "--hud-patch")) {
            const auto& profile = albw::HudPresets().front();
            options.HudPlaces = albw::TopHudPlaces(profile, albw::PlaceHud(profile, albw::DefaultHudSizes(1.0f)));
        }
    }
    options.TraceSvcs = !svcTrace.empty();
    try {
        albw::Session game(options, [](auto& memory, const auto& config) {
            return albw_gpu::CreateSoftwareGpu(memory, config);
        });
        if (control) {
            const int rc = albw::RunControlLoop(game);
            if (!svcTrace.empty()) game.WriteSvcTrace(svcTrace);
            return rc;
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto lastReport = t0;
        uint64_t lastGpuNs = 0;
        game.SetAudioEnabled(false);
        for (uint32_t i = 0; i < vblanks && game.Frame(); ++i) {
            const auto n = game.Frames();
            if (n % 60 == 0) {
                const auto now = std::chrono::steady_clock::now();
                const double wall = std::chrono::duration<double, std::milli>(now - lastReport).count();
                const double gpuMs = (game.Gpu().BusyNanoseconds() - lastGpuNs) / 1e6;
                std::printf("vblank %llu gpu-lists=%llu  %.1f ms/frame (gpu %.1f)\n", (unsigned long long)n,
                            (unsigned long long)game.Gpu().CommandListsProcessed(), wall / 60.0, gpuMs / 60.0);
                std::fflush(stdout);
                lastReport = now;
                lastGpuNs = game.Gpu().BusyNanoseconds();
            }
            if (!shotDir.empty() && shotEvery && n % shotEvery == 0) {
                char path[512];
                std::snprintf(path, sizeof path, "%s/f%05llu.ppm", shotDir.c_str(), (unsigned long long)n);
                game.WriteScreensPpm(path);
            }
        }
        game.Report(stdout, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        if (!svcTrace.empty()) game.WriteSvcTrace(svcTrace);
        return game.Alive() ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
