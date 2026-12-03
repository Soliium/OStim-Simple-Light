#include "PointLight.h"

#include "Core.h"

namespace osl::PointLight
{
    namespace
    {
        // The world scene graph's root (index 0). Indices 1-3 are other scene graphs, such as the menu's.
        RE::ShadowSceneNode* WorldSceneNode()
        {
            return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
        }
    }

    RE::NiPointer<RE::NiPointLight> Add(const RE::NiPoint3& a_position, std::uint32_t a_color, float a_intensity, float a_radius, bool a_shadows)
    {
        auto* sceneNode = WorldSceneNode();
        if (!sceneNode) {
            logger::warn("Light: no world scene node, light not added");
            return nullptr;
        }

        RE::NiPointer<RE::NiPointLight> light{ RE::NiPointLight::Create() };
        if (!light) {
            logger::error("Light: could not create NiPointLight");
            return nullptr;
        }
        light->name = MOD_NAME;

        // Brightness is diffuse * fade, as for lights placed from LIGH forms.
        const auto rgb = core::ToRgb(a_color);
        auto& data = light->GetLightRuntimeData();
        data.ambient = RE::NiColor(0.0f, 0.0f, 0.0f);
        data.diffuse = RE::NiColor(rgb.r, rgb.g, rgb.b);
        data.radius = RE::NiPoint3(a_radius, a_radius, a_radius);
        data.fade = a_intensity;
        light->SetLightAttenuation(a_radius);

        // The light has no parent node, so nothing updates its transform: set both. It never moves.
        light->local.translate = a_position;
        light->world.translate = a_position;
        light->worldBound.center = a_position;
        light->worldBound.radius = a_radius;

        // Shadow values are the ones an omni-shadow LIGH form gets (as Light Placer fills them): a full-sphere
        // field of view, falloff 1, near distance 5, depth bias 1.
        RE::ShadowSceneNode::LIGHT_CREATE_PARAMS params{};
        params.dynamic = true;          // lights everything in range each frame, actors included
        params.shadowLight = a_shadows;
        params.portalStrict = false;    // not limited to the room it sits in
        params.affectLand = true;
        params.affectWater = true;
        params.neverFades = true;       // no distance fade-out
        params.fov = a_shadows ? RE::NI_TWO_PI : 1.0f;  // the next four only matter for shadow lights
        params.falloff = 1.0f;
        params.nearDistance = 5.0f;
        params.depthBias = 1.0f;
        params.sceneGraphIndex = 0;
        params.restrictedNode = nullptr;
        params.lensFlareData = nullptr;

        if (!sceneNode->AddLight(light.get(), params)) {
            logger::warn("Light: the scene node refused the light");
            return nullptr;
        }
        return light;
    }

    void Remove(RE::NiPointer<RE::NiPointLight>& a_light)
    {
        if (!a_light) {
            return;
        }
        if (auto* sceneNode = WorldSceneNode()) {
            sceneNode->RemoveLight(a_light.get());
        }
        a_light.reset();
    }
}
