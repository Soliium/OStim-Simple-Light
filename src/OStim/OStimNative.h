#pragma once

#include "OStim/OStimProvider.h"

#include <PluginInterface/Threading/ThreadInterface.h>

namespace osl
{
    // OStim Standalone's native thread interface (ABI 3: OStim 7.5a to 7.5.2a). Its start and scene-changed
    // listeners fire for every thread and come with the thread's cast, so nothing is polled.
    //
    // OStim calls these listeners on the main thread, a Papyrus thread or its own background threads. A listener
    // only copies the thread's ID and actor FormIDs; it never calls a game function and never keeps the thread.
    //
    // OStim keeps the listener pointers for the rest of the session and can't unregister them, so this
    // object must never be destroyed (see Providers.cpp).
    class OStimNativeProvider final : public OStimProvider, public RE::BSTEventSink<SKSE::ModCallbackEvent>
    {
    public:
        OStimNativeProvider(OStim::ThreadInterface* a_threads, SceneEventHandler a_handler) :
            OStimProvider(a_handler),
            _threads(a_threads)
        {}

        [[nodiscard]] std::string_view Name() const override { return "OStim Standalone (native)"sv; }

        // Registers the listeners. Call once, on the main thread. False, with nothing registered, if SKSE has no
        // mod callback source.
        bool Init();

        RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>* a_source) override;

    private:
        enum class Report
        {
            Start,
            SceneChanged
        };

        class Listener final : public OStim::ThreadEventListener
        {
        public:
            Listener(OStimNativeProvider* a_owner, Report a_report) :
                _owner(a_owner),
                _report(a_report)
            {}

            void listen(OStim::Thread* a_thread) override { _owner->OnThread(_report, a_thread); }

        private:
            OStimNativeProvider* _owner;
            Report _report;
        };

        // Any thread. Only copies data out of a_thread.
        void OnThread(Report a_report, OStim::Thread* a_thread);

        OStim::ThreadInterface* _threads;
        Listener _start{ this, Report::Start };
        Listener _sceneChanged{ this, Report::SceneChanged };
    };
}
