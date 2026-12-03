#include "Config.h"

#include <SimpleIni.h>

#include <fstream>

namespace osl::Config
{
    namespace
    {
        constexpr auto IniPath = "Data/SKSE/Plugins/" MOD_NAME ".ini";

        std::atomic<std::shared_ptr<const Settings>> g_settings{ std::make_shared<const Settings>(Defaults()) };
        std::mutex g_writeLock;

        bool ReadBool(const CSimpleIniA& a_ini, const BoolDef& a_def)
        {
            return a_ini.GetBoolValue(a_def.section, a_def.key, a_def.def);
        }

        // Missing keys read as the default; unreadable ones fall back to it, out-of-range ones are clamped.
        // Either way the value is snapped to the slider step.
        float ReadFloat(const CSimpleIniA& a_ini, const FloatDef& a_def)
        {
            const char* raw = a_ini.GetValue(a_def.section, a_def.key);
            if (!raw) {
                return a_def.def;
            }
            const auto text = core::Trim(raw);
            float value = 0.0f;
            const auto end = text.data() + text.size();
            const auto [last, error] = std::from_chars(text.data(), end, value);
            if (text.empty() || error != std::errc{} || last != end || !std::isfinite(value)) {
                logger::warn("Config: {} = '{}' isn't a number, using {}", a_def.key, raw, a_def.def);
                return a_def.def;
            }
            if (value < a_def.min || value > a_def.max) {
                const auto clamped = std::clamp(value, a_def.min, a_def.max);
                logger::warn("Config: {} = {} is outside {} to {}, using {}", a_def.key, value, a_def.min, a_def.max, clamped);
                value = clamped;
            }
            return core::SnapToStep(value, a_def.min, a_def.max, a_def.step);
        }

        // Decimal, or hex with a 0x prefix (SimpleIni reads both). Always written back as decimal.
        std::uint32_t ReadKey(const CSimpleIniA& a_ini, const KeyDef& a_def)
        {
            const auto value = a_ini.GetLongValue(a_def.section, a_def.key, static_cast<long>(a_def.def));
            if (value < 0 || value > static_cast<long>(core::MaxKeyboardKey)) {
                logger::warn("Config: {} = {} isn't a keyboard scan code (0-255), using {}", a_def.key, value, a_def.def);
                return a_def.def;
            }
            return static_cast<std::uint32_t>(value);
        }

        std::uint32_t ReadColor(const CSimpleIniA& a_ini, const ColorDef& a_def)
        {
            const char* raw = a_ini.GetValue(a_def.section, a_def.key);
            if (!raw) {
                return a_def.def;
            }
            if (const auto color = core::ParseHexColor(raw)) {
                return *color;
            }
            logger::warn("Config: {} = '{}' isn't an RRGGBB hex color, using {}", a_def.key, raw, core::FormatHexColor(a_def.def));
            return a_def.def;
        }

        std::string FormatFloat(float a_value)
        {
            return std::format("{:g}", a_value);
        }

        // Re-adds the key so it gets the current comment and the canonical order. Keys this mod
        // doesn't know stay where they are.
        void Write(CSimpleIniA& a_ini, const char* a_section, const char* a_key, const std::string& a_value, const char* a_comment)
        {
            a_ini.Delete(a_section, a_key);
            a_ini.SetValue(a_section, a_key, a_value.c_str(), a_comment);
        }

        // SimpleIni puts a blank line before every comment. Keep one only before each section.
        std::string Compact(const std::string& a_text)
        {
            std::string result;
            std::size_t start = 0;
            while (start < a_text.size()) {
                auto end = a_text.find('\n', start);
                if (end == std::string::npos) {
                    end = a_text.size();
                }
                const auto line = core::Trim(std::string_view(a_text).substr(start, end - start));
                start = end + 1;
                if (line.empty()) {
                    continue;
                }
                if (line.front() == '[' && !result.empty()) {
                    result += '\n';
                }
                result += line;
                result += '\n';
            }
            return result;
        }

        bool WriteFile(const CSimpleIniA& a_ini, const std::filesystem::path& a_path)
        {
            std::string text;
            if (a_ini.Save(text) < 0) {
                return false;
            }
            std::error_code error;
            std::filesystem::create_directories(a_path.parent_path(), error);
            std::ofstream file(a_path, std::ios::trunc);
            file << Compact(text);
            return static_cast<bool>(file);
        }

        // Missing keys read as their defaults, so an empty INI gives Defaults().
        Settings Read(const CSimpleIniA& a_ini)
        {
            Settings settings;
            for (const auto* def : AllBools) {
                settings.*def->member = ReadBool(a_ini, *def);
            }
            for (const auto* def : AllFloats) {
                settings.*def->member = ReadFloat(a_ini, *def);
            }
            for (const auto* def : AllKeys) {
                settings.*def->member = ReadKey(a_ini, *def);
            }
            settings.color = ReadColor(a_ini, LightColor);
            return settings;
        }

