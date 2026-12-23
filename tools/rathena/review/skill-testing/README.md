# GM skill testing for Pre-Renewal

This optional set of server patches is separate from the automatic Open Midgard series. It targets the local rAthena source with the 2008-09-10 packet layout. Keep PRERE enabled.

1. Back up the server. Review and apply `01-supplemental-jobs.patch` only if the supplemental @job templates and inherited trees are absent. This prerequisite enables character job changes for accounts already authorized to use @job. Changing jobs affects the character permanently.
2. Review and apply `02-gm-skill-testing.patch` from the rAthena root with `git apply --check` then `git apply`. If db/import/skill_db.yml already contains local overrides, merge the new Prerenewal import into its Footer. Check for duplicate skill IDs first.
3. Apply `03-expanded-skill-testing.patch` after 02 for the expanded list. This raises the imported skill count from 16 to 71. It includes changes to individual skill handlers, which resolve missing status types for an authorized tester only. The optional `warlock-sphere-elements.patch` supplies per-slot element values in timed status packets.
4. For Sienna Execrate testing, apply `04-sienna-execrate.patch` after 03. When Pre-Renewal supplies only Duration1, the initial wait takes 100 ms of that total. The tester receives a message if the primary target resists or is immune. The server still decides the result.
5. Apply `05-skill-timing-and-units.patch` for Pre-Renewal skill testing. When the test caster has the matching grant and the configured duration is zero, use the Renewal database times for Misty Frost (10 s), Earth Shaker (4.5 s), Spore Explosion (5 s) and Sound of Destruction (10 s plus Lesson). Napalm Vulcan Strike uses the local Curse duration lookup. The patch leaves configured durations and other casters alone.
6. Rebuild the map server and restart it. No SQL changes are required.

The optional extension keeps the 16-byte `0x011f` layout. For a visible unit numbered 256 through 300 from an authorized test skill, byte 14 contains the low byte and byte 15 is `0x81`. Ordinary visibility values 0 and 1 retain their meaning. Hidden units still use the server dummy ID. Older Open Midgard builds discard the marked frame. Use a matching client to see those units. The marker is specific to this patch.

For regression testing run `python tools/tests/check_skill_media.py <client> <modern-folder> <legacy-folder>`. The offline frames exercise the client parser and renderer. For live checks, compare Frost Misty into Jack Frost, Earth Shaker into Rampage Blaster, and Release level 2 with no sphere. Place traps and Fire Rain and have a second client enter and leave view before expiration.

## Using the mode

Use a test character with GM group level 99 and permission for @skilltest. Select a supported job first. For example, use `@job 4063` for Archbishop. To learn inherited skills normally, use the existing `@allskills` before opting in.

| Command | Effect |
| --- | --- |
| `@skilltest on` | Grant the selected active skills temporarily at the server cap. Fourth jobs also receive the corresponding third-job skills and start with 200 AP. |
| `@skilltest status` | Show testing state, with AP and trait bonus for fourth jobs. |
| `@skilltest ap 80` | Set current AP from 0 to 200 on a fourth job. |
| `@skilltest traits 10` | Set a temporary bonus from 0 to 100 on each of the six traits. |
| `@allskills` while active | Refresh the test grants without spending points or refilling AP. |
| `@skilltest off` | Remove the temporary grants and trait bonus and restore prior AP. Job changes and logging out also end the mode. |

The mode adds no map restrictions. Ordinary skill requirements still matter. Test casts have real consequences including resource consumption, combat, and timed effects. Turning off the mode does not undo those actions. Pre-Renewal formulas apply. Some skills depend on passives or systems outside this selection. The old archive may lack names, icons and effects. Use a newer archive for visual testing.

## Expanded coverage

[Skill audit](skill-audit.csv) lists all 689 distinct catalogue entries checked against the RO Orig archive and the local rAthena skill databases. Filter **Skilltest** for availability and **Open issues** for unresolved artwork, sound, Lua effect IDs or descriptions. The last job column lists eligible characters or the reason a grant was withheld. Prerequisites, consumables, weapons and server restrictions can still prevent casts. Use the job-specific cap in the running server database.

Patch 03 grants 282 active skills temporarily across 60 job variants, including 21 Warlock skills. The list includes 71 fourth-job skills. The other 407 entries include 62 passives. For a Warlock test, try Soul Expansion, Crimson Rock and Jack Frost, then summon elemental spheres before using Release or Tetra Vortex. The sphere HUD uses the element supplied by the server.

