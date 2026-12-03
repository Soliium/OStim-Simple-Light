#include "Input.h"

#include "Config.h"
#include "Menu.h"
#include "SceneLights.h"

namespace osl::Input
{
    namespace
    {
        std::atomic<Bind> g_capture{ Bind::None };
        std::atomic<bool> g_refused{ false };

        const Config::KeyDef& Def(Bind)
        {
            return Config::ToggleLightKey;
        }

        // A game menu has taken over, such as the journal or console.
        bool IsGameMenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->GameIsPaused() || ui->IsModalMenuOpen() || ui->IsApplicationMenuOpen());
        }

        // A keyboard key event (down or up), or nothing.
        const RE::ButtonEvent* KeyboardButton(const RE::InputEvent* a_event)
        {
            if (a_event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                return nullptr;
            }
            const auto* button = a_event->AsButtonEvent();
            if (!button) {
                return nullptr;
            }
            const auto key = button->GetIDCode();
            return key != core::UnboundKey && key <= core::MaxKeyboardKey ? button : nullptr;
        }

        std::optional<std::uint32_t> KeyDown(const RE::InputEvent* a_event)
        {
            const auto* button = KeyboardButton(a_event);
            return button && button->IsDown() ? std::optional{ button->GetIDCode() } : std::nullopt;
        }

        class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            static KeySink* Get()
            {
                static KeySink sink;
                return &sink;
            }

            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto settings = Config::Get();
                if (!settings->enabled || settings->toggleLightKey == core::UnboundKey) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                for (const auto* event = *a_event; event; event = event->next) {
                    const auto key = KeyDown(event);
                    // A press being captured by the settings page isn't a gameplay press.
                    if (!key || *key != settings->toggleLightKey || g_capture.load() != Bind::None) {
                        continue;
                    }
                    // Keys typed into a menu, including the console and the settings page, aren't meant for this.
                    if (IsGameMenuOpen() || Menu::IsBlockingWindowOpen()) {
                        logger::debug("Input: key {} ignored, a menu is open", core::KeyName(*key));
                        continue;
                    }
                    logger::debug("Input: key {} pressed", core::KeyName(*key));
                    SceneLights::QueueTogglePlayerLight();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Register()
    {
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(KeySink::Get());
            logger::info("Input: listening for keys");
        } else {
            logger::error("Input: no input device manager, the toggle key won't work");
        }
    }

    void BeginCapture(Bind a_bind)
    {
        g_refused = false;
        g_capture = a_bind;
        logger::debug("Input: waiting for a key for {}", Def(a_bind).label);
    }

    void CancelCapture()
    {
        g_capture = Bind::None;
        g_refused = false;
    }

    Bind Capturing()
    {
        return g_capture.load();
    }

    bool CaptureRefused()
    {
        return g_refused.load();
    }

    bool OnMenuInput(RE::InputEvent* a_event)
    {
        const auto bind = g_capture.load();
        if (bind == Bind::None || !a_event) {
            return false;
        }
        if (!Menu::IsPageVisible()) {
            CancelCapture();
            return false;
        }
        const auto key = KeyDown(a_event);
        if (!key) {
            return false;
        }

        if (*key == core::EscapeKey) {
            CancelCapture();
            logger::debug("Input: capture cancelled");
            return true;
        }
        const auto settings = Config::Get();
        const auto& def = Def(bind);
        for (const auto* other : Config::AllKeys) {
            if (other != &def && *key == settings.get()->*other->member) {
                g_refused = true;
                return true;
            }
        }
        Config::Modify([&](Settings& a_change) { a_change.*def.member = *key; });
        CancelCapture();
        logger::info("Menu: {} set to {} ({})", def.label, core::KeyName(*key), *key);
        return true;
    }
}
