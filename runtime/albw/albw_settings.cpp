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

// A HUD profile in the settings file: its name, and per piece its spot, its
// place in that spot's stack and whether it shows only for a moment; the
// corners stacked one under the other.
Json HudProfileJson(const HudProfile& p) {
    Json pieces = Json::object();
    for (int i = 0; i < kHudPieceCount; ++i)
        pieces[HudPieceId(HudPiece(i))] = {{"spot", HudSpotId(p.Spot[i])}, {"order", p.Order[i]}, {"brief", p.Brief[i]}};
    Json down = Json::array();
    for (int i = 0; i < kHudSpotCount; ++i)
        if (p.StackDown[i]) down.push_back(HudSpotId(HudSpot(i)));
    return {{"name", p.Name}, {"pieces", pieces}, {"stack_down", down}};
}

// `current`: the profile in use (one still equal to a preset is that preset);
// the saved ones are always the player's.
void ReadHudProfile(const Json& j, HudProfile& p, bool current = true) {
    Get(j, "name", p.Name);
    if (auto pieces = j.value("pieces", Json::object()); pieces.is_object())
        for (int i = 0; i < kHudPieceCount; ++i) {
            const auto it = pieces.find(HudPieceId(HudPiece(i)));
            if (it == pieces.end() || !it->is_object()) continue;
            std::string spot;
            Get(*it, "spot", spot);
            HudSpotFromId(spot, &p.Spot[i]);
            int order = p.Order[i];
            Get(*it, "order", order);
            p.Order[i] = uint8_t(std::clamp(order, 0, 255));
            bool brief = p.Brief[i];
            Get(*it, "brief", brief);
            p.Brief[i] = brief;
        }
    if (auto down = j.value("stack_down", Json::array()); down.is_array()) {
        p.StackDown = {};
        for (const auto& d : down)
            if (HudSpot spot; d.is_string() && HudSpotFromId(d.get<std::string>(), &spot)) p.StackDown[size_t(spot)] = true;
    }
    // A preset keeps its name only while it's unchanged (the menu calls an
    // edited one "Custom").
    NormalizeHudOrder(p);
    p.Preset = false;
    for (const auto& preset : HudPresets())
        if (current && preset.Name == p.Name && preset.Spot == p.Spot && preset.Order == p.Order && preset.Brief == p.Brief &&
            preset.StackDown == p.StackDown)
            p.Preset = true;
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
        bool widescreen = true;  // before 0.9.7: on/off (16:9)
        Get(d, "widescreen", widescreen);
        s.Aspect = widescreen ? 1 : 0;
        Get(d, "aspect", s.Aspect);
        if (s.Aspect < 0 || s.Aspect > 3) s.Aspect = 1;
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
    if (auto p = j.value("picture", Json::object()); p.is_object()) {
        Get(p, "brightness", s.Brightness);
        Get(p, "contrast", s.Contrast);
        Get(p, "saturation", s.Saturation);
        Get(p, "gamma", s.Gamma);
        Get(p, "color_filter", s.ColorFilter);
        Get(p, "fxaa", s.Fxaa);
        Get(p, "screen_look", s.ScreenLook);
        Get(p, "look_strength", s.LookStrength);
        Get(p, "screen_colours", s.ScreenColours);
        Get(p, "glow", s.Glow);
        Get(p, "sharp_3ds", s.Sharp3ds);
        if (s.ScreenLook < 0 || s.ScreenLook > 3) s.ScreenLook = 0;
        s.LookStrength = std::clamp(s.LookStrength, 25, 100);
        if (s.ScreenColours < 0 || s.ScreenColours > 1) s.ScreenColours = 0;
        if (s.Glow < 0 || s.Glow > 2) s.Glow = 0;
        s.Brightness = std::clamp(s.Brightness, -0.5f, 0.5f);
        s.Contrast = std::clamp(s.Contrast, 0.5f, 1.5f);
        s.Saturation = std::clamp(s.Saturation, 0.0f, 2.0f);
        s.Gamma = std::clamp(s.Gamma, 0.5f, 2.0f);
        if (s.ColorFilter < 0 || s.ColorFilter > 3) s.ColorFilter = 0;
    }
    if (auto g = j.value("graphics", Json::object()); g.is_object()) {
        Get(g, "auto_resolution", s.AutoResolution);
        Get(g, "resolution_scale", s.ResolutionScale);
        Get(g, "texture_filter", s.TextureFilter);
        Get(g, "text_font", s.TextFont);
        if (s.TextFont < 0 || s.TextFont > 2) s.TextFont = 0;
        Get(g, "async_shaders", s.AsyncShaders);
        Get(g, "gpu", s.Gpu);
        s.ResolutionScale = std::clamp(s.ResolutionScale, 1, 10);
        s.TextureFilter = std::clamp(s.TextureFilter, 0, 5);
    }
    if (auto h = j.value("hud", Json::object()); h.is_object()) {
        Get(h, "show_minimap", s.ShowMinimap);
        Get(h, "minimap_opacity", s.MinimapOpacity);
        Get(h, "minimap_scale", s.MinimapScale);
        // Earlier versions' "the game's own HUD where the 3DS has it".
        bool original = false;
        Get(h, "original", original);
        if (original) s.Hud = HudPresets()[3];
        if (auto p = h.value("profile", Json::object()); p.is_object()) ReadHudProfile(p, s.Hud);
        if (auto saved = h.value("saved", Json::array()); saved.is_array())
            for (const auto& e : saved)
                if (e.is_object()) {
                    HudProfile profile = HudPresets().front();
                    profile.Preset = false;
                    ReadHudProfile(e, profile, false);
                    if (!profile.Name.empty()) s.SavedHuds.push_back(profile);
                }
        Get(h, "show_hearts", s.ShowHearts);
        Get(h, "show_energy", s.ShowEnergy);
        Get(h, "show_rupees", s.ShowRupees);
        Get(h, "show_buttons", s.ShowButtons);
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
        Get(b, "port_pause_menu", s.PortPauseMenu);
        Get(b, "full_play_coins", s.FullPlayCoins);
        Get(b, "check_for_updates", s.CheckForUpdates);
        Get(b, "language", s.Language);
        if (!IsLanguageCode(s.Language)) s.Language = "en";
        Get(b, "show_fps", s.ShowFps);
        Get(b, "hide_cursor", s.HideCursor);
        Get(b, "pause_unfocused", s.PauseUnfocused);
        Get(b, "mute_unfocused", s.MuteUnfocused);
    }
    if (auto in = j.value("input", Json::object()); in.is_object()) {
        Get(in, "stick_dead_zone", s.StickDeadZone);
        Get(in, "trigger_point", s.TriggerPoint);
        Get(in, "walk_speed", s.WalkSpeed);
        Get(in, "game_text_icons", s.GameTextIcons);
        s.StickDeadZone = std::clamp(s.StickDeadZone, 0.05f, 0.40f);
        s.TriggerPoint = std::clamp(s.TriggerPoint, 10, 90);
        s.WalkSpeed = std::clamp(s.WalkSpeed, 20, 90);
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
        // Walk (new in 0.9.7) takes Left Shift unless the player already
        // bound it to something else.
        if (in.find(ActionId(Action::Walk)) == in.end()) {
            auto& walk = s.Input[int(Action::Walk)].Keys;
            for (int i = 0; i < kActionCount && !walk.empty(); ++i)
                if (i != int(Action::Walk) &&
                    std::find(s.Input[i].Keys.begin(), s.Input[i].Keys.end(), walk.front()) != s.Input[i].Keys.end())
                    walk.clear();
        }
        // 0.9.6 moved Items / Gear / Bell from R / G / B to 1 / 2 / 3 (which
        // ZL and ZR had).  Settings that still have all five old keys get
        // the new ones; any key the player chose is left alone.
        auto keys = [&](Action a) -> std::vector<int>& { return s.Input[int(a)].Keys; };
        constexpr int k1 = 30, k3 = 32, kR = 21, kG = 10, kB = 5;  // SDL scancodes
        if (keys(Action::ZL) == std::vector{k1} && keys(Action::ZR) == std::vector{k3} &&
            keys(Action::Items) == std::vector{kR} && keys(Action::Gear) == std::vector{kG} &&
            keys(Action::Bell) == std::vector{kB}) {
            const InputBindings defaults = DefaultBindings();
            const Action moved[] = {Action::ZL, Action::ZR, Action::Items, Action::Gear, Action::Bell};
            for (Action a : moved) keys(a).clear();
            // A new key another action already has (bound by the player)
            // stays with it; that shortcut keeps its old key instead.
            auto taken = [&](int key) {
                for (int i = 0; i < kActionCount; ++i)
                    if (std::find(s.Input[i].Keys.begin(), s.Input[i].Keys.end(), key) != s.Input[i].Keys.end())
                        return true;
                return false;
            };
            const int old[] = {k1, k3, kR, kG, kB};
            for (int i = 0; i < 5; ++i) {
                const auto& want = defaults[int(moved[i])].Keys;
                const bool free = std::none_of(want.begin(), want.end(), taken);
                keys(moved[i]) = free ? want : std::vector{old[i]};
            }
        }
    }
    return s;
}