**Reading the media columns.** A visual means at least one mapped phase, such as a cast, floor animation, impact, existing shared animation or supported native Lua ID. Audio means an explicit WAV mapping. Inherent sounds in existing effects, generic attacks, character animations and status icons are outside these counts. Paths reference local assets. A filename in Ragexe corroborates asset usage but does not prove a specific timing or association. The supplementary table uses archive filenames, parent folders and packet roles. Numbered variants, orientation, repeated strikes and delays may differ from the official client. Unresolved Lua IDs are listed even when a named STR substitutes for a phase.

### kRO reference pass

The audit compares each of the 689 IDs with the lifted kRO action classes, game mode packet branches and job status icon mappings. The **kRO action** column records 156 matching skill classes. **kRO packet candidates** gives file and line numbers for numeric case labels and lists nearby direct effect calls in parentheses. Labels can refer to unrelated switches. Indirect jumps, shared handlers and parameters require individual review. **kRO status class** records matching EFST names. Blank entries mean no direct match in that scan.

**Added native effects** and **Added status loops** identify the implemented mappings. The 51 native skill mappings include both reused and new handlers. 43 status IDs across 39 skills have paired start and stop artwork. Another four Warlock skills share five elemental sphere slots. Grenade Fragment uses the reported level. Four Colors Charm uses the reported elemental status. These two skills still require compatible server support. No grants changed.

The current archive audit separates 62 passives from 627 active entries. Of the active entries, 299 have both a mapped visual and explicit sound, 135 have only a visual, 55 have only audio and 138 have neither. A missing standalone WAV is inconclusive because the animation itself can play sounds. A missing mapping is not evidence that the official client is silent. Four entries still have only a cast phase.

The lifted kRO dispatch resolves 42 of the 45 previously unmapped Lua IDs. Of these, 23 use the STR table, 18 use native primitives and Fallen Angel uses the Penne animation. The supplied kRO build has no matching handler for 1204 (Espa), 1208 (a layer of Soul Explosion) or 1209 (Soul Division and Soul Collect). Soul Explosion still uses sprite 1242. Do not assign neighboring IDs by number alone.

White Imprison, Frosty Misty, Recognized Spell, Stasis, Valley of Death, Circle of Nature's Sound, Gloomy Day and Elemental Action use separate native profiles. Duple Light uses the two textures from effect 833. Sacrament and Offertorium check for usable aura animations before drawing fallback artwork. Release Ninja Spell uses the charm type and count from packet 0x08CF when available. Without that packet only the impact is shown.

The audit counts partial phases. Filter **Open issues** for unresolved mappings and timing. Motion paths for thrown items, rotating effects, light spheres, Star Emperor effects and Fallen Angel still need live comparison. The preview checks visibility, selected placements and lifetimes. It does not prove pixel or audio parity.

To check another archive, run the offline skill preview with RO_HEAL_PREVIEW_SKILL_METADATA, RO_SKILL_AUDIT_DETAILS and RO_CHECK_SKILL_MEDIA set to 1. The log contains one SkillInventory record per catalogue entry and a MediaAudit summary. The latter decodes STRs and checks WAV headers. Legacy archives skip the modern table.

The expanded in-memory server probe checked 938 job and skill combinations, including handler availability, temporary flags, caps and removal. This is a grant test. Individual combat formulas, all audio cues and live multiplayer visuals still require gameplay tests.

### Ground effects

The client tracks 29 ground unit types by server unit ID. The reference dispatch is split between `CSkill::OnProcess`, message 45 in `CSkill::SendMsg` and individual skill action classes. Looking only at the first switch misses several fourth-job effects.

| Unit types | Rendering |
| --- | --- |
| 202, 207, 208, 218, 230, 231 | Epiclesis, Maelstrom, Bloody Lust, Reverberation, Wall of Thorns and Demonic Fire use individual rings, textures or sprite motions. |
| 214, 215, 217 | Traps use their model while placed. |
| 219, 261, 266, 273, 275, 276 | Severe Rainstorm, Fire Rain, Rain of Crystal, Floral Flare Road, Cross Rain and Pneumaticus Procella use timed effects. |
| 270, 271, 278–284 | Violent Quake, All Bloom, four Acidified Zones, Lightning Land, Venom Swamp and Conflagration keep their field layers until removal. |
| 267, 269, 272, 277, 293 | Mystery Illusion, Strantum Tremor, Tornado Storm, Abyss Square and Hyunrok Breeze use persistent animation layers. |

