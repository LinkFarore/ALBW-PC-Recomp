// See albw_settings.h.  The file is plain JSON so people can edit it by hand;
// anything missing or unreadable keeps its default.
#include "albw_settings.h"

#include "albw_romfs_patch.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace albw {

namespace {

using Json = nlohmann::json;

const char* LayoutId(LayoutKind k) {
    switch (k) {
    case LayoutKind::Single: return "single";
    case LayoutKind::Stacked: return "stacked";
    case LayoutKind::SideBySide: return "side-by-side";
    case LayoutKind::TopOnly: return "top-only";
    }
    return "single";
}

LayoutKind LayoutFromId(const std::string& s, LayoutKind fallback) {
    for (LayoutKind k : {LayoutKind::Single, LayoutKind::Stacked, LayoutKind::SideBySide, LayoutKind::TopOnly})
        if (s == LayoutId(k)) return k;
    return fallback;
}

template <typename T>
void Get(const Json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it == j.end()) return;
    try {
        out = it->get<T>();
    } catch (...) {
    }
}

}  // namespace

std::filesystem::path SettingsPath(const std::filesystem::path& baseDir) { return baseDir / "albw-settings.json"; }

Settings LoadSettings(const std::filesystem::path& path) {
    Settings s;
    std::ifstream in(path);
    if (!in) return s;
    Json j = Json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return s;

    if (auto d = j.value("display", Json::object()); d.is_object()) {
        std::string layout;
        Get(d, "layout", layout);
        s.Layout = LayoutFromId(layout, s.Layout);
        Get(d, "fullscreen", s.Fullscreen);
        Get(d, "widescreen", s.Widescreen);
        Get(d, "window_width", s.WindowWidth);
        Get(d, "window_height", s.WindowHeight);
        Get(d, "fullscreen_width", s.FullscreenWidth);
        Get(d, "fullscreen_height", s.FullscreenHeight);
        Get(d, "fullscreen_refresh", s.FullscreenRefresh);
        s.WindowWidth = std::clamp(s.WindowWidth, 320, 16384);
        s.WindowHeight = std::clamp(s.WindowHeight, 200, 16384);
        Get(d, "vsync", s.Vsync);
        Get(d, "smooth_scaling", s.SmoothScaling);
        Get(d, "enhance", s.Enhance);
    }
    if (auto g = j.value("graphics", Json::object()); g.is_object()) {
        Get(g, "auto_resolution", s.AutoResolution);
        Get(g, "resolution_scale", s.ResolutionScale);
        Get(g, "texture_filter", s.TextureFilter);
        Get(g, "text_font", s.TextFont);
        if (s.TextFont < 0 || s.TextFont > 2) s.TextFont = 0;
        Get(g, "async_shaders", s.AsyncShaders);
        s.ResolutionScale = std::clamp(s.ResolutionScale, 1, 10);
        s.TextureFilter = std::clamp(s.TextureFilter, 0, 5);
    }
    if (auto h = j.value("hud", Json::object()); h.is_object()) {
        Get(h, "show_minimap", s.ShowMinimap);
        Get(h, "minimap_opacity", s.MinimapOpacity);
        Get(h, "minimap_scale", s.MinimapScale);
        Get(h, "original", s.OriginalHud);
        s.MinimapOpacity = std::clamp(s.MinimapOpacity, 0.2f, 1.0f);
        s.MinimapScale = std::clamp(s.MinimapScale, 0.6f, 1.6f);
    }
    if (auto t = j.value("texture_packs", Json::object()); t.is_object()) {
        Get(t, "enabled", s.CustomTextures);
        Get(t, "dump", s.DumpTextures);
    }
    if (auto a = j.value("audio", Json::object()); a.is_object()) {
        Get(a, "volume", s.Volume);
        Get(a, "mute", s.Mute);
        s.Volume = std::clamp(s.Volume, 0, 100);
    }
    if (auto b = j.value("behaviour", Json::object()); b.is_object()) {
        Get(b, "pause_in_menu", s.PauseInMenu);
        Get(b, "full_play_coins", s.FullPlayCoins);
        Get(b, "check_for_updates", s.CheckForUpdates);
        Get(b, "language", s.Language);
        if (!IsLanguageCode(s.Language)) s.Language = "en";
        Get(b, "show_fps", s.ShowFps);
    }
    if (auto in = j.value("controls", Json::object()); in.is_object()) {
        for (int i = 0; i < kActionCount; ++i) {
            auto it = in.find(ActionId(static_cast<Action>(i)));
            if (it == in.end() || !it->is_object()) continue;
            Binding b;
            Get(*it, "keys", b.Keys);
            Get(*it, "pad", b.Pad);
            s.Input[i] = std::move(b);
        }
    }
    return s;
}

bool SaveSettings(const Settings& s, const std::filesystem::path& path) {
    Json j;
    j["display"] = {{"layout", LayoutId(s.Layout)},
                    {"fullscreen", s.Fullscreen},
                    {"widescreen", s.Widescreen},
                    {"window_width", s.WindowWidth},
                    {"window_height", s.WindowHeight},
                    {"fullscreen_width", s.FullscreenWidth},
                    {"fullscreen_height", s.FullscreenHeight},
                    {"fullscreen_refresh", s.FullscreenRefresh},
                    {"vsync", s.Vsync},
                    {"smooth_scaling", s.SmoothScaling},
                    {"enhance", s.Enhance}};
    j["graphics"] = {{"auto_resolution", s.AutoResolution},
                     {"resolution_scale", s.ResolutionScale},
                     {"texture_filter", s.TextureFilter},
                     {"text_font", s.TextFont},
                     {"async_shaders", s.AsyncShaders}};
    j["hud"] = {{"show_minimap", s.ShowMinimap},
                {"minimap_opacity", s.MinimapOpacity},
                {"minimap_scale", s.MinimapScale},
                {"original", s.OriginalHud}};
    j["texture_packs"] = {{"enabled", s.CustomTextures}, {"dump", s.DumpTextures}};
    j["audio"] = {{"volume", s.Volume}, {"mute", s.Mute}};
    j["behaviour"] = {{"pause_in_menu", s.PauseInMenu}, {"show_fps", s.ShowFps}, {"full_play_coins", s.FullPlayCoins},
                         {"check_for_updates", s.CheckForUpdates}, {"language", s.Language}};
    Json controls = Json::object();
    for (int i = 0; i < kActionCount; ++i)
        controls[ActionId(static_cast<Action>(i))] = {{"keys", s.Input[i].Keys}, {"pad", s.Input[i].Pad}};
    j["controls"] = controls;

    const auto tmp = std::filesystem::path(path).concat(".tmp");
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << j.dump(2) << '\n';
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}

}  // namespace albw