namespace {

// What a command-line option can set, in groups that change together
// (--scale sets both the scale and Auto).
enum OverrideGroup { kResolution, kLayout, kFullscreen, kVsync, kLanguage, kEnhance, kGroupCount };

bool Same(int g, const Settings& a, const Settings& b) {
    switch (g) {
    case kResolution: return a.ResolutionScale == b.ResolutionScale && a.AutoResolution == b.AutoResolution;
    case kLayout: return a.Layout == b.Layout;
    case kFullscreen: return a.Fullscreen == b.Fullscreen;
    case kVsync: return a.Vsync == b.Vsync;
    case kLanguage: return a.Language == b.Language;
    case kEnhance: return a.Enhance == b.Enhance;
    }
    return true;
}

void Copy(int g, Settings& to, const Settings& from) {
    switch (g) {
    case kResolution: to.ResolutionScale = from.ResolutionScale, to.AutoResolution = from.AutoResolution; break;
    case kLayout: to.Layout = from.Layout; break;
    case kFullscreen: to.Fullscreen = from.Fullscreen; break;
    case kVsync: to.Vsync = from.Vsync; break;
    case kLanguage: to.Language = from.Language; break;
    case kEnhance: to.Enhance = from.Enhance; break;
    }
}

Settings gLoaded, gOverride;
bool gOverridden[kGroupCount] = {}, gTouched[kGroupCount] = {};

}  // namespace

