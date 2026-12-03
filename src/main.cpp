#include "Config.h"
#include "Hooks.h"
#include "Input.h"
#include "LightLevel.h"
#include "Menu.h"
#include "OStim/ISceneProvider.h"
#include "Preview.h"
#include "SceneLights.h"

namespace
{
    void InitLog()
    {
        auto directory = logger::log_directory();
        if (!directory) {
            return;
        }
        *directory /= MOD_NAME ".log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(directory->string(), true);
        auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void ReloadConfig()
    {
        osl::Config::Load();
        osl::Config::ApplyLogLevel();
    }

    // Lights are never saved; drop every one so none outlives the game it was made in.
    void OnGameLoad()
    {
        osl::Preview::Remove("game load"sv);
        osl::SceneLights::OnGameLoad();
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            osl::Menu::Register();
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            // Every plugin is loaded, so OStim.dll can hand out its interface.
            osl::Scene::RequestNativeInterface();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            osl::LightLevel::Initialize();
            osl::SceneLights::Initialize();
            osl::Input::Register();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            ReloadConfig();
            OnGameLoad();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            OnGameLoad();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse, { .log = false });
    InitLog();
    logger::info("{} {} loaded (Skyrim {}, {})", MOD_NAME, MOD_VERSION_STRING, REL::Module::get().version().string("."sv),
        REL::Module::IsAE() ? "AE" : "SE");

    ReloadConfig();
    osl::Hooks::Install();

    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::error("Messaging registration failed");
        return false;
    }
    return true;
}
