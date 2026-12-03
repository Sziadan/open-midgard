# Companion actor lifecycle and hunger

The selected `Zc_Notify_Newentry` path in `Ref/GameModePacket.cpp` creates an NPC or companion actor and marks the matching homunculus or mercenary GID alive. An entry that updates an existing actor leaves the flag alone. The dedicated `007C` NPC entry lacks the companion flag branch. Actor message 28 at `0x55D530` clears the owned homunculus alive flag. Ordinary actor removal leaves it intact. The existing status packets still supply companion job fields.

The `022E` property handler warns at hunger 1, 5, or 10 when the level differs from the last warned threshold. The selected executable pushes message 1018 and COLORREF `0xFF` at `0x5AF1AD` and `0x5AF1A8`. An intervening non-warning level leaves the previous warning level intact.

The registered replay covers companion creation, the NPC entry exclusion, ordinary removal, death, an update to an existing companion, and hunger warning color and deduplication. All 164 application checks and 473 standalone checks passed. The skill tree source and catalog match the baseline and the OldRO executable hash is unchanged.

## PK28.04 local self-review

The selected wire contracts and production branches agree for `022E` (full status), `0230` (actor or resource update), `022F` (feed result), `0235` (skill list), and `0239` (single skill update). The review covered active actor ownership, skill-list refresh with the window open, death and dismissal, and state reset across map transfers. [Wire contracts](../contracts/PK28.01-HOMUNCULUS-WIRE.md) [Skill-list evidence](PK28-companion-skill-lists.md) [Transfer evidence](PK28.03-companion-map-reset.md)

Selected-service runs exercised feed, dismissal, Vaporize (244), Call Homunculus (243), and the native companion status controls. Native C++ order checks covered attack, stop, movement, follow, skill targeting, and order reservation. [Live companion evidence](PK48.04-world-entry-and-companion-candidate.md#live-feed-and-dismissal) [Native order evidence](PK28-PK29-native-companion-ai.md)

At `464083ca`, Windows passed `packet_stream_replay_checks`, `packet_corpse_lifecycle_checks`, `packet_skill_choice_lifecycle_checks`, and `packet_world_entry_handoff_checks`. Linux passed `qt_companion_modifier_checks` after a rebuild. The Qt check delivers the modifier and mouse events through the production Linux dispatch path. PK48 retains independent review and deployed Windows acceptance. [Remaining acceptance](PK48.04-remaining-acceptance.md)

[Companion status evidence](PK28-companion-status.md), [feeding result evidence](PK28-homun-feed.md).
