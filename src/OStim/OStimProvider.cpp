#include "OStim/OStimProvider.h"

#include <nlohmann/json.hpp>

namespace osl
{
    namespace
    {
        // {"actors":[...],"metadata":[...],"originator":"normal","scene":"..."}; OStim before 7.4c has no originator.
        std::string Originator(std::string_view a_json)
        {
            const auto json = nlohmann::json::parse(a_json, nullptr, false);
            if (!json.is_object()) {
                return {};
            }
            const auto it = json.find("originator");
            return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
        }
    }

    void OStimProvider::Announce(int a_thread, const core::ThreadTable::Report& a_report) const
    {
        if (a_report.isNew) {
            _handler(SceneEvent::Setup, a_thread);
        }
        if (a_report.isStart) {
            _handler(SceneEvent::Start, a_thread);
        } else if (!a_report.isNew && !a_report.ticket) {
            _handler(SceneEvent::Changed, a_thread);
        }
    }

    void OStimProvider::OnEndEvent(int a_thread, std::string_view a_json)
    {
        const auto originator = Originator(a_json);
        logger::debug("Scene: OStim thread {} ended, originator '{}'", a_thread, originator);
        // After a game load OStim also ends the threads stored in the save, which never ran here.
        if (_table.OnEnd(a_thread)) {
            _handler(core::IsCastChange(originator) ? SceneEvent::Restarting : SceneEvent::Ending, a_thread);
        }
    }

    bool OStimProvider::IsAnimating(RE::Actor* a_actor) const
    {
        return a_actor && _table.HasActor(a_actor->GetFormID());
    }

    std::optional<SceneInfo> OStimProvider::ReadThread(int a_thread) const
    {
        const auto cast = _table.Find(a_thread);
        if (!cast) {
            return std::nullopt;
        }

        SceneInfo scene;
        scene.thread = a_thread;
        RE::Actor* center = nullptr;
        for (const auto id : *cast) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) {
                continue;
            }
            // OStim refuses children itself, so this is only a safeguard.
            if (actor->IsChild()) {
                logger::warn("Scene: thread {} includes a child actor, ignoring this scene", a_thread);
                return std::nullopt;
            }
            if (actor->IsPlayerRef()) {
                scene.involvesPlayer = true;
                center = actor;
            } else if (!center) {
                center = actor;
            }
            scene.participants.push_back(actor->GetHandle());
        }
        if (!center) {
            return std::nullopt;
        }
        scene.center = center->CreateRefHandle();
        return scene;
    }
}
