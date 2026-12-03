#pragma once

// The settings page's Preview light: shown at the placement offsets from the player, regardless of darkness.
// Separate from scene lights; the only thing in the mod that updates every frame, and only while it's on.
namespace osl::Preview
{
    // The Preview checkbox. Any thread.
    void SetRequested(bool a_on);
    [[nodiscard]] bool IsRequested();

    // Preview is on or its light still exists, so Update() has work to do. Main thread only.
    [[nodiscard]] bool IsActive();

    // Places, moves or removes the preview light to match the settings, and turns Preview off once the
    // page has closed. Main thread only.
    void Update();

    // Update() on the main thread, from the menu. Queued at most once at a time.
    void QueueUpdate();

    // Turns Preview off and removes its light now. Returns 1 if there was a light. Main thread only.
    std::size_t Remove(std::string_view a_reason);

    // Where the preview light and the floor point below it are on screen, as 0-1 fractions of the screen from
    // the top-left. A point behind the camera or off screen isn't visible.
    struct Marker
    {
        bool lightVisible{ false };
        bool groundVisible{ false };
        float lightX{ 0.0f };
        float lightY{ 0.0f };
        float groundX{ 0.0f };
        float groundY{ 0.0f };
        std::uint32_t color{ 0 };  // 0xRRGGBB
    };

    // The marker from the last Update(), or nothing while there's no preview light. Any thread.
    [[nodiscard]] std::optional<Marker> GetMarker();
}
