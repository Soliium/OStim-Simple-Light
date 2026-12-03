#include "LightLevel.h"

namespace osl::LightLevel
{
    namespace
    {
        // Found by name in the script command table, so no address is needed.
        constexpr auto FunctionName = "GetLightLevel"sv;

        RE::SCRIPT_FUNCTION::Condition_t* g_condition{ nullptr };
    }

    void Initialize()
    {
        const auto* command = RE::SCRIPT_FUNCTION::LocateScriptCommand(FunctionName);
        g_condition = command ? command->conditionFunction : nullptr;
        if (g_condition) {
            logger::info("LightLevel: using the engine's {} condition function", FunctionName);
        } else {
            logger::error("LightLevel: the {} condition function wasn't found, scenes won't get a light", FunctionName);
        }
    }

    std::optional<float> Get(RE::Actor* a_actor)
    {
        if (!g_condition || !a_actor) {
            return std::nullopt;
        }
        // GetLightLevel takes no parameters, so both parameter slots are null.
        double result = 0.0;
        if (!g_condition(a_actor, nullptr, nullptr, result)) {
            return std::nullopt;
        }
        return static_cast<float>(result);
    }

    bool HasLightEffect(RE::Actor* a_actor)
    {
        auto* target = a_actor ? a_actor->AsMagicTarget() : nullptr;
        return target && target->HasEffectWithArchetype(RE::MagicTarget::Archetype::kLight);
    }
}
