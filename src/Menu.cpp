#include "Menu.h"

#include "Config.h"
#include "Input.h"
#include "Preview.h"
#include "SceneLights.h"

// Header-only API: every function is resolved from SKSEMenuFramework.dll by name at call time.
#include <SKSEMenuFramework.h>

namespace osl::Menu
{
    namespace
    {
        constexpr auto SectionName = "OSimple Light";
        constexpr std::int64_t PageVisibleMs = 500;
        constexpr std::int64_t ConfirmationMs = 5000;

        // Every export this page calls. The header's ImGui wrappers don't null-check, so all of them must
        // exist before the page is registered; an older framework is then ignored instead of crashing.
        constexpr std::array RequiredExports{
            "AddSectionItem", "RegisterInpoutEvent", "IsAnyBlockingWindowOpened",
            "igCheckbox", "igButton", "igSliderFloat", "igColorEdit3", "igSameLine", "igSpacing",
            "igTextUnformatted", "igTextColoredV", "igTextDisabledV", "igAlignTextToFramePadding", "igPushID_Str", "igPopID",
            "igIsItemHovered", "igIsItemDeactivatedAfterEdit", "igIsAnyItemActive",
            "igBeginTooltip", "igEndTooltip", "igPushTextWrapPos", "igPopTextWrapPos", "igGetFontSize",
            "igGetIO", "igGetBackgroundDrawList_Nil", "ImDrawList_AddLine", "ImDrawList_AddCircle", "ImDrawList_AddCircleFilled"
        };

        namespace Color
        {
            constexpr ImGuiMCP::ImVec4 Section{ 180.0f / 255.0f, 160.0f / 255.0f, 240.0f / 255.0f, 1.0f };
            constexpr ImGuiMCP::ImVec4 Debug{ 220.0f / 255.0f, 90.0f / 255.0f, 90.0f / 255.0f, 1.0f };
        }

        // Tooltip width, in multiples of the font size.
        constexpr float TooltipWidth = 35.0f;

        bool g_registered = false;
        std::atomic<std::int64_t> g_lastDrawMs{ 0 };

        // Render-thread state.
        int g_headersDrawn = 0;      // reset every frame
        bool g_colorUnsaved = false;  // the color changed and the INI hasn't been written yet

        // Result of the last Remove all lights, written on the main thread.
        std::atomic<std::size_t> g_removedCount{ 0 };
        std::atomic<std::int64_t> g_removedAtMs{ 0 };

        // "- Name -" in color, with a little space above every header but the first.
        void SectionHeader(const char* a_name, const ImGuiMCP::ImVec4& a_color = Color::Section)
        {
            if (g_headersDrawn++ > 0) {
                ImGuiMCP::Spacing();
            }
            ImGuiMCP::TextColored(a_color, "- %s -", a_name);
        }

        // Dim "(?)" after the widget drawn just before; the tooltip shows only while the marker is hovered.
        void HelpMarker(const char* a_text)
        {
            ImGuiMCP::SameLine();
            ImGuiMCP::TextDisabled("(?)");
            if (ImGuiMCP::IsItemHovered() && ImGuiMCP::BeginTooltip()) {
                ImGuiMCP::PushTextWrapPos(ImGuiMCP::GetFontSize() * TooltipWidth);
                ImGuiMCP::TextUnformatted(a_text);
                ImGuiMCP::PopTextWrapPos();
                ImGuiMCP::EndTooltip();
            }
        }

        void Checkbox(const Config::BoolDef& a_def, const Settings& a_settings, void (*a_onChange)(bool) = nullptr)
        {
            bool value = a_settings.*a_def.member;
            if (ImGuiMCP::Checkbox(a_def.label, &value)) {
                Config::Modify([&](Settings& a_change) { a_change.*a_def.member = value; });
                logger::info("Menu: {} {}", a_def.label, value ? "on" : "off");
                if (a_onChange) {
                    a_onChange(value);
                }
            }
            HelpMarker(a_def.tooltip);
        }

        // Updates Config while dragging; writes the INI once, when the drag ends.
        void Slider(const Config::FloatDef& a_def, const Settings& a_settings)
        {
            float value = a_settings.*a_def.member;
            if (ImGuiMCP::SliderFloat(a_def.label, &value, a_def.min, a_def.max, a_def.format, ImGuiMCP::ImGuiSliderFlags_AlwaysClamp)) {
                const auto snapped = core::SnapToStep(value, a_def.min, a_def.max, a_def.step);
                Config::Modify([&](Settings& a_change) { a_change.*a_def.member = snapped; }, false);
            }
            if (ImGuiMCP::IsItemDeactivatedAfterEdit()) {
                Config::Save();
                logger::info("Menu: {} {}", a_def.label, Config::Get().get()->*a_def.member);
            }
            HelpMarker(a_def.tooltip);
        }

