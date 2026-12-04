# Native homunculus and mercenary AI

## Explicit Follow after automatic movement

The native controller shares a retry interval between automatic follow and an active Follow order. A fresh explicit Follow starts with its own immediate `0234`. This lets the selected server stop a companion's attack even when the companion has already reached its owner and the last automatic follow request is still recent. Recurring movement requests stay paced after that first send. If the owner is absent when the user gives the order, the first request waits for the owner's return.

The production packet replay issues automatic follow, places the mercenary next to its owner, and starts a close-range attack with `0233`. It then invokes Follow before the automatic interval expires. The fixture requires a six-byte `0234` immediately and no repeat on the next tick. The preceding cases still check pacing while forced Follow is active and after toggling back to automatic behavior.

For Windows acceptance, let automatic follow bring the companion back within three cells, start an attack on a nearby target, and invoke Follow from the companion menu while the attack is still active. Record the first `0234` and confirm that the selected server clears the companion's attack target. Repeat for both companion types with their native Alt-click bindings on the staged build.

### Selected service cancellation near the owner

Two loopback runs used the three `20080910` service binaries whose hashes are pinned by PK49.01. The owner was at `(128,140)` in Izlude and each companion attacked from `(128,138)`. The wire fixture sent `0233` with action `1` to establish a continuous server-side attack against a stationary target. It confirmed an assigned target and a `02E1` damage notification bearing the companion's source ID before sending the six-byte `0234`.

The server cleared both companions' target IDs. Each stayed at target zero for at least two seconds and emitted no new `02E1` with that companion and target. A hit announced before cancellation could still apply afterwards, so the check used the target ID and new damage notifications alongside HP samples. The production replay above covers the client's separate `0233` action `0` and immediate Follow send. The staged Windows Alt-click sequence still needs live observation.

The local fixture is `build-pk49-current/verify-release-follow-near-owner-wire.py` with SHA-256 `e3375f3683a93b5ee05b218cbe133d993f6f485b9b0b7a2953d2f204ec0e154b`. The first run's log is `build-pk49-current/companion-follow-near-owner-wire.log` with SHA-256 `f6fc11853001c8c9f610414069f0fa20231f8cb1951e591a4f92ec6a58e2ae38`.

## Defense priority with competing threats

The retained homunculus and mercenary AI scripts look for an attacker targeting the owner before looking for an attacker targeting the companion (`Ref/dhxj/AI/AI.lua:245–270` and `Ref/dhxj/AI/AI_M.lua:245–270`). The C++ controller follows that order.

The production packet replay seeds two living monsters. One targets the owner and the closer one targets the companion. A fresh native controller for Lif and another for the mercenary each sent the eleven-byte `0233` attack request for the owner's attacker. With the owner's threat removed, fresh controllers for both families sent `0233` for the remaining attacker. This verifies C++ target selection and the resulting wire target from seeded actor state.

The deployment-disabled Windows `packet_stream_replay_checks` build passed the complete production packet replay in 22.52 seconds with the matching MinGW and Qt runtimes on `PATH`.

### Live defense priority

Two separate runs on the isolated `20080910` server used Lif and the mercenary in turn. Both companions initially stayed in Follow while the server fixture sent one Poring after the player and a second after the selected companion. The fixture waited for the player's three-second map-entry protection to expire before starting combat. The client received `02E1` for both attackers and learned both targets from those packets. The player's attacker was two cells from the companion. The companion's attacker was on its cell.

Toggling Follow off for the selected companion produced an eleven-byte `0233` targeting the player's attacker first. The server confirmed that target in `02E1`. Removing the player's attacker through the isolated server fixture left the companion's attacker in place. The controller then sent `0233` for that attacker and received a matching `02E1`. The other companion remained in Follow with no attack request. Both clients exited cleanly.

The runs used `RO_WORLD_FIXTURE_DEFENSE_PRIORITY=hom` and `mer` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `6BBED427278E1C24C65942BA764067B1E4C8EC9EF526DF9C11A00FAEF64F52DA`. Selected map-server SHA-256 `DACAF5B4B2361A508F596B64F26595DB8973C3BBB3D5255DDA45D515F2E25232`. Deployed verification remains open.

## Reserved orders during retirement and replacement

The production lifecycle replay reserves a skill for one companion and a move for the other. Homunculus rest `022E`, mercenary contract-end notice `0291`, and each family's changed-GID identity packet clear that companion's reserved skill and armed cursor. The other companion keeps its move and the player keeps an unrelated actor-target skill chase. Restoring the original identity does not restore the retired cast.

The inspected selected server spawn and revival paths send `0230` state 0 before the homunculus `022E` snapshots. Rest and deletion update the current identity. The changed-GID homunculus case exercises receiver cleanup for replacement.

Commit `a40a4c01` introduced the C++ companion controller. `TickOwnedCompanionActor` activates the controller for the matching owned actor GID while its session status is alive. `CompanionAiBrain.cpp` manages command order, movement, and target selection. `CompanionAiRuntime.cpp` reads actor state and sends the selected map-server requests.

