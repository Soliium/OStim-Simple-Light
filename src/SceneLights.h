#pragma once

namespace osl::SceneLights
{
    // Picks the OStim provider, listens to its scene events and to the player's cell changes.
    // Call once on kDataLoaded.
    void Initialize();

    // Removes every scene light now and forgets every scene, so none gets its light back. Returns how many
    // lights were removed. Main thread only.
    std::size_t RemoveAll(std::string_view a_reason);

    // RemoveAll on the main thread, from any thread.
    void QueueRemoveAll(std::string_view a_reason);

    // The toggle key, from any thread: on the main thread, removes the light of the scene the player is in, or
    // adds one whatever the light level, Player scenes only and the light cap. Nothing outside a scene.
    void QueueTogglePlayerLight();

    // A game is loading or starting: drops every light and ignores scene work queued before the load.
    // Main thread only.
    void OnGameLoad();
}
