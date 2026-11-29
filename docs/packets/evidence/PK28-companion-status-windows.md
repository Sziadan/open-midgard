# Companion status windows

The installed Basic Skin check matched archive pixels in all five homunculus status buttons and all three mercenary status buttons in both renderers. [Installed Basic Skin comparison](PK48.04-world-entry-and-companion-candidate.md#installed-basic-skin-companion-windows)

The isolated Windows desktop run verified Alt+R and Ctrl+R through OS input. Ctrl+R opens and closes the mercenary window independently of the Homunculus window. The mouse opens and confirms Feed, and the selected server applies the food debit. [Desktop input evidence](PK48.04-world-entry-and-companion-candidate.md#windows-desktop-companion-input)

The selected `Ref/UIWindowMgr.cpp` R key branch at line 4190 toggles the homunculus status with Alt and the mercenary status with Ctrl. It requires the basic info window and the corresponding alive flag. MakeWindow selectors 113 and 132 require a known job. The port uses the selected -1 initial job sentinel.

The 280 by 180 windows share a display model built from the corresponding session snapshot. The native and Qt views show both combat stat sets, HP and SP, plus homunculus experience, hunger, intimacy, and accessory or mercenary expiry, faith, calls, and kills. Layout and field anchors are `UIHomunInfoWnd::OnCreate` and `OnDraw` at `Ref/UIFrameWnd.cpp:8310` and `:8772`, and `UIMerInfoWnd::OnCreate` and `OnDraw` at `:9917` and `:10166`. This checkpoint uses basic framing and English captions. Source skin art, the accessory icon, persisted position, localization, and companion action controls remain open.

The replay checks unknown-job gating, separate windows, snapshot display, ordinary actor removal, homunculus death, skill 244 source scoping, and explicit close. All 164 application checks and 473 standalone checks passed. The skill tree window source and assets and the installed OldRO executable matched baseline. Live gameplay verification remains open.

## Live Homunculus hunger warnings

The selected rAthena hunger timer sends `0230` state 2 when hunger decreases. The client had updated the hunger bar for that packet while running the threshold warning logic only for full `022E` snapshots. Both paths now share the threshold and duplicate suppression logic. The existing GID gate continues to ignore a delta for an outgoing Homunculus.

The isolated `20080910` run seeded Lif at hunger 11 and shortened the hunger timers in the fixture server copy. The native chat queue recorded one red warning at each server-driven threshold of 10, 5, and 1. The client returned to the character roster. The packet replay checks the active and outgoing GIDs, repeats a delta to check duplicate suppression, and retains the full snapshot cases.

The run used `RO_WORLD_FIXTURE_HUNGER_DELTAS=1` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `6661541f4b5e2ef9291fdfe96aa2d9bc1474377db76dded2eea13b98bb83cc15`.
