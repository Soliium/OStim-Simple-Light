#include "Preview.h"

#include "Config.h"
#include "Menu.h"
#include "PointLight.h"

namespace osl::Preview
{
    namespace
    {
        // Moving less than this doesn't rebuild the light.
        constexpr float MoveTolerance = 1.0f;

        std::atomic<bool> g_requested{ false };
        std::atomic<bool> g_updateQueued{ false };

        // Main thread only.
        RE::NiPointer<RE::NiPointLight> g_light;
        std::shared_ptr<const Settings> g_builtWith;  // settings the current light was made with
        RE::NiPoint3 g_builtAt;

        // Written on the main thread, read by the menu on the render thread.
        std::mutex g_markerLock;
        std::optional<Marker> g_marker;

        void SetMarker(std::optional<Marker> a_marker)
        {
            const std::scoped_lock lock(g_markerLock);
            g_marker = a_marker;
        }

        // A world point as 0-1 screen fractions from the top-left, if it's in front of the camera and on screen.
        std::optional<std::pair<float, float>> ToScreen(RE::NiCamera& a_camera, const RE::NiPoint3& a_point)
        {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            a_camera.WorldPtToScreenPt3(a_point, x, y, z, 1e-5f);
            // y counts up from the bottom; z is negative behind the camera.
            if (z <= 0.0f || x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f) {
                return std::nullopt;
            }
            return std::pair{ x, 1.0f - y };
        }

        // The light and the point level with a_floorZ straight below it, as seen by the world camera.
        void UpdateMarker(const RE::NiPoint3& a_light, float a_floorZ, std::uint32_t a_color)
        {
            auto* camera = RE::Main::WorldRootCamera();
            if (!camera) {
                SetMarker(std::nullopt);
                return;
            }
            Marker marker;
            marker.color = a_color;
            if (const auto light = ToScreen(*camera, a_light)) {
                marker.lightVisible = true;
                std::tie(marker.lightX, marker.lightY) = *light;
            }
            if (const auto ground = ToScreen(*camera, { a_light.x, a_light.y, a_floorZ })) {
                marker.groundVisible = true;
                std::tie(marker.groundX, marker.groundY) = *ground;
            }
            SetMarker(marker);
        }
    }

    std::optional<Marker> GetMarker()
    {
        const std::scoped_lock lock(g_markerLock);
        return g_marker;
    }

    void SetRequested(bool a_on)
    {
        g_requested.store(a_on);
        logger::debug("Preview: {}", a_on ? "on" : "off");
    }

    bool IsRequested()
    {
        return g_requested.load();
    }

    bool IsActive()
    {
        return g_requested.load() || g_light;
    }

    std::size_t Remove(std::string_view a_reason)
    {
        g_requested.store(false);
        g_builtWith.reset();
        SetMarker(std::nullopt);
        if (!g_light) {
            return 0;
        }
        PointLight::Remove(g_light);
        logger::debug("Preview: light removed ({})", a_reason);
        return 1;
    }

    void Update()
    {
        if (!g_requested.load()) {
            Remove("turned off"sv);
            return;
        }
        const auto settings = Config::Get();
        if (!settings->enabled) {
            Remove("mod disabled"sv);
            return;
        }
        if (!Menu::IsPageVisible()) {
            Remove("settings page closed"sv);
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->GetParentCell()) {
            Remove("no player cell"sv);
            return;
        }

        const auto origin = player->GetPosition();
        const auto spot = core::OffsetFromHeading({ origin.x, origin.y, origin.z }, player->GetAngleZ(), settings->forward, settings->right, settings->height);
        const RE::NiPoint3 position{ spot.x, spot.y, spot.z };
        if (!g_light || settings != g_builtWith || position.GetDistance(g_builtAt) >= MoveTolerance) {
            // Rebuilt rather than edited, so every setting and the position always go through the same path
            // as a scene light.
            PointLight::Remove(g_light);
            g_light = PointLight::Add(position, settings->color, settings->intensity, settings->radius, settings->shadows);
            g_builtWith = settings;
            g_builtAt = position;
        }

        // The camera can move while the light doesn't, so the marker is projected every frame.
        if (g_light) {
            UpdateMarker(position, origin.z, settings->color);
        } else {
            SetMarker(std::nullopt);
        }
    }

    void QueueUpdate()
    {
        if (g_updateQueued.exchange(true)) {
            return;
        }
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([] {
                g_updateQueued.store(false);
                Update();
            });
        } else {
            g_updateQueued.store(false);
        }
    }
}