        // True if any key the mod writes is missing, so the file needs the current layout.
        bool MissingKeys(const CSimpleIniA& a_ini)
        {
            const auto missing = [&](const auto* a_def) { return !a_ini.GetValue(a_def->section, a_def->key); };
            return std::ranges::any_of(AllBools, missing) || std::ranges::any_of(AllFloats, missing) ||
                   std::ranges::any_of(AllKeys, missing) || missing(&LightColor);
        }

        // a_merge keeps whatever else is already in the file (unknown keys); otherwise it starts empty.
        bool WriteSettings(const Settings& a_settings, const std::filesystem::path& a_path, bool a_merge)
        {
            CSimpleIniA ini;
            ini.SetUnicode();
            if (a_merge && std::filesystem::exists(a_path)) {
                ini.LoadFile(a_path.c_str());
            }

            const auto writeBool = [&](const BoolDef& a_def) {
                Write(ini, a_def.section, a_def.key, a_settings.*a_def.member ? "1" : "0", a_def.comment);
            };
            const auto writeFloat = [&](const FloatDef& a_def) {
                Write(ini, a_def.section, a_def.key, FormatFloat(a_settings.*a_def.member), a_def.comment);
            };

            const auto writeKey = [&](const KeyDef& a_def) {
                Write(ini, a_def.section, a_def.key, std::to_string(a_settings.*a_def.member), a_def.comment);
            };

            writeBool(Enabled);
            writeBool(PlayerScenesOnly);
            writeBool(DebugLogging);
            writeKey(ToggleLightKey);
            writeFloat(DarknessThreshold);
            Write(ini, LightColor.section, LightColor.key, core::FormatHexColor(a_settings.*LightColor.member), LightColor.comment);
            writeFloat(Intensity);
            writeFloat(Radius);
            writeBool(Shadows);
            writeFloat(Forward);
            writeFloat(Right);
            writeFloat(Height);

            if (!WriteFile(ini, a_path)) {
                logger::error("Config: could not save {}", a_path.string());
                return false;
            }
            logger::debug("Config: saved");
            return true;
        }

        void SaveLocked(const Settings& a_settings)
        {
            WriteSettings(a_settings, IniPath, true);
        }
    }

    std::shared_ptr<const Settings> Get()
    {
        return g_settings.load();
    }

    Settings Defaults()
    {
        return Read(CSimpleIniA{});
    }

    bool WriteDefaultIni(const std::filesystem::path& a_path)
    {
        return WriteSettings(Defaults(), a_path, false);
    }

    void Load()
    {
        const std::scoped_lock lock(g_writeLock);

        CSimpleIniA ini;
        ini.SetUnicode();
        const bool exists = std::filesystem::exists(IniPath);
        bool readable = true;
        if (exists && ini.LoadFile(IniPath) < 0) {
            logger::warn("Config: could not read {}, using defaults", IniPath);
            readable = false;
        }

        const auto settings = std::make_shared<Settings>(Read(ini));
        logger::info("Config: enabled={} playerScenesOnly={} toggleKey={} threshold={} color={} intensity={} radius={} shadows={} offset(forward={}, right={}, height={}) debug={}",
            settings->enabled, settings->playerScenesOnly, core::KeyName(settings->toggleLightKey), settings->darknessThreshold,
            core::FormatHexColor(settings->color), settings->intensity, settings->radius, settings->shadows, settings->forward,
            settings->right, settings->height, settings->debugLogging);

        g_settings.store(settings);
        if (!exists) {
            logger::info("Config: {} not found, creating it with defaults", IniPath);
            WriteDefaultIni(IniPath);
        } else if (readable && MissingKeys(ini)) {
            logger::info("Config: adding missing keys to {}", IniPath);
            SaveLocked(*settings);
        }
    }

    void Modify(const std::function<void(Settings&)>& a_change, bool a_save)
    {
        const std::scoped_lock lock(g_writeLock);
        auto settings = std::make_shared<Settings>(*g_settings.load());
        a_change(*settings);
        g_settings.store(settings);
        if (a_save) {
            SaveLocked(*settings);
        }
    }

    void Save()
    {
        const std::scoped_lock lock(g_writeLock);
        SaveLocked(*g_settings.load());
    }

    void ApplyLogLevel()
    {
        const auto level = Get()->debugLogging ? spdlog::level::debug : spdlog::level::info;
        spdlog::set_level(level);
        spdlog::flush_on(level);
    }
}