The selected rAthena `src/map/clif.cpp` routes `0233` through `clif_parse_HomAttack`. It resolves the actor as the sender's active homunculus or mercenary before passing the target GID to `unit_attack`. The client now excludes dead, hidden, and owned actors from basic attack selection and uses the chase sight limit during automatic scans. Skill targeting still allows support skills to select the owner. `PendingCompanionActorSkillReplay` checks the 11-byte attack request for an aggressive homunculus and for mercenary owner defense with a closer corpse present.

The selected rAthena `clif_parse_HomMoveTo` handles `0232` by checking companion ownership and calling `unit_walktoxy`. Invalid and same-cell requests return silently. The movement path can fail without a dedicated result packet, so a successful client socket write alone cannot confirm movement.

The native controller uses observed cell progress for actor and ground skill approaches. It allows the larger of one second or three walk-cell durations for progress, retries once after a stall, and releases the pending cast after another stalled interval. A local send failure releases it immediately. Replay uses an explicit tick time and a slower companion to verify that partial movement defers the retry, the reserved ground cast can proceed after the stall, and the actor approach stops emitting packets. Existing replay still covers reaching cast range and waiting through a busy animation.

Companion actor death clears the controller and both immediate and reserved mailboxes. The selected server's `clif_hominfo` sets `022E` bit 1 for rest and bit 2 for positive homunculus HP. `hom_vaporize` and `hom_delete` send that owner snapshot before an ordinary visibility removal. The client clears old orders on these snapshots and local vaporize feedback, and it refuses new orders while the companion is inactive. Confirmed dismissal cleans up after a successful local send. A new owner identity retires the old controller. Same-GID mercenary refresh keeps it, and ordinary visibility removal keeps the session identity.

Replay covers both homunculus mailboxes at death, an internal reserved order across vaporize and reactivation, the deletion snapshot, failed dismissal send, mercenary replacement and same-GID refresh, and both mailboxes at production same-map warp. Fresh follow input after reactivation produces the selected `0234` request.

Ordinary manual movement uses the same observed-progress deadline as casts. It tracks the final destination across waypoints, so a failed segment releases the move without leaving an internal waypoint ahead of user-reserved orders. The selected `clif_parse_HomMoveToMaster` accepts the six-byte `0234` only for an owned mercenary or active homunculus and requests walking near its owner without a dedicated acknowledgement. Automatic and manual follow share a speed-scaled send interval and wait for an available owner. Replay drives both stall clocks and verifies the nine-byte move and six-byte follow frames, queue release, unavailable owner, and automatic follow after toggling.

Basic attack chase now uses the same movement deadline. `clif_parse_HomMoveTo` delegates to `unit_walktoxy`, which can reject an unreachable or overlong path without a move reply. The controller retries once without observed progress, then goes idle and excludes that target from automatic acquisition for one movement interval. Explicit attack commands can still select it. Replay drives a mercenary defending its owner when the target moves out of range, observes both `0232` frames, checks the pause in automatic reacquisition, runs a reserved move, and verifies pursuit can resume afterward. The selected local source is an unpacked tree. The inspected `clif.cpp` and `unit.cpp` SHA-256 hashes are `76c1c4202040daab90f2e441ffad05d9b9ce612d2a16edba55d2926c83ccbb6e` and `e042d781fbceeb21b802a5ec44ae2cab234b673bd415a0488fa8853d8497af29`.

The main replay, corpse lifecycle, and world-entry handoff checks passed. The standalone run passed 472 of 473, including `msg_effect_state_lifecycle_checks` with the Qt MinGW runtime on `PATH`. The equipment layout source assertion in `falcon_equip_parity_check` also fails against the unchanged equipment sources at this checkpoint. Route it through the equipment slice.

The selected server `clif_bl_type` supplies object types for actor spawns, including event NPC `6`, pet `7`, homunculus `8`, mercenary `9`, and elemental `0A`. `DecodeActorIdleOrSpawnPacket` and its movement counterpart retain those types. `Ref/dhxj/MercLuaFunc.h:l_IsMonster` also distinguishes the marked pet and mercenary from monsters with the same sprite job. Native monster acquisition now excludes those server actor types and PCs before classifying the sprite job. Replay places an NPC, pet, another mercenary, and an elemental with monster jobs closer than a living monster and expects the homunculus to attack the monster.

`Ref/dhxj/AI/Const.lua:132` and the two `AI*.lua` dispatchers define `ATTACK_AREA_CMD`, `PATROL_CMD`, and `HOLD_CMD`. The `SetMsg2AI` and `SetResMsg2AI` call sites in `Ref/dhxj/GameMode.cpp` and `GameMode2.cpp` issue move, attack-object, skill, and follow orders. The Lua bridge in `MercLuaFunc.h` reads the mailboxes. The checked reference source contains no input producer for IDs 4–6. Keep these handlers out of the live input checklist unless a source binding is found.

