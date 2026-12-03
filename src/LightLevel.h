#pragma once

namespace osl::LightLevel
{
    // Finds the engine's GetLightLevel condition function (the one the Creation Kit's GetLightLevel condition
    // uses) in the script command table, and logs whether it's there. Call once on kDataLoaded.
    void Initialize();

    // The actor's light level as the engine's GetLightLevel reports it (about 0-150), or nothing if the
    // function is missing or fails. Main thread only.
    [[nodiscard]] std::optional<float> Get(RE::Actor* a_actor);

    // The actor has a magic effect that gives off light, such as Candlelight or OStim's own actor lights (armor
    // enchanted with one). OStim checks its lights the same way. Main thread only.
    [[nodiscard]] bool HasLightEffect(RE::Actor* a_actor);
}
