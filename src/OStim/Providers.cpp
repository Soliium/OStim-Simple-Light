#include "OStim/OStimNative.h"
#include "OStim/OStimPapyrus.h"

#include <PluginInterface/InterfaceExchangeMessage.h>

namespace osl::Scene
{
    namespace
    {
        // No usable OStim: no scenes, so no lights.
        class NullProvider final : public ISceneProvider
        {
        public:
            [[nodiscard]] std::string_view Name() const override { return "none"sv; }
            [[nodiscard]] std::optional<SceneInfo> ReadThread(int) const override { return std::nullopt; }
            [[nodiscard]] bool IsAnimating(RE::Actor*) const override { return false; }
            void Reset() override {}
        };

        // The SKSE plugin name OStim.dll registers (OStimNG CMakeLists.txt: PRODUCT_NAME "OStim").
        constexpr auto OStimPluginName = "OStim"sv;
        constexpr auto OStimDLL = "OStim.dll";
        constexpr auto OStimESP = "OStim.esp"sv;

        NullProvider g_none;
        ISceneProvider* g_active{ &g_none };

        OStim::ThreadInterface* g_threads{ nullptr };
        std::uint32_t g_threadsVersion{ 0 };

        std::optional<std::uint32_t> OStimVersion()
        {
            if (const auto* info = SKSE::GetPluginInfo(OStimPluginName)) {
                return info->version;
            }
            return std::nullopt;
        }

        // InterfaceExchangeMessage.h: OStim fills in its interface map when it receives this message.
        // InterfaceMap.h: OStim 7.5.1c and newer also export requestInterfaceMap().
        OStim::InterfaceMap* RequestInterfaceMap()
        {
            OStim::InterfaceExchangeMessage message;
            if (auto* messaging = SKSE::GetMessagingInterface()) {
                messaging->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &message, sizeof(message), OStimPluginName.data());
            }
            if (message.interfaceMap) {
                return message.interfaceMap;
            }
            return OStim::getInferfaceMap();
        }

        // Providers are deliberately never deleted once initialised: OStim and SKSE keep pointers to their
        // listeners and sink until the process exits, and OStim's background thread can still call them
        // during shutdown.
        void Activate(ISceneProvider* a_provider, std::string_view a_reason)
        {
            g_active = a_provider;
            logger::info("Scene: OStim provider: {} ({})", a_provider->Name(), a_reason);
        }
    }

    void RequestNativeInterface()
    {
        // Only OStim Standalone 7.3.1+ is asked: older OStim builds may treat the message differently.
        const auto version = OStimVersion();
        if (!version || *version < core::OStimMinimumVersion) {
            return;
        }
        auto* map = RequestInterfaceMap();
        if (!map) {
            logger::info("Scene: OStim's interface map isn't available");
            return;
        }
        auto* threads = map->queryInterface(OStim::ThreadInterface::NAME);
        if (!threads) {
            logger::info("Scene: OStim has no '{}' interface", OStim::ThreadInterface::NAME);
            return;
        }
        // getVersion() is on PluginInterface, whose layout hasn't changed since the interface was added. No
        // other method is called until Initialize() has checked the version.
        g_threads = static_cast<OStim::ThreadInterface*>(threads);
        g_threadsVersion = threads->getVersion();
        logger::info("Scene: OStim thread interface found, version 0x{:08X}", g_threadsVersion);
    }

    void Initialize(SceneEventHandler a_handler)
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data || !data->LookupModByName(OStimESP)) {
            logger::info("Scene: OStim provider: none (OStim.esp isn't loaded), no scene will get a light");
            return;
        }

        const auto version = OStimVersion();
        if (!version) {
            const bool loaded = ::GetModuleHandleA(OStimDLL) != nullptr;
            logger::warn("Scene: OStim provider: none ({}), no scene will get a light",
                loaded ? "OStim.dll is loaded but didn't register as an SKSE plugin named OStim" : "OStim.dll isn't loaded");
            return;
        }
        logger::info("Scene: OStim.dll {} found", core::VersionText(*version));
        if (*version < core::OStimFirstStandalone) {
            logger::warn("Scene: OStim provider: none (unsupported OStim version {}: OStim SE and OStim NG aren't supported, "
                         "OStim Standalone 7.3.1 or newer is needed), no scene will get a light",
                core::VersionText(*version));
            return;
        }
        if (*version < core::OStimMinimumVersion) {
            logger::warn("Scene: OStim provider: none (OStim Standalone {} is older than 7.3.1), no scene will get a light",
                core::VersionText(*version));
            return;
        }

        std::string fallbackReason = "OStim's native thread interface isn't available";
        if (g_threads) {
            const auto abi = core::OStimAbiFromInterfaceVersion(g_threadsVersion);
            if (abi == core::OStimThreadAbi) {
                auto* provider = new OStimNativeProvider(g_threads, a_handler);
                if (provider->Init()) {
                    Activate(provider, std::format("thread interface ABI {}", *abi));
                } else {
                    delete provider;  // nothing was registered
                    logger::error("Scene: OStim provider: none (no mod events), no scene will get a light");
                }
                return;
            }
            fallbackReason = abi ? std::format("thread interface ABI {} isn't the ABI {} this build was written for", *abi, core::OStimThreadAbi) :
                                   std::format("thread interface version 0x{:08X} is newer than this build knows (up to {})",
                                       g_threadsVersion, core::VersionText(core::OStimNewestKnownVersion));
        }

        auto* provider = new OStimPapyrusProvider(a_handler);
        if (!provider->Init()) {
            delete provider;  // nothing was registered
            logger::error("Scene: OStim provider: none (no mod events), no scene will get a light");
            return;
        }
        Activate(provider, fallbackReason);
    }

    ISceneProvider& Get()
    {
        return *g_active;
    }
}
