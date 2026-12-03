# OSimple Light — source

An SKSE plugin that adds one soft light to an OStim Standalone scene that starts somewhere dark, so you can see the actors. The light stays for the whole scene and is removed when it ends; a key can also add or remove it by hand. It's the OStim version of SexLab Simple Light.

This repository holds only the source code. **To use the mod, download the release from [LoversLab](https://www.loverslab.com/files/file/53332-osimple-light/)**, not from here. The release has the DLL and the INI with all settings and their defaults.

## Source layout

| Path | What it does |
|---|---|
| `main.cpp` | Plugin entry point: logging, config load, hook install and SKSE message handling |
| `PCH.h` | Precompiled header: CommonLibSSE-NG, spdlog and standard library includes |
| `Core.h` | Game-independent logic (color parsing, placement math, key names), kept free of CommonLib for testing |
| `Config.*` | Setting definitions, INI reading and writing, thread-safe access to current settings |
| `Menu.*` | SKSE Menu Framework settings page, including the preview marker |
| `Input.*` | Toggle-light key handling and key capture for the settings page |
| `Hooks.*` | Per-frame hook in Main::Update, used only by the preview light |
| `LightLevel.*` | Reads an actor's light level through the engine's GetLightLevel condition function |
| `PointLight.*` | Creates and removes in-memory NiPointLights in the world scene graph |
| `SceneLights.*` | Decides when a scene gets a light, places it and removes it on scene end, cell change or game load |
| `Preview.*` | The settings page's preview light, placed from the player |
| `OStim/` | Reads OStim Standalone scenes from its native thread interface, or from its mod events on versions the interface doesn't match |

## Building

This repo doesn't include build files. Set up your own SKSE plugin project (for example from a CommonLibSSE-NG template), add the files in `src`, and use `PCH.h` as the precompiled header.

Dependencies:

- [CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG)
- [SimpleIni](https://github.com/brofield/simpleini)
- [spdlog](https://github.com/gabime/spdlog)
- `SKSEMenuFramework.h` from [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352)

All except the menu framework and OStim headers are available through vcpkg. Build for x64 with MSVC and C++23. The result is a single DLL that works on SE 1.5.97 and every AE runtime through the Address Library.

## Credits

- CommonLibSSE-NG, by the CommonLib contributors
- SKSE Menu Framework, by Thiago099
- OStim Standalone, by VersuchDrei and contributors, for its thread interface and events

## License

Public domain under [the Unlicense](LICENSE). Do whatever you want with the code; no credit needed.
