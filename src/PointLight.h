#pragma once

namespace osl::PointLight
{
    // Creates an NiPointLight at a fixed world position, reaching a_radius units, and registers it with the
    // world's ShadowSceneNode, as an omni shadow light if a_shadows. No form, no reference, nothing in the save.
    // Main thread only. Returns null if the scene graph isn't there (e.g. during a load).
    [[nodiscard]] RE::NiPointer<RE::NiPointLight> Add(const RE::NiPoint3& a_position, std::uint32_t a_color, float a_intensity, float a_radius, bool a_shadows);

    // Unregisters the light and drops this reference to it. Safe on a null pointer. Main thread only.
    void Remove(RE::NiPointer<RE::NiPointLight>& a_light);
}
