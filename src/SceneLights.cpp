#include "SceneLights.h"

#include "Config.h"
#include "LightLevel.h"
#include "OStim/ISceneProvider.h"
#include "PointLight.h"

namespace osl::SceneLights
{
    namespace
    {
        // OStim has only queued the actors' placement when a scene starts. This long after, they're in place and
        // a player scene's screen is still black from OStim's start fade (it starts clearing 550 ms after).
        constexpr auto SettleTime = 500ms;

        // One scene's light. Everything here is touched on the main thread only.
        struct Entry
        {
            RE::NiPointer<RE::NiPointLight> light;
            std::vector<RE::ActorHandle> participants;
            RE::FormID cell{ 0 };  // the player's cell when the light was added
        };

        // An actor as the scene's start was reported.
        struct Baseline
        {
            RE::FormID actor{ 0 };
            std::optional<float> level;
            bool lit{ false };
        };

        // A scene that has started, with or without a light.
        struct Record
        {
            std::uint64_t instance{ 0 };  // tells scenes in the same thread ID apart
            bool decided{ false };        // the one darkness check is over, or never comes
            core::Cast cast;
            std::vector<Baseline> baseline;
            std::optional<Entry> light;
        };

        // By OStim thread ID.
        std::map<int, Record> g_scenes;

        // Scenes OStim is restarting with another cast, lights included.
        core::RestartCarry<Record> g_restarting;

        std::uint64_t g_nextInstance{ 1 };

        // Bumped on every game load. Work queued before a load carries the old value and is dropped.
        std::atomic<std::uint32_t> g_generation{ 0 };

        std::string_view EventName(SceneEvent a_event)
        {
            switch (a_event) {
            case SceneEvent::Setup:
                return "setup"sv;
            case SceneEvent::Start:
                return "start"sv;
            case SceneEvent::Ending:
                return "ending"sv;
            case SceneEvent::Restarting:
                return "restarting with another cast"sv;
            default:
                return "changed"sv;
            }
        }

        RE::FormID PlayerCellID()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            return cell ? cell->GetFormID() : 0;
        }