const std::vector<LookPreset>& LookPresets() {
    static const std::vector<LookPreset> presets = {
        {"Off", 0, 75, 0, 0, false},
        {"Original 3DS", 2, 60, 1, 0, true},     // LCD grid, the 3DS's colours, its own sharpness
        {"Arcade CRT", 3, 80, 0, 1, false},      // CRT with a soft glow
        {"Retro scanlines", 1, 60, 0, 0, false},
    };
    return presets;
}

int MatchingLookPreset(const Settings& s) {
    const auto& presets = LookPresets();
    for (size_t i = 0; i < presets.size(); ++i) {
        const auto& p = presets[i];
        // With no look its strength doesn't show, so it doesn't count.
        if (p.Look == s.ScreenLook && (p.Look == 0 || p.Strength == s.LookStrength) && p.Colours == s.ScreenColours &&
            p.Glow == s.Glow && p.Sharp == s.Sharp3ds)
            return int(i);
    }
    return -1;
}

void ApplyLookPreset(Settings& s, int index) {
    const auto& presets = LookPresets();
    if (index < 0 || index >= int(presets.size())) return;
    const auto& p = presets[size_t(index)];
    s.ScreenLook = p.Look, s.LookStrength = p.Strength, s.ScreenColours = p.Colours, s.Glow = p.Glow;
    s.Sharp3ds = p.Sharp;
}