        // The picker popup has no reliable "edit finished" for its parent item, so the INI is written once
        // nothing on the page is being edited any more.
        void ColorPicker(const Config::ColorDef& a_def, const Settings& a_settings)
        {
            const auto rgb = core::ToRgb(a_settings.*a_def.member);
            float color[3]{ rgb.r, rgb.g, rgb.b };
            if (ImGuiMCP::ColorEdit3(a_def.label, color, ImGuiMCP::ImGuiColorEditFlags_DisplayRGB)) {
                const auto value = core::FromRgb({ color[0], color[1], color[2] });
                Config::Modify([&](Settings& a_change) { a_change.*a_def.member = value; }, false);
                g_colorUnsaved = true;
            }
            HelpMarker(a_def.tooltip);
        }

        void SaveFinishedColorEdit()
        {
            if (g_colorUnsaved && !ImGuiMCP::IsAnyItemActive()) {
                g_colorUnsaved = false;
                Config::Save();
                logger::info("Menu: {} {}", Config::LightColor.label, core::FormatHexColor(Config::Get()->color));
            }
        }

        // "Toggle light key: F1 [Clear] (?)". Clicking the key name captures the next key press; Esc cancels.
        void KeyRow(const Config::KeyDef& a_def, Input::Bind a_bind, const Settings& a_settings)
        {
            const bool capturing = Input::Capturing() == a_bind;
            ImGuiMCP::PushID(a_def.key);

            ImGuiMCP::AlignTextToFramePadding();
            ImGuiMCP::TextUnformatted(std::format("{}:", a_def.label).c_str());
            ImGuiMCP::SameLine();
            const auto name = capturing ? "Press a key..."s : core::KeyName(a_settings.*a_def.member);
            if (ImGuiMCP::Button(std::format("{}##key", name).c_str())) {
                if (capturing) {
                    Input::CancelCapture();
                } else {
                    Input::BeginCapture(a_bind);
                }
            }

            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Clear")) {
                if (capturing) {
                    Input::CancelCapture();
                }
                Config::Modify([&](Settings& a_change) { a_change.*a_def.member = core::UnboundKey; });
                logger::info("Menu: {} cleared", a_def.label);
            }
            HelpMarker(a_def.tooltip);

