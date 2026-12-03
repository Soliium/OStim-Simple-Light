#pragma once

namespace osl
{
    // One running OStim thread.
    struct SceneInfo
    {
        int thread{ -1 };
        bool involvesPlayer{ false };
        std::vector<RE::ActorHandle> participants;  // in OStim's position order
        // Whose placement is the scene's center and heading: the player, or else the first actor. OStim keeps its
        // own center private and puts every actor at it, plus the scene's offset and the player's alignment.
        RE::ObjectRefHandle center;
    };

    // What an OStim report says about a thread.
    enum class SceneEvent
    {
        Setup,       // the first report of a new thread
        Start,       // the thread has started, is playing a scene and its cast is known; once per thread. OStim has
                     // only queued the actors' placement by then
        Ending,      // the thread closed
        Restarting,  // the thread closed only to start again with another cast (an actor joined or left)
        Changed      // a later scene
    };

    // Called on whatever thread OStim reports from: it may only set flags, log or queue a main-thread task.
    using SceneEventHandler = void (*)(SceneEvent a_event, int a_thread);

    // OStim scenes. One implementation per way of reaching OStim, picked at kDataLoaded.
    // ReadThread and IsAnimating run on the main thread.
    class ISceneProvider
    {
    public:
        virtual ~ISceneProvider() = default;

        // "OStim Standalone (native)", "OStim Standalone (events only)" or "none".
        [[nodiscard]] virtual std::string_view Name() const = 0;

        // The scene running in thread a_thread, or nothing if it has no known actors or includes a child.
        // The player's thread is core::PlayerThreadId.
        [[nodiscard]] virtual std::optional<SceneInfo> ReadThread(int a_thread) const = 0;

        // In a scene right now, from OStim's reports.
        [[nodiscard]] virtual bool IsAnimating(RE::Actor* a_actor) const = 0;

        // Forgets every scene, for a game load. Any thread.
        virtual void Reset() = 0;
    };

    namespace Scene
    {
        // Asks OStim.dll for its native thread interface. Call once on kPostPostLoad.
        void RequestNativeInterface();

        // Picks the provider for what's installed, logs the choice and sends its events to a_handler.
        // Call once on kDataLoaded.
        void Initialize(SceneEventHandler a_handler);

        // The active provider. A no-op provider before Initialize or when OStim isn't usable.
        [[nodiscard]] ISceneProvider& Get();
    }
}
