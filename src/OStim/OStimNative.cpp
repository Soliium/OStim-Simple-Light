#include "OStim/OStimNative.h"

namespace osl
{
    bool OStimNativeProvider::Init()
    {
        auto* source = SKSE::GetModCallbackEventSource();
        if (!source) {
            logger::error("Scene: no SKSE mod callback source, can't hear scenes end");
            return false;
        }
        source->AddEventSink(this);

        // ThreadInterface ABI 1, unchanged up to 7.5.2a.
        _threads->registerThreadStartListener(&_start);
        _threads->registerNodeChangedListener(&_sceneChanged);
        logger::info("Scene: listening to OStim's thread start, scene change and end");
        return true;
    }

    RE::BSEventNotifyControl OStimNativeProvider::ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*)
    {
        // Whatever thread closes the OStim thread.
        if (a_event && std::string_view(a_event->eventName.c_str()) == EndEvent) {
            if (const auto thread = core::ThreadIdFromArg(a_event->numArg)) {
                OnEndEvent(*thread, a_event->strArg.c_str());
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void OStimNativeProvider::OnThread(Report a_report, OStim::Thread* a_thread)
    {
        if (!a_thread) {
            return;
        }
        const int id = a_thread->getThreadID();

        // Position order, index 0 first. Reading formID is a plain field read of an actor OStim holds in
        // the scene; anything else waits for the main thread.
        core::Cast cast;
        const auto count = a_thread->getActorCount();
        cast.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            auto* threadActor = a_thread->getActor(i);
            const auto* actor = threadActor ? static_cast<const RE::Actor*>(threadActor->getGameActor()) : nullptr;
            if (actor) {
                cast.push_back(actor->GetFormID());
            }
        }

        if (a_report == Report::Start) {
            // OStim's Thread::getCurrentNode() is null while the thread is still in startup.
            Announce(id, _table.OnStart(id, std::move(cast), a_thread->getCurrentNode() != nullptr));
        } else {
            Announce(id, _table.OnSceneChanged(id, std::move(cast)));
        }
    }
}