            if (capturing && Input::CaptureRefused()) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextUnformatted("That key is already in use.");
            }
            ImGuiMCP::PopID();
        }

        // The preview light's on-screen marker: a dot in the light's color, ringed so it shows on any background,
        // with a line down to a small ring on the floor below it for depth. Drawn behind the framework's windows.
        void DrawPreviewMarker()
        {
            const auto marker = Preview::GetMarker();
            if (!marker || (!marker->lightVisible && !marker->groundVisible)) {
                return;
            }
            const auto* io = ImGuiMCP::GetIO();
            auto* drawList = ImGuiMCP::GetBackgroundDrawList();
            if (!io || !drawList) {
                return;
            }
            const auto size = io->DisplaySize;
            const ImGuiMCP::ImVec2 light{ marker->lightX * size.x, marker->lightY * size.y };
            const ImGuiMCP::ImVec2 ground{ marker->groundX * size.x, marker->groundY * size.y };
            const auto scale = ImGuiMCP::GetFontSize() / 13.0f;  // follows the framework's UI scale

            constexpr auto Outline = IM_COL32(0, 0, 0, 200);
            constexpr auto Guide = IM_COL32(255, 255, 255, 170);
            constexpr auto Ring = IM_COL32(255, 255, 255, 230);
            const auto rgb = marker->color;
            const auto fill = IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);

            if (marker->lightVisible && marker->groundVisible) {
                ImGuiMCP::ImDrawListManager::AddLine(drawList, ground, light, Outline, 3.0f * scale);
                ImGuiMCP::ImDrawListManager::AddLine(drawList, ground, light, Guide, 1.5f * scale);
            }
            if (marker->groundVisible) {
                ImGuiMCP::ImDrawListManager::AddCircle(drawList, ground, 5.0f * scale, Outline, 16, 3.0f * scale);
                ImGuiMCP::ImDrawListManager::AddCircle(drawList, ground, 5.0f * scale, Guide, 16, 1.5f * scale);
            }
            if (marker->lightVisible) {
                ImGuiMCP::ImDrawListManager::AddCircleFilled(drawList, light, 8.0f * scale, Outline, 24);
                ImGuiMCP::ImDrawListManager::AddCircleFilled(drawList, light, 6.5f * scale, fill, 24);
                ImGuiMCP::ImDrawListManager::AddCircle(drawList, light, 12.0f * scale, Outline, 24, 3.0f * scale);
                ImGuiMCP::ImDrawListManager::AddCircle(drawList, light, 12.0f * scale, Ring, 24, 1.5f * scale);
            }
        }

        void PreviewCheckbox()
        {
            bool value = Preview::IsRequested();
            if (ImGuiMCP::Checkbox(Config::Preview.label, &value)) {
                Preview::SetRequested(value);
            }
            HelpMarker(Config::Preview.tooltip);
            if (value) {
                Preview::QueueUpdate();
                DrawPreviewMarker();
            }
        }

        // Removes every scene light and the preview on the main thread, then shows how many went.
        void RemoveAllButton()
        {
            if (ImGuiMCP::Button(Config::RemoveAll.label)) {
                Preview::SetRequested(false);
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([] {
                        const auto removed = SceneLights::RemoveAll("Remove all lights"sv) + Preview::Remove("Remove all lights"sv);
                        g_removedCount.store(removed);
                        g_removedAtMs.store(core::NowMs());
                        logger::info("Menu: Remove all lights removed {}", removed);
                    });
                }
            }
            HelpMarker(Config::RemoveAll.tooltip);
            if (const auto at = g_removedAtMs.load(); at != 0 && core::NowMs() - at < ConfirmationMs) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextUnformatted(core::RemovedText(g_removedCount.load()).c_str());
            }
        }

        void OnEnabledChanged(bool a_on)
        {
            if (!a_on) {
                Preview::SetRequested(false);
                SceneLights::QueueRemoveAll("mod disabled"sv);
            }
        }

        void OnDebugChanged(bool)
        {
            Config::ApplyLogLevel();
        }

        void __stdcall Render()
        {
            g_lastDrawMs = core::NowMs();
            g_headersDrawn = 0;
            const auto settings = Config::Get();

            SectionHeader("General");
            Checkbox(Config::Enabled, *settings, OnEnabledChanged);
            Checkbox(Config::PlayerScenesOnly, *settings);

            SectionHeader("Keybinds");
            KeyRow(Config::ToggleLightKey, Input::Bind::ToggleLight, *settings);

            SectionHeader("Light");
            Slider(Config::DarknessThreshold, *settings);
            ColorPicker(Config::LightColor, *settings);
            Slider(Config::Intensity, *settings);
            Slider(Config::Radius, *settings);
            Checkbox(Config::Shadows, *settings);

            SectionHeader("Placement");
            Slider(Config::Forward, *settings);
            Slider(Config::Right, *settings);
            Slider(Config::Height, *settings);
            PreviewCheckbox();

            SectionHeader("Debug", Color::Debug);
            RemoveAllButton();
            Checkbox(Config::DebugLogging, *settings, OnDebugChanged);

            SaveFinishedColorEdit();
        }

        bool __stdcall OnInput(RE::InputEvent* a_event)
        {
            return Input::OnMenuInput(a_event);
        }
    }

    void Register()
    {
        const HMODULE module = ::GetModuleHandleW(L"SKSEMenuFramework");
        if (!module) {
            logger::info("Menu: SKSE Menu Framework isn't loaded, settings come from the INI only");
            return;
        }
        for (const auto* name : RequiredExports) {
            if (!::GetProcAddress(module, name)) {
                logger::warn("Menu: SKSE Menu Framework is missing '{}' (too old?), settings come from the INI only", name);
                return;
            }
        }

        SKSEMenuFramework::SetSection(SectionName);
        SKSEMenuFramework::AddSectionItem("Settings", Render);
        SKSEMenuFramework::AddInputEvent(OnInput);  // owned by the framework for the rest of the session
        g_registered = true;
        logger::info("Menu: settings page registered (framework {:.2f})", SKSEMenuFramework::GetMenuFrameworkVersion());
    }

    bool IsBlockingWindowOpen()
    {
        return g_registered && SKSEMenuFramework::IsAnyBlockingWindowOpened();
    }

    bool IsPageVisible()
    {
        return g_registered && SKSEMenuFramework::IsAnyBlockingWindowOpened() && core::NowMs() - g_lastDrawMs.load() < PageVisibleMs;
    }
}