        // Sends work to the main thread from any thread, unless a game load comes in between.
        void QueueFor(std::uint32_t a_generation, std::function<void()> a_work)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_generation, work = std::move(a_work)] {
                    if (a_generation == g_generation.load()) {
                        work();
                    }
                });
            }
        }

        // Runs where the queued work came from; everything that touches the game is sent to the main thread.
        void Queue(std::function<void()> a_work)
        {
            QueueFor(g_generation.load(), std::move(a_work));
        }

        // Queue after a_delay. A one-shot wait on its own thread, as OStim does for its fades, so nothing runs per frame.
        void QueueAfter(std::chrono::milliseconds a_delay, std::function<void()> a_work)
        {
            std::thread([a_delay, generation = g_generation.load(), work = std::move(a_work)]() mutable {
                std::this_thread::sleep_for(a_delay);
                QueueFor(generation, std::move(work));
            }).detach();
        }

        std::size_t LightCount()
        {
            auto count = static_cast<std::size_t>(std::ranges::count_if(g_scenes, [](const auto& a_scene) { return a_scene.second.light.has_value(); }));
            g_restarting.ForEach([&](const Record& a_record) { count += a_record.light ? 1 : 0; });
            return count;
        }

        bool RemoveLight(Record& a_record, int a_thread, std::string_view a_reason)
        {
            if (!a_record.light) {
                return false;
            }
            PointLight::Remove(a_record.light->light);
            a_record.light.reset();
            logger::debug("Light removed: thread={} ({})", a_thread, a_reason);
            return true;
        }

        // Forgets a scene and its light.
        void RemoveThread(int a_thread, std::string_view a_reason)
        {
            if (const auto it = g_scenes.find(a_thread); it != g_scenes.end()) {
                RemoveLight(it->second, a_thread, a_reason);
                g_scenes.erase(it);
            }
        }

        // A scene loses its light when one of its actors leaves it or unloads. When none of them is in a scene any
        // more, the thread has closed and its own event, already queued, says whether it's restarting.
        void RemoveFinishedScenes()
        {
            const auto& provider = Scene::Get();
            for (auto& [thread, record] : g_scenes) {
                if (!record.light) {
                    continue;
                }
                std::size_t present = 0;
                std::size_t animating = 0;
                for (const auto& handle : record.light->participants) {
                    if (const auto actor = handle.get()) {
                        ++present;
                        animating += provider.IsAnimating(actor.get()) ? 1 : 0;
                    }
                }
                if (core::ActorsLeft(record.light->participants.size(), present, animating)) {
                    RemoveLight(record, thread, "an actor left the scene"sv);
                }
            }
        }

        // The scene's own position and heading: see SceneInfo::center. Falls back to its first loaded actor.
        RE::TESObjectREFR* SceneCenter(const SceneInfo& a_scene, RE::NiPointer<RE::TESObjectREFR>& a_hold)
        {
            a_hold = a_scene.center.get();
            if (!a_hold) {
                for (const auto& handle : a_scene.participants) {
                    if (auto actor = handle.get()) {
                        a_hold = RE::NiPointer<RE::TESObjectREFR>(actor.get());
                        break;
                    }
                }
            }
            return a_hold.get();
        }

        // Adds the scene's light at the placement offsets from its center and facing. No checks; the callers decide.
        bool PlaceLight(Record& a_record, const SceneInfo& a_scene, const Settings& a_settings)
        {
            RE::NiPointer<RE::TESObjectREFR> hold;
            const auto* center = SceneCenter(a_scene, hold);
            if (!center) {
                logger::debug("Scene: thread={} has no loaded actor, no light", a_scene.thread);
                return false;
            }
            const auto origin = center->GetPosition();
            const auto spot = core::OffsetFromHeading({ origin.x, origin.y, origin.z }, center->GetAngleZ(), a_settings.forward, a_settings.right, a_settings.height);
            const RE::NiPoint3 position{ spot.x, spot.y, spot.z };

            auto light = PointLight::Add(position, a_settings.color, a_settings.intensity, a_settings.radius, a_settings.shadows);
            if (!light) {
                return false;
            }
            a_record.light = Entry{ std::move(light), a_scene.participants, PlayerCellID() };
            logger::debug("Light added: thread={} at ({:.0f}, {:.0f}, {:.0f}) from {:08X}, heading {:.2f}{}", a_scene.thread, position.x, position.y,
                position.z, center->GetFormID(), center->GetAngleZ(), a_settings.shadows ? ", with shadows" : "");
            return true;
        }

        core::Cast CastOf(const SceneInfo& a_scene)
        {
            core::Cast cast;
            for (const auto& handle : a_scene.participants) {
                if (const auto actor = handle.get()) {
                    cast.push_back(actor->GetFormID());
                }
            }
            return cast;
        }

        std::string LevelText(const std::optional<float>& a_level)
        {
            return a_level ? std::format("{:.1f}", *a_level) : "unknown"s;
        }

        // What the actors' light levels are before OStim's own actor lights come on.
        std::vector<Baseline> ReadBaseline(const SceneInfo& a_scene)
        {
            std::vector<Baseline> result;
            for (const auto& handle : a_scene.participants) {
                if (const auto actor = handle.get()) {
                    result.push_back({ actor->GetFormID(), LightLevel::Get(actor.get()), LightLevel::HasLightEffect(actor.get()) });
                }
            }
            return result;
        }

        // The actors are in place: checks the light level once and adds the scene's light if it's dark.
        void CheckDarkness(int a_thread, std::uint64_t a_instance);

        void CheckDarknessSoon(int a_thread, std::uint64_t a_instance)
        {
            QueueAfter(SettleTime, [a_thread, a_instance] { CheckDarkness(a_thread, a_instance); });
        }

        void CheckDarkness(int a_thread, std::uint64_t a_instance)
        {
            const auto it = g_scenes.find(a_thread);
            if (it == g_scenes.end() || it->second.instance != a_instance || it->second.decided) {
                return;
            }
            // Actors don't move while the game is paused.
            if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) {
                CheckDarknessSoon(a_thread, a_instance);
                return;
            }
            auto& record = it->second;
            record.decided = true;

            const auto settings = Config::Get();
            if (!settings->enabled) {
                return;
            }
            if (record.light) {
                logger::debug("Scene: thread={} already has a light", a_thread);
                return;
            }
            const auto scene = Scene::Get().ReadThread(a_thread);
            if (!scene) {
                logger::debug("Scene: thread={} has no animating actors, no light", a_thread);
                return;
            }
            if (settings->playerScenesOnly && !scene->involvesPlayer) {
                logger::debug("Scene: thread={} doesn't include the player, no light (Player scenes only)", a_thread);
                return;
            }

            std::vector<core::LightReading> readings;
            for (const auto& handle : scene->participants) {
                const auto actor = handle.get();
                if (!actor) {
                    continue;
                }
                core::LightReading reading;
                reading.settled = LightLevel::Get(actor.get());
                reading.litSettled = LightLevel::HasLightEffect(actor.get());
                // An actor without a start reading didn't gain a light as far as we know.
                reading.litAtStart = reading.litSettled;
                if (const auto start = std::ranges::find(record.baseline, actor->GetFormID(), &Baseline::actor); start != record.baseline.end()) {
                    reading.atStart = start->level;
                    reading.litAtStart = start->lit;
                }
                logger::debug("Scene: thread={} light level {} (at start {}){}: {}", a_thread, LevelText(reading.settled), LevelText(reading.atStart),
                    reading.GainedLight() ? ", got an actor light" : (reading.litSettled ? ", has a light effect" : ""), actor->GetDisplayFullName());
                readings.push_back(reading);
            }
            if (std::ranges::any_of(readings, &core::LightReading::GainedLight)) {
                logger::debug("Scene: thread={} uses the levels from the start, before the actor lights", a_thread);
            }
            const auto darkest = core::Darkest(core::LevelsToUse(readings));
            if (!darkest) {
                logger::debug("Scene: thread={} no light level could be read, no light", a_thread);
                return;
            }
            if (!core::NeedsLight(*darkest, settings->darknessThreshold)) {
                logger::debug("Scene: thread={} darkest {:.1f} >= threshold {:.0f}, no light", a_thread, *darkest, settings->darknessThreshold);
                return;
            }
            if (LightCount() >= core::MaxSceneLights) {
                logger::info("Scene: thread={} is dark but {} scenes already have a light, no light", a_thread, core::MaxSceneLights);
                return;
            }
            logger::debug("Scene: thread={} darkest {:.1f} < threshold {:.0f}", a_thread, *darkest, settings->darknessThreshold);
            PlaceLight(record, *scene, *settings);
        }

        // A new scene: checked once its actors are in place, unless it's one OStim restarted with another cast,
        // which keeps its light and its decision.
        void OnSceneStart(int a_thread)
        {
            const auto settings = Config::Get();
            const auto scene = Scene::Get().ReadThread(a_thread);
            auto& record = g_scenes[a_thread];
            record.instance = g_nextInstance++;
            if (!scene) {
                // A child, or gone already. If it's a restarted scene, its held light goes when its wait runs out.
                logger::debug("Scene: thread={} has no animating actors, no light", a_thread);
                record.decided = true;
                return;
            }
            record.cast = CastOf(*scene);

            if (auto held = g_restarting.Take(record.cast)) {
                logger::debug("Scene: thread={} is a restarted scene{}", a_thread, held->light ? ", its light stays" : "");
                if (record.light || record.decided) {
                    // The toggle key got here first.
                    RemoveLight(*held, a_thread, "the restarted scene has its own"sv);
                } else {
                    record.decided = held->decided;
                    record.light = std::move(held->light);
                    if (record.light) {
                        record.light->participants = scene->participants;
                    }
                }
            }

            if (record.decided) {
                return;
            }
            if (!settings->enabled) {
                record.decided = true;
                return;
            }
            if (settings->playerScenesOnly && !scene->involvesPlayer) {
                logger::debug("Scene: thread={} doesn't include the player, no light (Player scenes only)", a_thread);
                record.decided = true;
                return;
            }
            record.baseline = ReadBaseline(*scene);
            CheckDarknessSoon(a_thread, record.instance);
        }

        // OStim closed the thread to start it again with another cast. Its light waits where it is.
        void OnSceneRestarting(int a_thread)
        {
            auto node = g_scenes.extract(a_thread);
            if (!node) {
                return;
            }
            auto& record = node.mapped();
            logger::debug("Scene: thread={} held for its restart{}", a_thread, record.light ? ", with its light" : "");
            auto cast = record.cast;
            const auto key = g_restarting.Add(std::move(cast), std::move(record));
            QueueAfter(std::chrono::milliseconds(core::RestartCarry<Record>::LifetimeMs), [key, a_thread] {
                if (auto held = g_restarting.Expire(key)) {
                    logger::debug("Scene: the restart of thread {} never came", a_thread);
                    RemoveLight(*held, a_thread, "its scene didn't restart"sv);
                }
            });
        }

        // An actor can join or leave without a restart (OStim's legacy script functions).
        void UpdateCast(int a_thread)
        {
            const auto it = g_scenes.find(a_thread);
            if (it == g_scenes.end()) {
                return;
            }
            if (const auto scene = Scene::Get().ReadThread(a_thread)) {
                it->second.cast = CastOf(*scene);
            }
        }

        void HandleSceneEvent(SceneEvent a_event, int a_thread)
        {
            switch (a_event) {
            case SceneEvent::Setup:
                // A new scene in this thread: any light still here belongs to the last one.
                RemoveThread(a_thread, "new scene set up"sv);
                break;
            case SceneEvent::Ending:
                RemoveThread(a_thread, "scene ended"sv);
                break;
            case SceneEvent::Restarting:
                OnSceneRestarting(a_thread);
                break;
            case SceneEvent::Changed:
                UpdateCast(a_thread);
                break;
            default:
                break;
            }
            RemoveFinishedScenes();
            if (a_event == SceneEvent::Start) {
                OnSceneStart(a_thread);
            }
        }

        // The toggle key: the player's scene gets a light whatever the light level, Player scenes only and the
        // light cap, or loses the one it has.
        void TogglePlayerLight()
        {
            const auto settings = Config::Get();
            if (!settings->enabled) {
                return;
            }
            RemoveFinishedScenes();
            constexpr int thread = core::PlayerThreadId;
            const auto scene = Scene::Get().ReadThread(thread);
            if (!scene || !scene->involvesPlayer) {
                logger::debug("Toggle key: you're not in a scene, nothing to do");
                return;
            }
            auto& record = g_scenes[thread];
            if (record.instance == 0) {
                record.instance = g_nextInstance++;
                record.cast = CastOf(*scene);
            }
            record.decided = true;  // the player's choice stands
            if (RemoveLight(record, thread, "toggle key"sv)) {
                logger::info("Toggle key: removed the light from thread {}", thread);
            } else if (PlaceLight(record, *scene, *settings)) {
                logger::info("Toggle key: added a light to thread {}", thread);
            }
        }

        // The player left the lights' cell: they go. While the player is between cells there's no cell yet,
        // so wait for the next event.
        void HandleCellChange()
        {
            const auto cell = PlayerCellID();
            if (cell == 0) {
                return;
            }
            for (auto& [thread, record] : g_scenes) {
                if (record.light && record.light->cell != cell) {
                    RemoveLight(record, thread, "player left the cell"sv);
                }
            }
            g_restarting.ForEach([&](Record& a_record) {
                if (a_record.light && a_record.light->cell != cell) {
                    RemoveLight(a_record, -1, "player left the cell"sv);
                }
            });
        }

        // OStim reports on its own threads, a Papyrus thread or the main thread.
        void OnSceneEvent(SceneEvent a_event, int a_thread)
        {
            logger::debug("Scene: thread={} {}", a_thread, EventName(a_event));
            Queue([a_event, a_thread] { HandleSceneEvent(a_event, a_thread); });
        }

        class CellSink final : public RE::BSTEventSink<RE::BGSActorCellEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
            {
                if (a_event) {
                    Queue(HandleCellChange);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        CellSink g_cellSink;
    }

    void Initialize()
    {
        Scene::Initialize(OnSceneEvent);
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            player->AsBGSActorCellEventSource()->AddEventSink(&g_cellSink);
        } else {
            logger::warn("Scene: no player yet, lights are removed on scene end and game load but not on cell change");
        }
    }

    std::size_t RemoveAll(std::string_view a_reason)
    {
        std::size_t removed = 0;
        for (auto& [thread, record] : g_scenes) {
            removed += RemoveLight(record, thread, a_reason) ? 1 : 0;
        }
        g_restarting.ForEach([&](Record& a_record) { removed += RemoveLight(a_record, -1, a_reason) ? 1 : 0; });
        if (removed > 0) {
            logger::debug("Lights: removed {} scene light(s) ({})", removed, a_reason);
        }
        return removed;
    }

    void QueueRemoveAll(std::string_view a_reason)
    {
        Queue([reason = std::string(a_reason)] { RemoveAll(reason); });
    }

    void QueueTogglePlayerLight()
    {
        Queue(TogglePlayerLight);
    }

    void OnGameLoad()
    {
        g_generation.fetch_add(1);
        RemoveAll("game load"sv);
        g_scenes.clear();
        g_restarting.Clear();
        // OStim drops its threads during the load without ending them, so forget them here too.
        Scene::Get().Reset();
    }
}
