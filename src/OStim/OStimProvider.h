#pragma once

#include "Core.h"
#include "OStim/ISceneProvider.h"

namespace osl
{
    // Turns OStim's thread reports into scenes. Shared by the native and the events-only provider, which differ
    // only in how the reports and the casts arrive.
    //
    // Nothing is polled from OStim: the reports fill a thread table, and ReadThread and IsAnimating read that table.
    //
    // Ends come from the ostim_thread_end mod event in both: it carries the thread ID and the reason together, and
    // OStim sends it for every thread it closes (Thread::close), right after its native stop listeners.
    class OStimProvider : public ISceneProvider
    {
    public:
        [[nodiscard]] std::optional<SceneInfo> ReadThread(int a_thread) const override;
        [[nodiscard]] bool IsAnimating(RE::Actor* a_actor) const override;
        void Reset() override { _table.Clear(); }

    protected:
        explicit OStimProvider(SceneEventHandler a_handler) :
            _handler(a_handler)
        {}

        // Any thread: passes on what a report means.
        void Announce(int a_thread, const core::ThreadTable::Report& a_report) const;

        // Any thread: an ostim_thread_end event, whose JSON says why the thread ended.
        void OnEndEvent(int a_thread, std::string_view a_json);

        // OStimNG GameAPI/GameEvents.cpp.
        static constexpr auto EndEvent = "ostim_thread_end"sv;

        core::ThreadTable _table;

    private:
        SceneEventHandler _handler;
    };
}
