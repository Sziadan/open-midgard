# Homunculus skill upgrades

## Selected sender and request verification

An isolated MinGW probe compiled the selected `0235` and `0239` declarations, `clif_homskillinfoblock`, `clif_homskillup`, and `hom_skillup`. It verified the exact update bytes, the four-byte empty list and 37-byte populated rows, targeting override for a combo skill, and the update/property/list order. The homunculus property function was stubbed to capture updated points at its position in that sequence. Granted skill upgrades were silent, as expected from the permanent-skill check.

The client now tracks the homunculus request by skill ID. A wrong-family update leaves the pending upgrade and all skill rows untouched. A matching `0239` updates the row, and the following `022E` releases the request after its authoritative points arrive. Map and homunculus teardown clear the request. The selected server has silent rejection branches, with no explicit result for the client to correlate in those cases.

The production replay checks the companion window click, packet capture, family isolation, duplicate suppression across separately delivered result and points, and full-list replacement. The isolated selected peer verified the native companion upgrade control for Healing Hands, including the client and database level and point updates. Acceptance in the installed client remains open. [Live skill upgrade](PK48.04-world-entry-and-companion-candidate.md#live-homunculus-skill-upgrade)

The MinGW Qt build ran with deployment disabled. All 11 selected CTests passed, including the aggregate skill-up and companion-window replays. The packet plan validator passed.

## Earlier implementation and evidence

`Ref/UIItemWnd.cpp:16741` shows the per-row upgrade control when its family has skill points and the row is valid and upgradable. The callback at `:6305` sends mode message 74. `Ref/GameMode2.cpp:4745` checks the shared request flag and sends opcode 274 (hex `0112`) with the 16-bit skill ID. The companion list uses the original upgrade position and normal and pressed assets, reads homunculus points from the session snapshot, and reuses the existing skill-up sender. The server owns the resulting skill level and point balance. The companion control checks the shared pending flag before sending and verifies that the same row is still eligible at mouse release.

The selected rAthena server registers `0112` at `src/map/clif_packetdb.hpp:110` and routes homunculus skill IDs to `hom_skillup` through `src/map/pc.cpp:9143`. Successful `hom_skillup` in `src/map/homunculus.cpp:448` calls the `0239` update, `clif_hominfo`, and the `0235` list in that order. In the selected executable, `Ref/GameModePacket.cpp:25860` clears the shared request flag on `0239`, and the homunculus branch updates its row.

The current local rAthena source selects MAIN 20080910. Both `clif_hominfo` in `src/map/clif.cpp:1826` and the legacy property struct in `src/map/packets_struct.hpp:2855` now accept MAIN 20050530 and later. The current source therefore emits the 71-byte `022E` snapshot with skill points after a successful upgrade. This source check supersedes the earlier suppression finding. The clean isolated Release build verified the live upgrade. The client received the property update, the level changed from 1 to 2, and SQL confirmed the consumed skill point. Deployed verification remains open. [Clean build and live receipt](PK49.01-isolated-server-patch-set.json)

Replay clicks the upgrade control through window-manager input, captures the exact `0112` request, checks family and point gating, release outside, the pending request guard, and update-driven flag and row changes. It feeds the supported `022E` property and a refreshed list to verify point updates when the packet is available. All 164 application checks and 473 standalone checks passed. The player skill tree files and installed OldRO executable matched baseline. Live gameplay remains unverified.

The selected source copy's two guard changes are preserved as a patch against the pinned PK01.02 files. The isolated server patch record verifies both baseline hashes and the resulting source files. [Legacy property packet patch](PK28-rathena-legacy-homunculus-property.patch) [Isolated server patch record](PK49.01-isolated-server-patch-set.json)

## Recovery after a silent rejection

The selected server’s `hom_skillup` returns without a reply when the skill fails validation. The client now lets an unanswered request expire after five seconds. A subsequent click can send a new request. Rank and remaining points still come from the server, and a matching `0239` keeps the request pending until the `022E` points snapshot. The replay checks suppression before expiry, an explicit retry with the same skill after expiry, and continued suppression after the rank update until the points arrive.

In the isolated `20080910` run, the fixture sent Lif a request for Filir's Fleeting Move and received no upgrade response. An immediate valid request was blocked while the first was pending. After the guard expired, a click in the existing companion skill list raised Lif's Healing Hands from rank 1 to 2. The database confirmed the new rank and one consumed point, and the client returned to the roster.

The fixture used `RO_WORLD_FIXTURE_HOM_SKILL_UP=1` and `RO_WORLD_FIXTURE_HOM_SKILL_RETRY=1` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `b368bc276062cb9e11a1289795694a7fdcbae1956590a6260347e562cc27bfe2`.