When the controller abandons a basic attack because the target is unavailable or pursuit has stalled, it clears the matching family’s attack selection. Leaving that selection set caused the next Alt-click on the same target to send a stop order. The production replay starts a manual mercenary attack, lets pursuit stall, checks selection cleanup and reserved movement, then verifies that Alt-click issues a fresh attack. The production replay, corpse lifecycle, world-entry handoff, and skill-choice lifecycle checks passed against the fresh MinGW build.

Basic attack pacing uses the controller tick clock. Repeated requests for the same target respect the status-derived interval. Changing targets or successfully sending zero-target `0233` lets the controller start the next attack immediately. The production replay checks stop and immediate restart for both families while the old attack interval is still active, then checks that a repeated tick sends no extra request. The selected server's `unit_attack` resolves zero as a missing target and calls `unit_unattackable`. This establishes the attack reset. The original Lua stop also requests a move to the current cell while moving. Observe server movement separately during live stop tests.

The stop path has two distinct effects in the selected source. `clif_parse_HomAttack` discards `unit_attack`'s returned stop-walking flags, and `unit_unattackable` clears the attack target and chase target without canceling the walk timer. `clif_parse_HomMoveTo` ignores a destination equal to the server's current cell. A move to the client-rendered current cell can instead become a new destination if the server has already advanced. The production replay cancels manual pursuit for both families after the actor enters its move animation. The live selected-server run also verified one zero-target `0233` per family and no subsequent pursuit retry or targeted attack. Both units completed their accepted walk, then resumed ordinary idle follow. [Live pursuit cancellation](PK48.04-world-entry-and-companion-candidate.md#live-companion-pursuit-cancellation)

On the selected server, repeating each target click after attacks landed sent a zero-target `0233`. Both passive targets stopped losing HP after the settling interval. Fresh clicks on the same targets resumed damage. The fixture drove the shared native actor-click path. [Live combat cancellation](PK48.04-world-entry-and-companion-candidate.md#live-companion-cancellation-after-attacks-land)

The live Follow test also covered active defense. Both controllers acquired the hostile target when Follow was toggled off and reacquired it after a manual stop while it continued to attack the owner. The selected-server stalled pursuit test confirms each family retires its selection after one retry and accepts a fresh Alt-click on the same target after the path reopens. PK28.04 and PK29.04 stay in progress for the remaining desktop input cases. The installed Basic Skin comparison passed for both families. [Live defense evidence](PK48.04-world-entry-and-companion-candidate.md#live-forced-follow-from-combat) · [Live stalled pursuit evidence](PK48.04-world-entry-and-companion-candidate.md#live-fresh-click-after-stalled-pursuit)

The C++ controller used the target cell directly for basic pursuit and skill approaches. The sender applies the 24-cell Manhattan limit inherited from `Ref/dhxj/MercLuaFunc.h:l_Move`. A target 14 cells away on each axis is inside the controller's 20-cell sight radius, yet its destination exceeded the sender's limit. The controller now shares the manual movement waypoint calculation for these approaches and advances when the current waypoint is reached. Production replay verifies the first two `0232` frames for diagonal pursuit and for mercenary ground targeting, then verifies the picked cell in the final `007E` cast. Live tests reached both manual waypoints, including reserved movement after a rejected second segment. Open long basic chases and Arrow Shower also passed on the selected server. Blocked long chases and Arrow Shower retried the rejected first waypoint once and completed reserved movement. The C++ ground-skill controller also waits at the range edge while walking because the rendered cell can lead the server. The live rerun verified both blockage recovery and open casting. [Live long waypoints](PK48.04-world-entry-and-companion-candidate.md#live-long-companion-waypoints)

The selected `HighPriest.exe.c` checks opposite mouse states for homunculus and mercenary orders in `ProcessPcPick` (336579 and 336677), `ProcessMonsterPick` (337019 and 337108), `ProcessObjClick` (337913 and 338008), and `ProcessGroundPick` (340073 and 339850). The reset loop at 63951 starts its three button states at the address labeled `m_btnState[1]`. The input reader uses DirectInput indices 0 and 1 for left and right, respectively. That makes the next state, labeled `m_dblclkCnt[0]` in the decompilation, the right button. `Ref/dhxj/GameMode.cpp` names the corresponding checks `GetRBtn` for homunculus and `GetLBtn` for mercenary. Shift sets the reserved mailbox for move and attack. Ordinary ground clicks clear the family selected by that button.

The Win32 handlers now route Alt+right to the homunculus and Alt+left to the mercenary, with family-specific immediate and reserved commands in the native controller. The existing immediate attack and repeat-click cancellation remain the C++ behavior. Pending skills retain their own input path. Replay exercises independent selection and wire sends with both companions present, including an absent-family click and independent cancellation. The live stalled pursuit fixture verified rendered actor picking with simulated Alt state. A separate run supplied Windows desktop mouse events with both companions present and verified ordinary context-menu access, camera stability after the consumed homunculus click, both actor and ground routes, and mercenary attack reservation. That run supplied its modifier state. Separate selected-server runs checked each companion alone and confirmed that opposite-button clicks on monsters preserve the existing attack. Alt+left on empty ground falls through to the owner walk when the mercenary is absent. [Live Windows mouse routes](PK48.04-world-entry-and-companion-candidate.md#windows-mouse-routes-with-both-companions-active) · [Live single-companion routes](PK48.04-world-entry-and-companion-candidate.md#live-single-companion-mouse-routing) · [Live reserved ground moves](PK48.04-world-entry-and-companion-candidate.md#live-reserved-companion-ground-moves)

The MinGW build passed the full packet replay and the focused corpse, skill-choice, chat-notice and world-entry checks with deployment disabled. The standalone `msg_effect_state_lifecycle_checks` passed with the compiler and Qt runtime directories on the test process `PATH`.

The armed ground skill owns the left click before the manual companion ground handler can intercept Alt. Both actor and ground skill routes keep the skill in the owning family's controller, including when its actor disappears before the click. Replay checks family isolation, missing and dismissed companion cases, and ordinary player skill dispatch. The selected-server runs armed Arrow Shower and Double Strafe from the mercenary list and verified the accepted casts through the rendered picker. The actor cast preserved both basic attack selections. Repeating each armed click during a visibility gap sent neither skill nor movement. [Live armed skill evidence](PK48.04-world-entry-and-companion-candidate.md#live-armed-companion-skills-with-alt-click)

The MinGW replay build used deployment disabled. The full packet replay and the focused corpse lifecycle, skill choice, world entry and both character-deletion checks passed. The standalone effect lifecycle check also passed with the matching compiler and Qt runtime directories on the test process `PATH`.

`Ref/dhxj/AI/AI.lua:512` and `AI_M.lua:514` distinguish forced follow from automatic follow. Outside three cells, forced follow asks to move again in any motion other than walking. While walking, it only redirects if the owner's destination changes sufficiently. The C++ controller now repeats the forced follow request during an attack animation at the existing shared interval. The replay drives the attack animation past the interval and checks the six-byte `0234`, then drives the walking animation past the interval with the owner stationary and checks that no request is sent. Both families left combat, redirected during walking, and caught up in the selected-server fixture. [Live Follow evidence](PK48.04-world-entry-and-companion-candidate.md#live-forced-follow-from-combat)

The shared follow path now records the time and owner position only after the connection accepts the `0234` send. Production replay disconnects before a forced follow order, reconnects before the next controller tick, checks the six-byte retry, and verifies pacing after that retry succeeds.

The selected server sends `0080` with `CLR_OUTSIGHT` when an actor leaves view (`clif.cpp`, `clif_outsight`). The companion status can remain active with no visible actor. The packet handler removes that actor, whose destructor frees its native controller. It now clears the associated command selection as well. Manual attack and move input commit selection only when `QueueCommand` finds the actor mailbox. Replay covers visibility removal during a selected attack for both families, owner identity surviving removal, the homunculus status window staying open, clicks before actor entry, and the first attack order after entry. The live selected-server re-entry run additionally verifies both open status windows during removal and the first post-entry attack for each family. [Live re-entry](PK48.04-world-entry-and-companion-candidate.md#live-companion-visibility-re-entry)

The deployment-disabled MinGW build passed the full packet replay and the corpse, skill choice, world entry, and chat checks. The standalone effect lifecycle check passed. The rebuilt standalone executable imports `KERNEL32.dll` and `msvcrt.dll` and links the MinGW runtime statically. The plan validator passed. Live companion verification remains open.

Repeat-click cancellation now holds the controller in its stop state until the local connection accepts the zero-target `0233`. Idle acquisition and reserved commands wait while it is pending. New immediate orders can replace the stop, and the existing companion lifecycle resets discard it. Production replay sends a mercenary attack, drops the local connection before cancellation, captures the zero-target frame on the next successful send, and checks that a fresh attack can proceed. Existing replay covers successful cancellation for both families. The selected server still owns the resulting movement and attack state.

Full packet replay, corpse lifecycle, skill choice lifecycle, world entry handoff, both standalone effect lifecycle checks, and the packet plan validator passed. Companion live verification remains open.

The Linux `GetKeyState` compatibility stub returns zero. Companion actor and ground clicks and pending skill targeting now use `IsSourceModifierDown`, which queries Qt keyboard modifiers on Linux and the native state on Windows. Linux desktop input and resulting server movement remain live verification items.

The Linux Qt Release build linked successfully. The MinGW packet replay, chat submission, world entry handoff and skill choice lifecycle checks passed with deployment disabled. The packet plan validator passed.

An Alt-modified click while a player skill was armed could toggle both companion attack selections despite queuing no companion order. The player skill path now preserves both selections. Replay checks the same mouse modifier at the skill targeting entry point and then confirms that each companion's first manual click queues an attack. The deployment-disabled MinGW build passed the full replay, skill choice and world entry checks. The standalone skill route and cursor checks and plan validator also passed.

Both reference Lua controllers read the immediate and reserved mailboxes each tick. If the immediate mailbox has an order, they clear the reservations and process that order (`Ref/dhxj/AI/AI.lua:686–702`, `AI_M.lua:686–702`). The C++ controller keeps that precedence.

The original actor picker sets a flag that its ground picker consumes while processing companion input (`HighPriest.exe.c:336638,336736,339859,340091`). Current mouse handlers short-circuit actor and ground dispatch for each click. Keeping the flag in session state caused the next distinct Alt ground click to be consumed without an order. Replay now checks that the first mercenary ground click after an actor order queues immediate movement, and that the first homunculus Alt+Shift ground click queues reserved movement while preserving its active target.

The selected `0232` handler dispatches movement for the matching owned companion. Once the walk request passes movement eligibility, `unit_walktoxy` stops the current attack before beginning or redirecting the walk (`clif.cpp:15717–15736`, `unit.cpp:881–888`). Live movement acceptance remains open.

The C++ controller now reconciles the manual attack selection when it takes ownership of a companion skill. A support or ground skill supersedes the basic attack selection. An offensive actor skill keeps the selection when the controller continues on the same target. Invalid or abandoned pursuit clears the selection when the controller returns to idle. The selected server stops basic attacks on accepted non-combo actor casts and accepted ground casts (`unit.cpp:2366–2367,2698`). Replay exercises the same-target offensive cast, support and ground casts, and a fresh manual attack after each replacement.

The deployment-disabled MinGW build passed the full packet replay, skill-choice lifecycle, and world-entry handoff. The plan validator passed. Live companion combat remains open.

The selected server can stop the current basic attack when an eligible skill takes over. Its attack timer also returns during an active cast (`unit.cpp:2366–2367,2698,3230–3231`). The native runtime now invalidates the old basic attack interval after a skill request enters the connection. It waits while the actor shows the casting state, then restores ordinary pacing with its next basic attack request. A local send alone does not establish whether the server accepted the skill. Mercenary replay exercises a two-second prior attack interval, a tick in the casting state, the first attack after casting, and the next paced tick. It also checks fresh attacks after support and ground casts.

The deployment-disabled MinGW build passed the full replay, skill-choice lifecycle, and world-entry handoff checks. The plan validator passed.

The selected `0232` and `0234` handlers call `unit_walktoxy` for the matching owned companion (`clif.cpp:15697–15736`). The eligible movement path stops the current attack (`unit.cpp:881–888`). The native runtime now invalidates that companion's previous attack interval after locally queuing either movement packet, sharing the reset with stop and skill sends. Replay issues both a ground move and the Follow menu action during a two-second attack interval, then verifies that a fresh attack on the prior target can send immediately. Live server path availability and attack acceptance remain open.

The deployment-disabled MinGW build, full packet replay, skill-choice lifecycle, world-entry handoff, and plan validator passed.

Follow replay now moves the owner while the mercenary is walking. It checks that three cells of displacement retain the previous request, four cells send a redirect, and a second redirect respects the shared interval. The six-byte `0234` carries only the companion GID. The selected server resolves the owner's current position when it receives the request. A separate replay uses the homunculus Follow menu during combat, verifies its GID on the wire, and confirms the mercenary keeps its own attack selection.

The deployment-disabled MinGW build and all three selected replay checks passed, including packet replay, skill-choice lifecycle, and world-entry handoff. The plan validator passed.

Companion death and deactivation now clear an armed skill belonging to that family. The client uses the existing skill selector cancel path. Replay arms a homunculus skill before actor death and before a vaporized status snapshot, then verifies that both clear the cursor. A homunculus deletion snapshot preserves an armed mercenary skill. Existing visibility removal preserves the active contract and follows its own actor cleanup path.

The deployment-disabled MinGW build, full packet replay, skill-choice lifecycle, world-entry handoff, and plan validator passed.

The same-map `0092` server move replay now starts with both companions active and both mailboxes populated. The production packet loop passes the server endpoint to the injected reconnect service and requests a mode handoff. The outgoing mode's `OnExit` clears companion GIDs, activity, targets, mailboxes, skill rows and windows while retaining hunger and contract call counters. The replay uses a loopback connection for the incoming packet and a simulated reconnect. Live transfer and fresh activation remain pending.

Verified from `674ff4cc` with `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 4`. The replay binary was rebuilt at `2026-11-21 14:35:37 UTC` with SHA-256 `de0cb5667fcb5b1d79868e4e289196333adb060921c4d1324e1c3e74d083ffe6`. CTest passed `packet_stream_replay_checks`, `packet_skill_choice_lifecycle_checks` and `packet_world_entry_handoff_checks` (3/3, 14.83 seconds). `python tools/check_packet_plan.py` passed.

## Actor-targeted cast range

The C++ controller waits when a walking companion reaches the exact range of an actor-targeted skill. A companion can cast when it advances inside the range or stops at the boundary. Basic attacks continue to use their own range check. The production replay exercises the companion approach, verifies a quiet socket while walking on the boundary, and checks the `0438` request after the companion stops. [Selected server Double Strafe run](PK48.04-world-entry-and-companion-candidate.md#live-actor-targeted-cast-range)

## PK29.04 Mercenary Remove Trap

The selected `db/pre-re/skill_db.yml:32325–32338` defines `MA_REMOVETRAP` (`8213`) as a rank-one trap target with base range two. `db/mercenary_db.yml:621–654` grants it to Clara. The mercenary skill list serializes the skill target type (`clif.cpp:18339`). The selected `0438` parser routes the cast to the mercenary and clamps the rank to its learned skill (`clif_packetdb.hpp:1150`, `clif.cpp:12817–12838`). The `MA_REMOVETRAP` branch checks range from the owner (`unit.cpp:2359–2361`) and the result handler removes a target unit whose skill is marked as a trap (`skills/mercenary/mercenary_removetrap.cpp:11–22`).

The skill-unit click queues the cast in the mercenary mailbox. Shift uses its reserved mailbox. The controller waits for a busy mercenary, looks up the selected unit again before sending `0438`, and clears the command after the send or after the unit disappears. The server checks range and trap eligibility. Replay arms the skill from the selected `029D` row and exercises the click dispatch with a fixture skill unit. The selected-server fixture confirmed screen picking, direct and Shift-reserved dispatch, owner-range casting, SP consumption, and trap disappearance. [Live Remove Trap evidence](PK48.04-world-entry-and-companion-candidate.md#live-mercenary-remove-trap)

Verification from `e198c897` used `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 6`. The rebuilt executable had UTC timestamp `2026-11-21 14:42:10` and SHA-256 `9af64b765fd3b6767956fc4a8592309fb7d4d942c5d84b766847a707efeebb8e`. The full packet replay, skill-choice lifecycle and world-entry handoff passed in CTest (3/3, 14.56 seconds). The packet plan validator passed.

## Companion self-target skills

The selected server skill DB defines Fleeting Move (`8010`) and Parry (`8204`) as self-target skills (`db/pre-re/skill_db.yml:30636–30642,32021–32028`). The selected `0438` companion branches resolve a self skill to the player's matching homunculus or mercenary, check action readiness, and cap the request rank to the learned rank (`clif.cpp:12760–12785,12817–12838`).

The companion skill list and hotbar share `UseSkillListRow`. It queues the self-target cast on the matching companion with its explicit or learned rank. The native controller handles it as a single cast without an approach. The existing low-level mode 76 dispatch and `0147` server autorun keep their source behavior. Replay checks a waiting homunculus, an inactive mercenary, both companion GIDs on the wire, and the player's Call Homunculus skill from the list and hotbar. The selected server confirmed both effects at the requested ranks with stationary companions. The busy-caster timing remains covered in replay. [Live self-cast evidence](PK48.04-world-entry-and-companion-candidate.md#live-companion-self-target-skills)

Verification from `af22b301` used `cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF` and `cmake --build build-mingw-preset --target packet_stream_replay_checks -j 6`. The rebuilt executable had UTC timestamp `2026-11-21 14:52:59` and SHA-256 `324355e58270f12f69f0fa1766d867fc842964e69994ae76169fce110e29f074`. Full packet replay, skill-choice lifecycle, chat submission including legacy skill dispatch, and world-entry handoff passed in CTest (4/4, 17.15 seconds). The packet plan validator passed.

## Companion skill-list drag ownership

Death, inactivity and replacement now cancel an in-progress drag from the retiring companion's skill list. The same controller cleanup already clears its immediate and reserved orders and its targeting cursor. A drag from the other companion's list can continue, as can a drag started on a persistent shortcut. A same-GID mercenary refresh leaves the active controller and its skill-list drag in place. The production lifecycle replay exercises homunculus death, vaporize and deletion, same-GID mercenary refresh, mercenary replacement and fresh orders after reactivation.

Later selected-server runs cover follow, cast delivery, dismissal and map transfer. See the [world entry and companion acceptance evidence](PK48.04-world-entry-and-companion-candidate.md) for the individual runs and installed-client acceptance scope.

The deployment-disabled MinGW client and replay build passed. Full packet replay, corpse lifecycle and world-entry handoff passed in 17.48 seconds. The focused skill-choice lifecycle replay also passed.

## Companion status snapshots at map transfer

Map teardown now clears companion names, combat stats, rename state, contract expiry, and other actor data alongside the IDs, commands, selections, and skills. It retains the last hunger reading and warning marker and the owner-level mercenary call count until fresh values arrive. Previously the homunculus identity could arrive after the old ID had been cleared and reuse the outgoing name, combat stats, or rename lock until a new status snapshot arrived. The map reset leaves both job values at the existing unknown default. Same-map homunculus rest and same-contract mercenary refresh retain their existing lifecycle behavior.

The production replay seeds outgoing names, stats, hunger and its warning marker, skill points, feed state, rename lock, and contract expiry. It verifies that reset discards the actor data and retains the hunger and call fields required by the map handoff. The next homunculus identity starts with an empty name, combat stats, and rename lock before its snapshot arrives. The isolated selected server sent fresh status for both families after the client entered Izlude. The fixture checked that outgoing actor data was cleared at destination initialization, then waited for both live status snapshots before issuing fresh movement and returning to the roster.

The transfer probe used `RO_WORLD_FIXTURE_TRANSFER=1`, `RO_WORLD_FIXTURE_TRANSFER_STATUS=1`, and `RO_WORLD_FIXTURE_ATTACK_ORDERS=1` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `8f333c944333d84f8a7dda4553995a87c310c8d4655e8fa365d33bf2d2feb742`. Both the same-server warp and a second run with `RO_WORLD_FIXTURE_TWO_MAP_SERVERS=1` passed.

## Live native same-target clicks after Follow

Lif and Mina attacked separate stationary Porings on the isolated `20080910` server. The owner moved away and invoked both Follow menu actions. Follow cleared the old selections, and the server's sample confirmed neither companion retained a target. Both followed the owner back into range of the original Porings.

The Windows fixture dispatched a right-button message for Lif and a left-button message for Mina through the native game window, with Alt supplied by the fixture. Both clicks picked the original target. The first `0233` sent by each companion after the click carried its original target ID. The trace contained no zero-target stop after either click. The isolated server confirmed that both companions resumed their attacks. The targets' HP fell from 99,945 to 99,824 and from 99,353 to 98,250.

The client returned to the three-character roster. The fixture SHA-256 was `E762C2824CD1463E49EC1FF57439BED6CBDDB9EDB272747D9E7BCB2ACB7B1AF9` and the map-server SHA-256 was `DACAF5B4B2361A508F596B64F26595DB8973C3BBB3D5255DDA45D515F2E25232`.

### Windows input queue modifier check

The isolated fixture used Windows `SendInput` while the game window was in the foreground. The client read Alt and Shift through its normal `GetAsyncKeyState` path. After Follow, Alt+right for Lif and Alt+left for Mina sent fresh targeted `0233` orders to their original Porings. Neither order was followed by a zero-target stop. Alt+Shift with each button reserved a different target while both active server targets stayed unchanged. SQL recorded damage on the original targets, from 99,952 to 99,835 and from 99,344 to 98,096. The client returned to the three-character roster and exited successfully.

The local fixture used `RO_WORLD_FIXTURE_COMPANION_COMBAT_FOLLOW=1`, `RO_WORLD_FIXTURE_FOLLOW_RECLICK=1`, `RO_WORLD_FIXTURE_FOLLOW_WINDOWS_INPUT=1` and `RO_WORLD_FIXTURE_FOLLOW_WINDOWS_SHIFT=1` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `B8288874C320FF66AA9C6B0C6640EC0DBFCE945CA912C31F5C45C3EE856067C3`. Map-server SHA-256 `DACAF5B4B2361A508F596B64F26595DB8973C3BBB3D5255DDA45D515F2E25232`. This run used injected input. Manual hardware input and matching deployed verification remain open. The armed actor and ground skill gestures were checked separately below.

### Windows Shift clicks with armed companion skills

The isolated Windows fixture armed the server-supplied mercenary skill through the production skill-row path. It submitted the left click with Shift alone through Windows `SendInput`. The foreground game window dispatched the native click, and the test checked the Windows key state and the companion mailbox in the click handler.

- With `/noshift` off, Shift-clicking a Poring with Double Strafe (`8207`) armed queued no skill. With `/noshift` on, the same gesture reserved the actor skill for that Poring. The client sent one `0438`, and the server dealt 408 damage and spent 12 SP.
- Shift-clicking cell (151, 153) with Arrow Shower (`8208`) armed reserved the ground cast. The client sent one `007E`, and the server dealt 231 damage and spent 15 SP.

In both runs, the homunculus kept its selected target. After the server moved the mercenary out of sight, repeating the click sent neither a skill nor an owner movement or attack request. Both runs returned to the three-character roster and exited successfully.

The two local runs used `RO_WORLD_FIXTURE_ARMED_WINDOWS_SHIFT=1` and `RO_WORLD_FIXTURE_ARMED_COMPANION=actor` or `ground` with `probe.py --map --companions --standalone-exe`. Fixture SHA-256 `3FAC83A987A43F5B4428AC1ECD81D5658F55CAAAB198F692909DFE5B5B3A27D6`. The skill row was armed by the fixture, and the mouse and Shift input were injected. Manual keyboard and mouse checks and matching deployed verification remain open.

### Stock Windows companion attack and Stand By

The uninstrumented Windows release candidate signed in through its normal UI against the isolated `20080910` server. Alt+right assigned Lif to the first stationary Poring and Alt+left assigned Mina to the second. Server samples independently confirmed both targets and damage. After the owner moved away, a normal right click on Mina opened her native popup, and a click on Stand By highlighted the row but left both attacks active. The shared context popup entered Qt's chat auxiliary capture path and lost its click before the menu release handler.

The shared popup now stays on the native pointer path. After rebuilding, both Alt attack clicks again hit their respective Porings. The server's pre-menu sample recorded target IDs `110012325` and `110012326` with HP at 99,945 and 99,540. Right-clicking each companion and choosing Stand By stopped both attacks. A second sample found both server target IDs at zero. Both companions visibly moved to the owner. Alt-clicking the original Porings again restored the same server targets and resumed damage. HP fell from 99,757 to 99,684 and from 98,454 to 97,760. The client exited with code 0. The existing pet context menu replay also checks that the shared popup stays on the native pointer path.

The live run used injected Windows keyboard and mouse input without fixture hooks in the client. A server-side sample command and disposable data supplied the target and HP evidence. Fixed candidate SHA-256 `99A0FEEFF47A917ACECFACC7E7BF29825C22877273BBD73CAFD3BB059FCD8B20`. Manual hardware input and matching deployed verification remain open.

### Stock Windows mercenary skill list casts

The standard Windows release candidate opened mercenary status with Ctrl+R and the learned skill list with its Skill button. Each cast was armed by double-clicking a learned row, then aimed with Shift+left click through the normal input queue. The selected `20080910` server supplied the two test contracts and their respective rank-2 skills.

- Dororu's Arrow Shower spent 15 SP (70 to 55). The server's `01DE` result reported 270 damage.
- Mina's Double Strafe left SP at 200 on the first Shift-click with `NoShift` off. After entering `/noshift` through the game chat and arming the row again, Shift-click sent the skill once. The server's `01DE` result reported 494 damage and the status window showed the 12 SP debit.

The C++ controller trace recorded one matching command and one damage result in each run. Both clients exited cleanly. Candidate SHA-256 `99A0FEEFF47A917ACECFACC7E7BF29825C22877273BBD73CAFD3BB059FCD8B20`. The server fixture supplied the stationary Porings, and injected Windows input drove the production status and skill windows. Manual hardware input and verification against the deployed service remain open.

### Basic attack after the casting loop

The C++ runtime deferred basic attacks during the cast startup animation but could send a fresh `0233` during the casting loop. The attack send now waits through both actor states. The focused replay reproduces the premature packet on the previous code, verifies silence in both casting states, and checks that the first standing tick can resume the same target. Subsequent ticks respect the configured attack interval.

Run `packet_stream_replay_checks.exe --companion-actor-skill-only` from the deployment-disabled build with the Qt and MinGW runtime directories on PATH.

#### Live attack queued during a timed cast

The staged `37ede002` client used the isolated selected services with
sound effects muted. The disposable fixture set Double Strafe's
`CastTime` to 4500 ms so the attack could be issued during a server
cast. The server announced an effective 3660 ms cast through `013E`.
The driver used Mina's learned rank-2 Double Strafe and sent an
Alt+left attack gesture to the same Poring 420 ms after that announcement.

The high-resolution relay timestamps show a single Double Strafe
request and no `0233` for Mina and that target before the `01DE`
result. The result arrived 3677 ms after `013E`. The first attack
request went out 15 ms later with Mina's GID and the selected target.
The client exited normally. This verifies attack deferral through a
live cast using the fixture's extended duration.

The protocol capture and screenshots are retained under
`build-pk49-current/companion-busy-attack-37ede002-precise/`.
The client SHA-256 is
`c10af8b3de283387b2d9c8801898c0a833d589d6abb42e9866c27a8d8d84fa0a`
and `busy-attack-result.json` has SHA-256
`19ef012f2acb6db18e0d3d00b72f7dac546740806917f7fb44907e9c05546e2d`.

#### Live attack queued during a cancelled cast

The same staged client and extended-cast fixture accepted an Alt+left
attack gesture 423 ms after Double Strafe's `013E`. A second fixture
Poring hit Mina. The selected server sent `01B9` for Mina's GID and an HP
update to 255. No Double Strafe damage result arrived. Mina sent the
first basic attack request for the original target 5 ms after the
cancellation. The client exited normally with sound effects muted.

The focused production replay feeds a cancellation for a different
actor, then the first five bytes of Mina's cancellation, through the
real socket and map router. Both leave her cast, motion freeze and
charge gauge active. The final byte clears those states. The controller
then sends one attack immediately and returns to ordinary attack pacing.

The capture is retained under
`build-pk49-current/companion-cast-cancel-37ede002/`.
The SHA-256 for `busy-attack-result.json` is
`626ef7fcea3df92d2112b17fbc4d62d1c06b4cd65b562e07ffebcfbb19290e9e`.