albw_gpu::ScreenFilter ScreenFilterOf(const Settings& s) {
    albw_gpu::ScreenFilter f;
    f.Look = std::clamp(s.ScreenLook, 0, 3);
    f.Strength = std::clamp(s.LookStrength, 25, 100) / 100.0f;
    f.Colours = s.ScreenColours == 1 ? 1 : 0;
    f.Glow = std::clamp(s.Glow, 0, 2);
    return f;
}

void SetCommandLineOverrides(const Settings& before, const Settings& after) {
    gLoaded = before;
    gOverride = after;
    for (int g = 0; g < kGroupCount; ++g) {
        gOverridden[g] = !Same(g, before, after);
        gTouched[g] = false;
    }
}

void NoteSettings(const Settings& live) {
    for (int g = 0; g < kGroupCount; ++g)
        if (gOverridden[g] && !gTouched[g] && !Same(g, live, gOverride)) gTouched[g] = true;
}

bool SaveSettings(const Settings& live, const std::filesystem::path& path) {
    NoteSettings(live);
    Settings s = live;
    // A group the command line set, and the player hasn't changed during
    // this run, keeps the values from the file.
    for (int g = 0; g < kGroupCount; ++g)
        if (gOverridden[g] && !gTouched[g]) Copy(g, s, gLoaded);
    Json j;
    j["display"] = {{"layout", LayoutId(s.Layout)},
                    {"fullscreen", s.Fullscreen},
                    {"widescreen", s.Widescreen()},
                    {"aspect", s.Aspect},
                    {"window_width", s.WindowWidth},
                    {"window_height", s.WindowHeight},
                    {"fullscreen_width", s.FullscreenWidth},
                    {"fullscreen_height", s.FullscreenHeight},
                    {"fullscreen_refresh", s.FullscreenRefresh},
                    {"vsync", s.Vsync},
                    {"smooth_scaling", s.SmoothScaling},
                    {"enhance", s.Enhance}};
    j["picture"] = {{"brightness", s.Brightness}, {"contrast", s.Contrast},    {"saturation", s.Saturation},
                    {"gamma", s.Gamma},           {"color_filter", s.ColorFilter}, {"fxaa", s.Fxaa},
                    {"screen_look", s.ScreenLook}, {"look_strength", s.LookStrength},
                    {"screen_colours", s.ScreenColours}, {"glow", s.Glow}, {"sharp_3ds", s.Sharp3ds}};
    j["graphics"] = {{"auto_resolution", s.AutoResolution},
                     {"resolution_scale", s.ResolutionScale},
                     {"texture_filter", s.TextureFilter},
                     {"text_font", s.TextFont},
                     {"async_shaders", s.AsyncShaders},
                     {"gpu", s.Gpu}};
    j["hud"] = {{"show_minimap", s.ShowMinimap},
                {"minimap_opacity", s.MinimapOpacity},
                {"minimap_scale", s.MinimapScale},
                {"profile", HudProfileJson(s.Hud)},
                {"saved", [&] {
                     Json a = Json::array();
                     for (const auto& p : s.SavedHuds) a.push_back(HudProfileJson(p));
                     return a;
                 }()},
                {"show_hearts", s.ShowHearts},
                {"show_energy", s.ShowEnergy},
                {"show_rupees", s.ShowRupees},
                {"show_buttons", s.ShowButtons}};
    j["texture_packs"] = {{"enabled", s.CustomTextures}, {"dump", s.DumpTextures}};
    j["audio"] = {{"volume", s.Volume}, {"mute", s.Mute}};
    j["behaviour"] = {{"pause_in_menu", s.PauseInMenu}, {"port_pause_menu", s.PortPauseMenu},
                      {"show_fps", s.ShowFps}, {"full_play_coins", s.FullPlayCoins},
                         {"check_for_updates", s.CheckForUpdates}, {"language", s.Language},
                      {"hide_cursor", s.HideCursor}, {"pause_unfocused", s.PauseUnfocused},
                      {"mute_unfocused", s.MuteUnfocused}};
    j["input"] = {{"stick_dead_zone", s.StickDeadZone}, {"trigger_point", s.TriggerPoint},
                  {"walk_speed", s.WalkSpeed}, {"game_text_icons", s.GameTextIcons}};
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
