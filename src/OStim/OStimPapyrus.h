#pragma once

#include "OStim/OStimProvider.h"

namespace osl
{
    // Fallback for OStim Standalone 7.3.1 and newer when the native interface isn't one this build knows.
    //
    // Threads come from OStim's SKSE mod events (ostim_thread_start, ostim_thread_scenechanged,
    // ostim_thread_end; numArg = thread ID), which cover every thread. After each start or scene change the
    // cast is read with one OThread.GetActors(threadID) call, dispatched from the main thread through a task.
    // The event sink and the call's callback run on other threads and only queue data.
    //
    // Never destroyed (see Providers.cpp), so the event source and the VM never hold a dangling sink.
    class OStimPapyrusProvider final : public OStimProvider, public RE::BSTEventSink<SKSE::ModCallbackEvent>
    {
    public:
        explicit OStimPapyrusProvider(SceneEventHandler a_handler) :
            OStimProvider(a_handler)
        {}

        [[nodiscard]] std::string_view Name() const override { return "OStim Standalone (events only)"sv; }

        // Registers for mod events. False if SKSE has no mod callback source.
        bool Init();

        RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>* a_source) override;

        // From the GetActors callback, on a Papyrus thread.
        void OnCast(int a_thread, std::uint64_t a_ticket, core::Cast a_cast);

    private:
        // Queues a GetActors call for the main thread.
        void RequestCast(int a_thread, std::uint64_t a_ticket);
    };
}
