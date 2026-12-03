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

The mercenary actor-skill cursor now consults the same target predicate as the click and reads Shift through the platform-aware input helper. Replay verifies that Shift alone cannot reserve an offensive skill on an ordinary monster, that a siege ally is rejected, and that enabling NoShift permits the reserved cast. The live Windows fixture exercised those cursor and click paths. The selected legacy guardian spawn lacks a numeric guild ID, so targeting uses the full name reply when it reports the owner’s guild. Linux Qt event replay verified the Shift and NoShift actor gate. Physical modifier input remains open. [Linux Qt evidence](PK48.04-world-entry-and-companion-candidate.md#linux-qt-companion-modifier-dispatch) [Live siege evidence](PK48.04-world-entry-and-companion-candidate.md#live-mercenary-offensive-siege-targeting)

Verification from `1cceda7c` used `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 6`. The rebuilt executable had UTC timestamp `2026-11-21 15:02:45` and SHA-256 `6579d27c9f6eb50aab2f3a81751c72383f8b2ca44732028e73a7755399add472`. Full packet replay, skill-choice lifecycle, chat submission and world-entry handoff passed in CTest (4/4, 17.08 seconds). The packet plan validator passed.

### Offensive mercenary skills on siege players

The selected executable's PC actor path seeds offensive eligibility from Shift. It allows a non-guildmate on a siege map and applies NoShift before writing mercenary command 7. The source checks same-guild identity before the siege override (`HighPriest.exe.c:336510–336555,336739–336764`). The client had a second, unconditional siege override after that shared check, so an ordinary click offered and queued an offensive skill against a guildmate. The reference uses an additional siege override for basic Alt attacks in the same handler (`HighPriest.exe.c:336675-336682`).

The mercenary cursor and click share the corrected gate. Replay checks a same-guild siege PC with NoShift off, verifies Shift still reserves the command, verifies NoShift still permits the ordinary click, and confirms an opposing guild's PC accepts the ordinary click. The existing guardian and ordinary monster cases continue to run.

The original mercenary PC emission branch covers 8200 through 8237. The selected server's Kyrie Eleison, Blessing and Increase Agility fall outside that range. Their support recipient behavior follows the selected server contract and existing reserved-cast evidence. Devotion's owner-only rule also remains in force. The live siege PC check below covers the corrected offensive gate.

#### Live siege player targets

The isolated selected `20080910` server loaded the owner and two other player characters in `prtg_cas01`. One target shared the owner's guild, and the other belonged to a rival guild. The client checked nine Double Strafe cursor and click cases with the test fixture supplying cursor coordinates and Shift. The game handled `/noshift` through its chat command.

An ordinary click on the guildmate with NoShift off showed the forbidden cursor and sent no `0438`. Shift or NoShift enabled the cursor and sent the request, but none of the three guildmate requests produced damage. All five opponent clicks sent one rank-2 request each. The first produced a cast announcement with no damage result. The later four, including an ordinary click after turning NoShift off again, produced server damage of 181, 177, 172, and 183. The client returned to the three-character roster.

The local run used `RO_WORLD_FIXTURE_MERC_SIEGE=pc` with `probe.py --map --companions --standalone-exe`. The isolated server used a fixed 100% hit rate. Setting the global spawn-invincibility value to zero left the castle's configured entry protection in effect. Fixture SHA-256 `F94A6AE8F10597033DE1721AD1EFF8E57D0FC636FA97B4A60C2C2FAC7A25354A`. Map-server SHA-256 `DACAF5B4B2361A508F596B64F26595DB8973C3BBB3D5255DDA45D515F2E25232`.

#### Castle entry protection

A diagnostic build of the selected map server traced the first opponent request through the normal cast announcement and into the cast-end target check. `battle_check_target` rejected it while the rival had an active invincibility timer. The same target then passed with no timer. The guildmate failed the same target check after their timer expired.

The selected `npc/pre-re/mapflag/invincible_time.txt:27` assigns `prtg_cas01` 10 seconds of entry protection. `pc_setinvincibletimer` uses a positive map-specific time before the global setting (`src/map/pc.cpp:834-846`). This explains the initial announcement without damage. The original map-server binary and source were restored after the diagnostic run.

The rerun used the original map server and left the castle's entry protection enabled. The fixture waited 11 seconds after siege setup before targeting either player. All five rival clicks dealt damage (130, 206, 151, 205, and 202), including the first unmodified cast. The unmodified guildmate click still produced no request, and the three guildmate requests sent through modifier overrides produced no damage. The client returned to the character roster. Fixture SHA-256 `1DBDF6ED2779765BDE1BEFCFB12A532CF1DE2119B5053497FB83C47C1E051F9D`.

## Right-click cancellation

A right-click that cancels an armed targeting cursor or a queued skill approach now consumes the whole gesture. Its button release uses the existing consumed-gesture path and clears the camera double-click timer. The focused replay exercises an armed mercenary skill, cancellation during a skill approach, and the next ordinary right-click. It also checks that the cancellation emits no network traffic.

Run `packet_stream_replay_checks.exe --companion-actor-skill-only` from the deployment-disabled build with the Qt and MinGW runtime directories on PATH.
