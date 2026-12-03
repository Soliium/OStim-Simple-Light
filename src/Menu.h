#pragma once

namespace osl::Menu
{
    // Adds the "OSimple Light" page to SKSE Menu Framework if it's installed and has every
    // function the page uses. Without it the mod runs from the INI. Call on kPostLoad.
    void Register();

    // A framework window that takes input is open, such as the settings menu.
    [[nodiscard]] bool IsBlockingWindowOpen();

    // The settings page drew within the last half second while a framework window is open, so it's showing.
    [[nodiscard]] bool IsPageVisible();
}
