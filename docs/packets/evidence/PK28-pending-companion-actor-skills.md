# Pending companion actor skills

With the C++ controller introduced by `a40a4c01`, the pending actor input queues `SKILL_OBJECT_CMD` on the owned companion. An eligible Shift click uses the reserved command queue. The command carries the selected level and actor GID independently of the player's pending cursor state. If the companion actor is unavailable, the click is still consumed.

`PendingCompanionActorSkillReplay` verifies an immediate mercenary command and a reserved homunculus command through the production controller, each producing one 10-byte `0438` request. It also checks the no-actor and ordinary player paths. The selected rAthena packet registration is `clif_packetdb.hpp:1146-1152`. [Ground command evidence](PK28-companion-ground-targets.md)

Selected rAthena `db/pre-re/skill_db.yml` defines 8238, 8239 and 8240 as support skills, and `db/mercenary_db.yml` assigns them to mercenaries. The replay feeds all three skills through `029D`, arms the skill from its learned row, and checks the owner GID in `0438` from the C++ controller. ID 8241 has no target type in the selected skill DB and is filtered from the list. The source-level settings range and contract retirement use the same usable mercenary ID bound.

The replay also holds each support command while the mercenary is casting. The runtime reports the busy animation separately from invalid requests and accepted sends. The next standing tick sends the retained command. The brain clears the pending skill when its target dies or leaves sight.

The selected `Ref/GameMode.cpp` actor pick handlers intercept homunculus skill IDs 8000 through 8016 when the homunculus is alive, and mercenary skill IDs 8200 through 8237 when the mercenary is alive and the actor attack gate permits the branch. They send AI command 7 only when the companion actor and Lua VM are available. The branch consumes the click even when either is unavailable. See object pick around 6277 and 6370, monster pick around 14368 and 14458, and PC pick around 15153 and 15249. The selected executable uses the inactive VM described in the companion identity evidence.

The previous port let these ordinary actor targets reach `BeginSkillChase` and player messages 41 and 90. The source interception now runs before that player route. Monster Alt target writes follow the source family ordering. A pending homunculus skill stops before the mercenary target branch. PC pending skill targeting keeps its separate modifier behavior.

The reference mercenary command 8 path around `Ref/GameMode.cpp:5596` uses the generic ground-skill path at `:5619` when AI dispatch is unavailable. The current native ground-skill route keeps the cast in the companion family. [Native controller evidence](PK28-PK29-native-companion-ai.md)

Replay uses the production actor skill handler with no companion AI actor and a recording player. It checks homunculus and mercenary skill consumption, homunculus family precedence on Alt, PC targets, no player commands or outgoing socket bytes for the intercepted cases, and retention of ordinary player skill commands. All 164 application checks and 473 standalone checks passed. The player skill tree and OldRO executable matched baseline. Map-type ally gates and live input verification remain open.

## Mercenary support targeting

The selected pre-renewal skill database defines `ML_DEVOTION` (`8221`) as a support skill (`db/pre-re/skill_db.yml:32548–32567`). Its result handler accepts a player target whose mercenary is the caster and applies the server's level, class and status checks (`src/map/skills/mercenary/mercenary_sacrifice.cpp:15–43`). Nathan learns the skill (`db/mercenary_db.yml:873–900`). The Kyrie Eleison, Blessing and Increase Agility handlers apply their effect to the selected actor. The battle target code recognizes homunculus and mercenary actors (`src/map/battle.cpp:8282–8288,8391–8400`). The reference siblings do not establish how the original client picked companion recipients for these later support IDs.

The click and hover paths now recognize those support recipients. Shift reserves the same valid target. Replay learns the skills through `029D`, sends Blessing to a homunculus and Increase Agility to the casting mercenary, and verifies that reserved Sacrifice on the owner sends `0438` while another player is refused locally. Live checks confirmed the cursor and click results, devotion link, and stat updates. The default server rejected Blessing on a homunculus from a mercenary; enabling support from non-owners in the isolated server allowed it. [Live support evidence](PK48.04-world-entry-and-companion-candidate.md#live-mercenary-support-recipients)

Verification from `079b71c5` used `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 6`. The rebuilt executable had UTC timestamp `2026-11-21 14:58:42` and SHA-256 `5f9e5e3269788a91e7198d8d8b4b335291cbaefcb80d561773c89e958cf25030`. Full packet replay, skill-choice lifecycle, chat submission and world-entry handoff passed in CTest (4/4, 17.10 seconds). The packet plan validator passed.

## Offensive mercenary skill targeting

The selected client starts its offensive monster gate with the inverse of Shift and applies the map and NoShift overrides (`HighPriest.exe.c:336979–337018`). The PC gate starts with Shift and applies its own map overrides (`336510–336549`). Both mercenary skill branches require the actor gate before writing command 7 to the immediate AI mailbox (`336739–336764,337170–337193`). The separate Alt+Shift basic attack uses the reserved mailbox. The native client retains its reservation behavior for eligible Shift skill clicks.

The mercenary actor-skill cursor now consults the same target predicate as the click and reads Shift through the platform-aware input helper. Replay verifies that Shift alone cannot reserve an offensive skill on an ordinary monster, that a siege ally is rejected, and that enabling NoShift permits the reserved cast. Live cursor and input checks remain open.

Verification from `1cceda7c` used `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 6`. The rebuilt executable had UTC timestamp `2026-11-21 15:02:45` and SHA-256 `6579d27c9f6eb50aab2f3a81751c72383f8b2ca44732028e73a7755399add472`. Full packet replay, skill-choice lifecycle, chat submission and world-entry handoff passed in CTest (4/4, 17.08 seconds). The packet plan validator passed.
