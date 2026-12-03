#include "OStim/OStimPapyrus.h"

namespace osl
{
    namespace
    {
        // OStimNG GameAPI/GameEvents.cpp: every ostim_thread_* event carries the thread ID in numArg, and
        // scenechanged carries the scene ID in strArg. They're sent for every thread, NPC-only ones included.
        constexpr auto StartEvent = "ostim_thread_start"sv;
        constexpr auto SceneChangedEvent = "ostim_thread_scenechanged"sv;

        // OThread.psc: Actor[] Function GetActors(int ThreadID) Global Native
        constexpr auto ThreadScript = "OThread";
        constexpr auto GetActorsFunction = "GetActors";

        class GetActorsCallback final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            GetActorsCallback(OStimPapyrusProvider* a_owner, int a_thread, std::uint64_t a_ticket) :
                _owner(a_owner),
                _thread(a_thread),
                _ticket(a_ticket)
            {}

            // Papyrus thread: the actors are only turned into FormIDs and queued.
            void operator()(RE::BSScript::Variable a_result) override
            {
                core::Cast ids;
                if (a_result.IsArray()) {
                    for (const auto* actor : a_result.Unpack<std::vector<RE::Actor*>>()) {
                        if (actor) {
                            ids.push_back(actor->GetFormID());
                        }
                    }
                }
                _owner->OnCast(_thread, _ticket, std::move(ids));
            }

            bool CanSave() const override { return false; }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            OStimPapyrusProvider* _owner;
            int _thread;
            std::uint64_t _ticket;
        };
    }

    bool OStimPapyrusProvider::Init()
    {
        auto* source = SKSE::GetModCallbackEventSource();
        if (!source) {
            logger::error("Scene: no SKSE mod callback source, can't hear OStim's events");
            return false;
        }
        source->AddEventSink(this);
        logger::info("Scene: listening to OStim's ostim_thread_* mod events");
        return true;
    }

    RE::BSEventNotifyControl OStimPapyrusProvider::ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*)
    {
        // Whatever thread OStim reports from: only updates the thread table and queues work.
        if (!a_event) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const std::string_view name(a_event->eventName.c_str());
        const bool start = name == StartEvent;
        const bool sceneChanged = name == SceneChangedEvent;
        if (!start && !sceneChanged && name != EndEvent) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const auto thread = core::ThreadIdFromArg(a_event->numArg);
        if (!thread) {
            return RE::BSEventNotifyControl::kContinue;
        }
        logger::debug("Scene: event {} thread={}{}{}", name, *thread, sceneChanged ? " scene=" : "", sceneChanged ? a_event->strArg.c_str() : "");

        if (!start && !sceneChanged) {
            OnEndEvent(*thread, a_event->strArg.c_str());
            return RE::BSEventNotifyControl::kContinue;
        }
        // The start event comes before the first scene change, so no scene is playing yet.
        const auto report = start ? _table.OnStart(*thread, std::nullopt, false) : _table.OnSceneChanged(*thread, std::nullopt);
        Announce(*thread, report);
        if (report.ticket) {
            RequestCast(*thread, *report.ticket);
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void OStimPapyrusProvider::RequestCast(int a_thread, std::uint64_t a_ticket)
    {
        auto* tasks = SKSE::GetTaskInterface();
        if (!tasks) {
            return;
        }
        tasks->AddTask([this, a_thread, a_ticket] {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                logger::error("Scene: no Papyrus VM, can't ask OStim for the cast");
                return;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback(new GetActorsCallback(this, a_thread, a_ticket));
            auto* args = RE::MakeFunctionArguments(std::int32_t{ a_thread });
            if (!vm->DispatchStaticCall(ThreadScript, GetActorsFunction, args, callback)) {
                logger::error("Scene: calling OThread.GetActors({}) failed", a_thread);
                return;
            }
            logger::debug("Scene: asked OThread.GetActors({}) for the cast", a_thread);
        });
    }

    void OStimPapyrusProvider::OnCast(int a_thread, std::uint64_t a_ticket, core::Cast a_cast)
    {
        if (const auto report = _table.OnCast(a_thread, a_ticket, std::move(a_cast))) {
            Announce(a_thread, *report);
        } else {
            logger::debug("Scene: dropped a cast answer for thread {} (empty, or the thread has ended or changed since)", a_thread);
        }
    }
}
