#pragma once

// Game-independent logic, kept free of CommonLib so tests/core_tests.cpp can run it outside Skyrim.

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace osl::core
{
    // Most scene lights at once. Further dark scenes get none until one ends.
    inline constexpr std::size_t MaxSceneLights = 4;


    // Warm candle tone, 0xRRGGBB.
    inline constexpr std::uint32_t DefaultColor = 0xFFD9A6;

    [[nodiscard]] inline std::string_view Trim(std::string_view a_text)
    {
        constexpr std::string_view whitespace = " \t\r\n";
        const auto first = a_text.find_first_not_of(whitespace);
        if (first == std::string_view::npos) {
            return {};
        }
        return a_text.substr(first, a_text.find_last_not_of(whitespace) - first + 1);
    }

    [[nodiscard]] inline std::int64_t NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // "FFD9A6" (or "#FFD9A6"), case-insensitive, to 0xRRGGBB. Anything else is nothing.
    [[nodiscard]] inline std::optional<std::uint32_t> ParseHexColor(std::string_view a_text)
    {
        auto text = Trim(a_text);
        if (text.starts_with('#')) {
            text.remove_prefix(1);
        }
        if (text.size() != 6) {
            return std::nullopt;
        }
        std::uint32_t value = 0;
        const auto end = text.data() + text.size();
        const auto [last, error] = std::from_chars(text.data(), end, value, 16);
        if (error != std::errc{} || last != end) {
            return std::nullopt;
        }
        return value;
    }

    [[nodiscard]] inline std::string FormatHexColor(std::uint32_t a_color)
    {
        return std::format("{:06X}", a_color & 0xFFFFFF);
    }

    struct Rgb
    {
        float r{ 0.0f };
        float g{ 0.0f };
        float b{ 0.0f };
    };

    // 0xRRGGBB to 0-1 channels.
    [[nodiscard]] constexpr Rgb ToRgb(std::uint32_t a_color)
    {
        return { static_cast<float>((a_color >> 16) & 0xFF) / 255.0f, static_cast<float>((a_color >> 8) & 0xFF) / 255.0f,
            static_cast<float>(a_color & 0xFF) / 255.0f };
    }

    // 0-1 channels to 0xRRGGBB, rounded and clamped.
    [[nodiscard]] inline std::uint32_t FromRgb(const Rgb& a_rgb)
    {
        const auto channel = [](float a_value) {
            return static_cast<std::uint32_t>(std::lround(std::clamp(a_value, 0.0f, 1.0f) * 255.0f));
        };
        return (channel(a_rgb.r) << 16) | (channel(a_rgb.g) << 8) | channel(a_rgb.b);
    }

    // Clamps to [a_min, a_max] and snaps to the nearest step counted from a_min.
    [[nodiscard]] inline float SnapToStep(float a_value, float a_min, float a_max, float a_step)
    {
        auto value = std::clamp(a_value, a_min, a_max);
        if (a_step > 0.0f) {
            value = a_min + std::round((value - a_min) / a_step) * a_step;
            // Drop float noise such as 0.95000005.
            value = std::round(value * 10000.0f) / 10000.0f;
        }
        return std::clamp(value, a_min, a_max);
    }

    struct Vec3
    {
        float x{ 0.0f };
        float y{ 0.0f };
        float z{ 0.0f };
    };

    // A point a_forward units ahead, a_right units to the right and a_up units above a_origin, for something
    // facing a_heading. Skyrim headings are radians clockwise from north (+Y): 0 faces +Y, pi/2 faces +X.
    [[nodiscard]] inline Vec3 OffsetFromHeading(const Vec3& a_origin, float a_heading, float a_forward, float a_right, float a_up)
    {
        const float s = std::sin(a_heading);
        const float c = std::cos(a_heading);
        return { a_origin.x + a_forward * s + a_right * c, a_origin.y + a_forward * c - a_right * s, a_origin.z + a_up };
    }

    // The lowest light level, or nothing for an empty list.
    [[nodiscard]] inline std::optional<float> Darkest(std::span<const float> a_levels)
    {
        if (a_levels.empty()) {
            return std::nullopt;
        }
        return *std::ranges::min_element(a_levels);
    }

    // A scene gets a light when its darkest participant is below the threshold.
    [[nodiscard]] constexpr bool NeedsLight(float a_darkest, float a_threshold)
    {
        return a_darkest < a_threshold;
    }

    // One actor's light level twice: at the scene's start report, before OStim's own actor lights are on, and once
    // the actors are in place.
    struct LightReading
    {
        std::optional<float> atStart;
        std::optional<float> settled;
        bool litAtStart{ false };  // had a light effect (a torch doesn't count, Candlelight and OStim's lights do)
        bool litSettled{ false };

        // Got a light effect as the scene started, as OStim's actor lights are.
        [[nodiscard]] constexpr bool GainedLight() const { return litSettled && !litAtStart; }
    };

    // The levels to judge a scene by: where the actors are now, unless one of them gained a light at the start.
    // That light could brighten the others too, so then every actor counts with the level before it, if known.
    [[nodiscard]] inline std::vector<float> LevelsToUse(std::span<const LightReading> a_readings)
    {
        const bool gained = std::ranges::any_of(a_readings, &LightReading::GainedLight);
        std::vector<float> levels;
        levels.reserve(a_readings.size());
        for (const auto& reading : a_readings) {
            const auto level = gained && reading.atStart ? reading.atStart : reading.settled;
            if (level) {
                levels.push_back(*level);
            }
        }
        return levels;
    }

    // Confirmation shown after Remove all lights.
    [[nodiscard]] inline std::string RemovedText(std::size_t a_count)
    {
        return a_count == 1 ? std::string("Removed 1 light.") : std::format("Removed {} lights.", a_count);
    }

    // ---------------------------------------------------------------------------------------------
    // OStim Standalone versions
    // ---------------------------------------------------------------------------------------------

    // A version packed the way SKSE packs plugin versions (REL::Version::pack), which is also how OStim
    // Standalone numbers itself since 7.3: 7.5.2a = 7.5.2.1 = 0x07050021.
    [[nodiscard]] constexpr std::uint32_t PackVersion(std::uint32_t a_major, std::uint32_t a_minor, std::uint32_t a_patch, std::uint32_t a_hotfix)
    {
        return ((a_major & 0xFF) << 24) | ((a_minor & 0xFF) << 16) | ((a_patch & 0xFFF) << 4) | (a_hotfix & 0xF);
    }

    [[nodiscard]] inline std::string VersionText(std::uint32_t a_packed)
    {
        return std::format("{}.{}.{}.{}", a_packed >> 24, (a_packed >> 16) & 0xFF, (a_packed >> 4) & 0xFFF, a_packed & 0xF);
    }

    // OStim 7.3.1 is the first with every ostim_thread_* event this mod reads (scenechanged 7.2d, the end
    // event's JSON 7.3.1). Anything below 7 is OStim SE or OStim NG.
    inline constexpr std::uint32_t OStimMinimumVersion = PackVersion(7, 3, 1, 0);
    inline constexpr std::uint32_t OStimFirstStandalone = PackVersion(7, 0, 0, 0);

    // The ThreadInterface ABI the vendored headers (OStim 7.5.2a) describe, and the newest OStim checked to have it.
    inline constexpr std::uint32_t OStimThreadAbi = 3;
    inline constexpr std::uint32_t OStimNewestKnownVersion = PackVersion(7, 5, 2, 1);

    // ThreadInterface::getVersion() returned a small ABI number up to 7.5b (1, 2, then 3 from 7.5a) and the
    // packed plugin version from 7.5c (0x07050003) on. Maps either to an ABI number, or nothing for a version
    // newer than this build knows, whose interface may have changed.
    [[nodiscard]] constexpr std::optional<std::uint32_t> OStimAbiFromInterfaceVersion(std::uint32_t a_reported)
    {
        constexpr std::uint32_t firstPacked = PackVersion(7, 5, 0, 3);
        if (a_reported < PackVersion(1, 0, 0, 0)) {
            return a_reported;
        }
        if (a_reported >= firstPacked && a_reported <= OStimNewestKnownVersion) {
            return OStimThreadAbi;
        }
        return std::nullopt;
    }

    // ---------------------------------------------------------------------------------------------
    // OStim threads
    // ---------------------------------------------------------------------------------------------

    // Actor FormIDs, in OStim's position order.
    using Cast = std::vector<std::uint32_t>;

    // OThread.psc: the thread containing the player always has the ID 0.
    inline constexpr int PlayerThreadId = 0;

    // Thread ID from an OStim mod event's numArg, which carries it as a float.
    [[nodiscard]] inline std::optional<int> ThreadIdFromArg(float a_arg)
    {
        if (!std::isfinite(a_arg) || a_arg < -0.5f || a_arg > 1.0e6f) {
            return std::nullopt;
        }
        return static_cast<int>(std::lround(a_arg));
    }

    // The "originator" in OStim's ostim_thread_end: what ended the thread. These three mean OStim is about to
    // start it again with another cast (ThreadManager::migrateThread); anything else is a real end.
    [[nodiscard]] constexpr bool IsCastChange(std::string_view a_originator)
    {
        return a_originator == "add" || a_originator == "remove" || a_originator == "swap";
    }

    // Whether a scene lost an actor: one unloaded, or one is out of the scene while another is still in it. When
    // none is in a scene any more, the whole thread has closed, which has its own event.
    [[nodiscard]] constexpr bool ActorsLeft(std::size_t a_total, std::size_t a_present, std::size_t a_animating)
    {
        return a_present < a_total || (a_animating > 0 && a_animating < a_total);
    }
    // Every running OStim thread, built from OStim's start, scene-changed and end reports. Safe from any
    // thread: OStim reports on the main thread, Papyrus threads and its own background threads. It holds FormIDs,
    // never an OStim object, so nothing dangles once OStim deletes a thread.
    //
    // A report may come with the cast (native interface) or without it (mod events). Without it, the report
    // returns a ticket: ask OStim for the cast and hand the answer to OnCast with that ticket. An answer to an
    // older request, or for a thread that has ended since, is dropped.
    //
    // Order: OStim's native listeners report a thread's first scene before its start; the mod events report
    // the start first. Both are handled. A scene starts, once per thread, when its start and a scene have been
    // reported and its cast is known.
    class ThreadTable
    {
    public:
        struct Report
        {
            bool isNew{ false };    // the first report of this thread
            bool isStart{ false };  // its scene has started, reported once
            std::optional<std::uint64_t> ticket;
        };

        Report OnStart(int a_id, std::optional<Cast> a_cast, bool a_scenePlaying)
        {
            const std::scoped_lock lock(_lock);
            auto [it, created] = _threads.try_emplace(a_id);
            if (!created && it->second.started) {
                // A second start without an end: the old thread is gone.
                it->second = {};
                created = true;
            }
            auto& thread = it->second;
            thread.started = true;
            thread.playing = thread.playing || a_scenePlaying;
            return Update(thread, created, std::move(a_cast));
        }

        Report OnSceneChanged(int a_id, std::optional<Cast> a_cast)
        {
            const std::scoped_lock lock(_lock);
            auto [it, created] = _threads.try_emplace(a_id);
            it->second.playing = true;
            return Update(it->second, created, std::move(a_cast));
        }

        // Nothing when the answer no longer counts.
        std::optional<Report> OnCast(int a_id, std::uint64_t a_ticket, Cast a_cast)
        {
            const std::scoped_lock lock(_lock);
            const auto it = _threads.find(a_id);
            // OStim has no thread without actors, so an empty answer means it couldn't read the thread.
            if (it == _threads.end() || it->second.ticket != a_ticket || a_cast.empty()) {
                return std::nullopt;
            }
            it->second.cast = std::move(a_cast);
            Report report;
            report.isStart = TakeStart(it->second);
            return report;
        }

        // False for a thread that isn't running, such as the ones OStim closes after a game load.
        bool OnEnd(int a_id)
        {
            const std::scoped_lock lock(_lock);
            return _threads.erase(a_id) > 0;
        }

        // Forgets every thread, for a game load. OStim drops its threads on a load without ending them.
        void Clear()
        {
            const std::scoped_lock lock(_lock);
            _threads.clear();
        }

        // The cast of a running scene, or nothing if it isn't running or its cast isn't known yet.
        [[nodiscard]] std::optional<Cast> Find(int a_id) const
        {
            const std::scoped_lock lock(_lock);
            const auto it = _threads.find(a_id);
            if (it == _threads.end() || !it->second.playing || it->second.cast.empty()) {
                return std::nullopt;
            }
            return it->second.cast;
        }

        // In any running thread.
        [[nodiscard]] bool HasActor(std::uint32_t a_actor) const
        {
            const std::scoped_lock lock(_lock);
            return std::ranges::any_of(_threads, [&](const auto& a_entry) { return std::ranges::contains(a_entry.second.cast, a_actor); });
        }

    private:
        struct Thread
        {
            bool started{ false };    // OStim reported the thread's start
            bool playing{ false };    // a scene (OStim node) has started
            bool startSent{ false };  // Report::isStart was returned
            Cast cast;                // empty until known
            std::uint64_t ticket{ 0 };  // the cast request whose answer is still accepted
        };

        static bool TakeStart(Thread& a_thread)
        {
            if (a_thread.startSent || !a_thread.started || !a_thread.playing || a_thread.cast.empty()) {
                return false;
            }
            a_thread.startSent = true;
            return true;
        }

        // A known cast is kept until the new one arrives, so a scene change doesn't blank the cast.
        Report Update(Thread& a_thread, bool a_isNew, std::optional<Cast> a_cast)
        {
            Report report;
            report.isNew = a_isNew;
            a_thread.ticket = _nextTicket++;
            if (!a_cast) {
                // Without the cast, the start waits for this answer: a known cast may be out of date.
                report.ticket = a_thread.ticket;
                return report;
            }
            if (!a_cast->empty()) {
                a_thread.cast = std::move(*a_cast);
            }
            report.isStart = TakeStart(a_thread);
            return report;
        }

        mutable std::mutex _lock;
        std::map<int, Thread> _threads;
        std::uint64_t _nextTicket{ 1 };  // never reset, so an answer from before a Clear can't match
    };

    // ---------------------------------------------------------------------------------------------
    // Scenes across a cast change
    // ---------------------------------------------------------------------------------------------

    // Holds what's known about a scene while OStim restarts it with another cast, until a new thread starts that
    // shares an actor with it. The thread ID isn't used: it can change. Main thread only.
    template <class T>
    class RestartCarry
    {
    public:
        // OStim waits about half a second between the two threads (longer if a mod asks for it).
        static constexpr std::int64_t LifetimeMs = 5000;

        // Returns a key for Expire.
        std::uint64_t Add(Cast a_cast, T a_value)
        {
            _items.push_back({ _nextKey, std::move(a_cast), std::move(a_value) });
            return _nextKey++;
        }

        // Takes out the scene sharing the most actors with a_cast (the oldest on a tie), if one shares any.
        [[nodiscard]] std::optional<T> Take(std::span<const std::uint32_t> a_cast)
        {
            auto best = _items.end();
            std::ptrdiff_t bestShared = 0;
            for (auto it = _items.begin(); it != _items.end(); ++it) {
                const auto shared = std::ranges::count_if(it->cast, [&](std::uint32_t a_actor) { return std::ranges::contains(a_cast, a_actor); });
                if (shared > bestShared) {
                    best = it;
                    bestShared = shared;
                }
            }
            return Remove(best);
        }

        // Takes out a scene whose restart never came.
        [[nodiscard]] std::optional<T> Expire(std::uint64_t a_key)
        {
            return Remove(std::ranges::find(_items, a_key, &Item::key));
        }

        // Every scene still held.
        template <class F>
        void ForEach(F&& a_function)
        {
            for (auto& item : _items) {
                a_function(item.value);
            }
        }

        void Clear() { _items.clear(); }
        [[nodiscard]] bool Empty() const { return _items.empty(); }

    private:
        struct Item
        {
            std::uint64_t key;
            Cast cast;
            T value;
        };

        std::optional<T> Remove(std::vector<Item>::iterator a_it)
        {
            if (a_it == _items.end()) {
                return std::nullopt;
            }
            std::optional<T> value(std::move(a_it->value));
            _items.erase(a_it);
            return value;
        }

        std::vector<Item> _items;
        std::uint64_t _nextKey{ 1 };  // never reset, so an old timer can't match
    };

    // ---------------------------------------------------------------------------------------------
    // Keys
    // ---------------------------------------------------------------------------------------------

    // Keybinds are DirectInput scan codes.
    inline constexpr std::uint32_t UnboundKey = 0;
    inline constexpr std::uint32_t EscapeKey = 1;
    inline constexpr std::uint32_t MaxKeyboardKey = 255;

    // A DirectInput scan code as a readable label.
    [[nodiscard]] inline std::string KeyName(std::uint32_t a_key)
    {
        struct Entry
        {
            std::uint32_t key;
            std::string_view name;
        };
        static constexpr Entry names[]{
            { 0x01, "Esc" }, { 0x02, "1" }, { 0x03, "2" }, { 0x04, "3" }, { 0x05, "4" }, { 0x06, "5" }, { 0x07, "6" }, { 0x08, "7" },
            { 0x09, "8" }, { 0x0A, "9" }, { 0x0B, "0" }, { 0x0C, "-" }, { 0x0D, "=" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" },
            { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" }, { 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" }, { 0x16, "U" }, { 0x17, "I" },
            { 0x18, "O" }, { 0x19, "P" }, { 0x1A, "[" }, { 0x1B, "]" }, { 0x1C, "Enter" }, { 0x1D, "Left Ctrl" },
            { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" }, { 0x22, "G" }, { 0x23, "H" }, { 0x24, "J" }, { 0x25, "K" },
            { 0x26, "L" }, { 0x27, ";" }, { 0x28, "'" }, { 0x29, "`" }, { 0x2A, "Left Shift" }, { 0x2B, "\\" },
            { 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" }, { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" }, { 0x33, "," },
            { 0x34, "." }, { 0x35, "/" }, { 0x36, "Right Shift" }, { 0x37, "Num *" }, { 0x38, "Left Alt" }, { 0x39, "Space" },
            { 0x3A, "Caps Lock" }, { 0x3B, "F1" }, { 0x3C, "F2" }, { 0x3D, "F3" }, { 0x3E, "F4" }, { 0x3F, "F5" }, { 0x40, "F6" },
            { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" }, { 0x44, "F10" }, { 0x45, "Num Lock" }, { 0x46, "Scroll Lock" },
            { 0x47, "Num 7" }, { 0x48, "Num 8" }, { 0x49, "Num 9" }, { 0x4A, "Num -" }, { 0x4B, "Num 4" }, { 0x4C, "Num 5" },
            { 0x4D, "Num 6" }, { 0x4E, "Num +" }, { 0x4F, "Num 1" }, { 0x50, "Num 2" }, { 0x51, "Num 3" }, { 0x52, "Num 0" },
            { 0x53, "Num ." }, { 0x56, "<>" }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x9C, "Num Enter" }, { 0x9D, "Right Ctrl" },
            { 0xB5, "Num /" }, { 0xB7, "Print Screen" }, { 0xB8, "Right Alt" }, { 0xC5, "Pause" }, { 0xC7, "Home" }, { 0xC8, "Up" },
            { 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" }, { 0xCF, "End" }, { 0xD0, "Down" }, { 0xD1, "Page Down" },
            { 0xD2, "Insert" }, { 0xD3, "Delete" },
        };
        if (a_key == UnboundKey) {
            return "None";
        }
        const auto it = std::ranges::find(names, a_key, &Entry::key);
        return it != std::ranges::end(names) ? std::string(it->name) : std::format("Key {}", a_key);
    }
}
