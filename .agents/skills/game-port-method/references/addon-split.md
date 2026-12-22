# One add-on or two

Every game here is one add-on: the HDR part, DLSS and the rays on Graphics 1 of 2, the higher graphics settings on Graphics 2 of 2. This page is for a game that would split again.

## What two cost

- **Not two draw dispatches.** `utils/command_action.hpp` keeps one registry a process (`cross_addon::Shared<SharedData>`), and one module registers ReShade's draw events for all. A draw walks one list with both add-ons' callbacks in registration order, so a `.bypass` in one skips the other's post callbacks.
- **Each add-on's own event handlers**: events registered directly with ReShade run once per add-on.
- **Two pages, two key sets, two places a player looks.** Settings cross through `ReShade.ini` or `cross_addon` blocks of atomics; a value written after the other read it arrives a frame later (a setting lag, not a picture delay).
- **The fast draw dispatch** runs only while every module on `command_action` opted in ([helper-bridge.md](helper-bridge.md)); one older partner build turns it off.
- Only one of the two may use `mods::swapchain`.

## What one costs

- The HDR-only snapshot still has to work ([hdr-only-snapshot.md](hdr-only-snapshot.md)): the DLSS, frame generation and ray tracing parts stay dead and quiet without the helper and NVIDIA's DLLs, and upstream builds it alone.
- A merge keeps every key's name and copies the old section's values once into the presets, or players lose their settings.

## Measure before deciding

In the game's fixed scene ([measurement.md](measurement.md)): both add-ons, the HDR one alone, the other alone, then both with the fast dispatch opted in. A frame trace replayed through the dispatch gives ns a command (`tools/tw/draw_redesign`), a CPU profile the time in each add-on's handlers, PresentMon the frame. The maintainer gets: ms a frame the split costs, what opting in saves, what a merge changes for players.