Epiclesis repeats effect 1654 independently of its ring. The preview checks the tree after the first animation cycle. Status loops follow the start, refresh and removal packets. A skill result alone never starts a permanent status effect. Legacy servers that provide no field or status update retain the one-shot presentation where available. Unit IDs 20852–20855 for the four Windhawk traps cannot be represented by the current one-byte stand packet or its 256–300 extension.

The old unit packet omits skill level. A matching cast supplies it when available. Otherwise the visual uses level 1. Random patterns use a per-unit seed. For Cross Rain, the client tries `imperial_guard\ig_cross_rain\new_crossrain\new_cross_rain\new_cross_rain.str` before `crossrain\cross_rain\cross_rain.str`. Restart the client after adding files or replacing an archive. With reduced effects enabled, each candidate's reduced version takes priority over its full version. The archive table is inactive for OldRO.

Run `python tools/tests/check_skill_media.py <client> <modern-folder> <legacy-folder>` to check archive selection, render the 29 units and exercise visibility, refresh and removal. For a live check, have a second player cast a field, leave its view range and return before it expires. Verify that only one field appears and it clears on removal.

## Original coverage with patch 02 alone

There are 41 distinct third-job skills and 16 distinct fourth-job skills. The third-job entries cover base, transcendent, and baby variants. The server grants only the listed additions. Existing permanent levels are preserved. Other skills may remain visible in the client's catalog.

| Third job | Temporary skills | Fourth job | Additional skills |
| --- | --- | --- | --- |
| Rune Knight | Sonic Wave (2002), Wind Cutter (2005), Ignition Break (2006) | Dragon Knight | Storm Slash (5213) |
| Warlock | Soul Expansion (2202), Drain Life (2210) | Arch Mage | Soul Vulcan Strike (5220) |
| Ranger | Arrow Storm (2233), Aimed Bolt (2236), Cluster Bomb (2239) | Windhawk | Gale Storm (5330) |
| Arch Bishop | Judex (2038), Adoramus (2040), Crementia (2041), Canto Candidus (2042), Coluceo Heal (2043), Praefatio (2045), Oratio (2046), Lauda Agnus (2047), Lauda Ramus (2048), Renovatio (2050), Highness Heal (2051), Clearance (2052), Expiatio (2053), Duple Light (2054), Silentium (2057), Secrament (2515), Offertorium (5011) | Cardinal | Reparatio (5268), Framen (5284), Dilectio Heal (5280), Pneumaticus Procella (5279) |
| Mechanic | Axe Tornado (2280), Axe Boomerang (2278), FAW - Silver Sniper (2281) | Meister | Mighty Smash (6004) |
| Guillotine Cross | Cross Impact (2022), Dark Illusion (2023), Rolling Cutter (2036), Cross Ripper Slasher (2037) | Shadow Cross | Shadow Stab (5291), Savage Impact (5287) |
| Royal Guard | Cannon Spear (2307), Banishing Point (2308) | Imperial Guard | Judgement Cross (5264) |
| Sorcerer | Earth Grave (2446), Psychic Wave (2449) | Elemental Master | Psychic Stream (6517) |
| Minstrel | Metallic Sound (2413) | Troubadour | Rhythm Shooting (5355) |
| Wanderer | Metallic Sound (2413) | Trouvere | Rhythm Shooting (5355) |
| Sura | Sky Net Blow (2327), Windmill (2337) | Inquisitor | Third Punish (5251) |
| Shadow Chaser | Triangle Shot (2288) | Abyss Chaser | Deft Stab (5320) |
| Genetic | Cart Tornado (2476) | Biolo | Explosive Powder (6005) |

## Regression checks

The staged Windows x64 map server ran an isolated, in-memory probe with no player connection. It checked the command registration, rejected a regular account and an unsupported job, checked temporary flags, caps, and handler availability across 52 variants, and verified cleanup and recalculation. Representative checks exercised the Judex damage ratio, Renovatio, the Oratio status, position changes, Cluster Bomb, Silver Sniper, Pneumaticus Procella, and AP and trait changes. The deployment build excludes the probe.

For a manual retest, compare a regular character's skill list before and after the patch. On Archbishop enable testing, try Judex and Renovatio, then disable it and relog. On Cardinal, try Pneumaticus Procella with zero and full AP. Check the chat feedback and confirm that changing jobs removes the temporary skills. These checks do not establish full combat or presentation parity for every skill.
