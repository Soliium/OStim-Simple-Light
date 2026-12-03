#pragma once

#include "Core.h"

namespace osl
{
    // Every setting. Read with Config::Get(), change with Config::Modify().
    // Defaults live only in the definitions below; Config::Defaults() fills this struct from them.
    struct Settings
    {
        bool enabled{};
        bool playerScenesOnly{};
        bool debugLogging{};

        std::uint32_t toggleLightKey{};  // DX scan code, 0 = unbound

        float darknessThreshold{};
        std::uint32_t color{};  // 0xRRGGBB
        float intensity{};
        float radius{};
        bool shadows{};

        float forward{};
        float right{};
        float height{};
    };

    namespace Config
    {
        // One definition per setting: INI location, menu label, INI comment, tooltip, default and range.
        // Every setting on the menu has a tooltip, shown on its (?) marker.
        struct BoolDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            bool Settings::*member;
            bool def;
        };

        struct FloatDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            float Settings::*member;
            float def;
            float min;
            float max;
            float step;
            const char* format;  // slider display
        };

        struct ColorDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            std::uint32_t Settings::*member;
            std::uint32_t def;
        };

        struct KeyDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            std::uint32_t Settings::*member;
            std::uint32_t def;
        };

        // Menu-only controls: not settings, not in the INI.
        struct ActionDef
        {
            const char* label;
            const char* tooltip;
        };

        inline constexpr BoolDef Enabled{ "General", "bEnabled", "Enabled",
            "; Master switch. 0 = off",
            "Turns the mod on or off. Off removes every light it has added.",
            &Settings::enabled, true };
        inline constexpr BoolDef PlayerScenesOnly{ "General", "bPlayerScenesOnly", "Player scenes only",
            "; Only scenes with the player get a light. 0 = NPC scenes too, up to 4 lights at once.",
            "Only scenes you're part of get a light. Off: NPC scenes get one too, up to 4 lights at once. Default on.",
            &Settings::playerScenesOnly, true };
        inline constexpr BoolDef DebugLogging{ "General", "bDebugLogging", "Debug logging",
            "; Debug logging: light levels at scene start and lights added. 0 = off",
            "Writes extra detail to " MOD_NAME ".log, including each actor's light level when a scene starts and whether "
            "a light was added. Use it to calibrate the darkness threshold.",
            &Settings::debugLogging, false };

        inline constexpr KeyDef ToggleLightKey{ "Keys", "iToggleLightKey", "Toggle light key",
            "; Adds or removes the light on your current scene. 0 = unbound. https://ck.uesp.net/wiki/Input_Script#DXScanCodes",
            "Adds a light to the scene you're in or removes it if it already has one. "
            "Does nothing outside a scene. Unbound by default.",
            &Settings::toggleLightKey, core::UnboundKey };

        inline constexpr FloatDef DarknessThreshold{ "Light", "fDarknessThreshold", "Darkness threshold",
            "; A scene gets a light when its darkest actor's light level is below this (0-150).",
            "A scene gets a light when its darkest actor's light level is below this (0-150, the same value as Papyrus "
            "GetLightLevel). Checked once when the scene starts. Default 40. Debug logging shows the values.",
            &Settings::darknessThreshold, 40.0f, 0.0f, 150.0f, 1.0f, "%.0f" };
        inline constexpr ColorDef LightColor{ "Light", "sColor", "Light color",
            "; Light color as RRGGBB hex. FFD9A6 = warm candle.",
            "Color of the light. Default FFD9A6, a warm candle tone.",
            &Settings::color, core::DefaultColor };
        inline constexpr FloatDef Intensity{ "Light", "fIntensity", "Light intensity",
            "; Brightness multiplier (0.1-3.0).",
            "Brightness multiplier (0.1-3.0). Below 0.5 is a soft glow, above 2 is very bright. Default 0.50.",
            &Settings::intensity, 0.5f, 0.1f, 3.0f, 0.05f, "%.2f" };
        // The default placement sits 120 units above the scene center, so 210 still reaches the actors' feet.
        inline constexpr FloatDef Radius{ "Light", "fRadius", "Light radius",
            "; How far the light reaches, in units (70-700). 70 = about 1 m, 210 = about 3 m.",
            "How far the light reaches, in units (70-700, 70 = about 1 m). Larger lights more of the room around "
            "the scene. Default 210, about 3 m.",
            &Settings::radius, 210.0f, 70.0f, 700.0f, 5.0f, "%.0f" };
        inline constexpr BoolDef Shadows{ "Light", "bShadows", "Shadows [Performance impact!]",
            "; The light casts shadows. Not recommended! Costs performance; the game shows only a few shadow lights at once. 0 = off",
            "The light casts shadows from actors and objects. Not recommended! Costs some performance, and the game only draws a few "
            "shadow-casting lights at once, so it may skip some. Applies to lights added from now on. Default off.",
            &Settings::shadows, false };

        inline constexpr FloatDef Forward{ "Placement", "fForward", "Forward",
            "; Units in front of the scene center (-200 to 200). Negative = behind. 70 = about 1 m.",
            "How far in front of the scene center the light sits, in units (-200 to 200, 70 = about 1 m). "
            "Negative = behind. Default 0.",
            &Settings::forward, 0.0f, -200.0f, 200.0f, 1.0f, "%.0f" };
        inline constexpr FloatDef Right{ "Placement", "fRight", "Right",
            "; Units to the right of the scene center (-200 to 200). Negative = left.",
            "How far to the right of the scene center the light sits, in units (-200 to 200). Negative = left. Default 0.",
            &Settings::right, 0.0f, -200.0f, 200.0f, 1.0f, "%.0f" };
        inline constexpr FloatDef Height{ "Placement", "fHeight", "Height",
            "; Units above the scene center (0-300).",
            "How high above the scene center the light sits, in units (0-300). Default 120.",
            &Settings::height, 120.0f, 0.0f, 300.0f, 1.0f, "%.0f" };

        inline constexpr ActionDef Preview{ "Preview",
            "Shows a light with the current color, intensity and placement, measured from you and the way you're facing, "
            "whether or not it's dark, so you can tune it." };
        inline constexpr ActionDef RemoveAll{ "Remove all lights",
            "Removes every light the mod has added right now, including the preview. Scenes that lost their light "
            "don't get it back; new scenes work normally." };

        // INI order.
        inline constexpr std::array<const BoolDef*, 4> AllBools{ &Enabled, &PlayerScenesOnly, &DebugLogging, &Shadows };
        inline constexpr std::array<const KeyDef*, 1> AllKeys{ &ToggleLightKey };
        inline constexpr std::array<const FloatDef*, 6> AllFloats{ &DarknessThreshold, &Intensity, &Radius, &Forward, &Right, &Height };

        // Current settings. Cheap, safe from any thread, and never changes under the caller.
        [[nodiscard]] std::shared_ptr<const Settings> Get();

        // Every setting at its default, taken from the definitions above.
        [[nodiscard]] Settings Defaults();

        // Writes a fresh INI with every default and comment. The build uses it to make the packaged INI,
        // and Load() uses it when the INI is missing, so the two are always identical.
        bool WriteDefaultIni(const std::filesystem::path& a_path);

        // Reads the INI, creating it with defaults if it's missing. Called at startup and on every game load.
        void Load();

        // Applies a change. a_save = false skips writing the INI.
        void Modify(const std::function<void(Settings&)>& a_change, bool a_save = true);

        // Writes every setting to the INI. Unknown keys already in the file are kept.
        void Save();

        // Sets the spdlog level from bDebugLogging.
        void ApplyLogLevel();
    }
}
