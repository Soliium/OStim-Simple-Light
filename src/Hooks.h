#pragma once

namespace osl::Hooks
{
    // Per-frame main-thread hook (a call inside Main::Update), used only by the Preview light.
    // Call from SKSEPluginLoad.
    void Install();
}
