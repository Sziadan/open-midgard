# rAthena <-> OpenMidgard Compatibility Patch Notes

This document lists the source-level edits that were required to make rAthena interoperate with the old `2008-09-10aSakexe` client behavior we were matching against OpenMidgard.

For opcode behavior, OpenMidgard is following the `2008-09-10aSakexe` packet family, not the nearby early-RE packet families. That distinction matters because rAthena has separate packet-db branches for those clients, and letting the server fall into the RE opcode path produces request opcodes and field layouts that this client does not support.

## Applying the patches

The same edits are stored as a patch series under `tools/rathena/patches`. From this repository, point the applier at an rAthena source root:

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA
```

The command checks every patch before it writes anything. A patch that is already present is skipped. If one patch does not match the tree, nothing is changed. `--check` only reports that result, and `--reverse` removes patches that are already applied.

The core series was taken from rAthena commit `b8a07a165e807fe9e250c31696ea586ed776c706` (2026-03-09). A newer rAthena still applies when the surrounding lines are unchanged. Git has to be installed. The rAthena directory does not have to be a clone.

The auction inventory patch at the end of this document is not part of that command.


## Optional NPC windows

The [Blacksmith](tools/rathena/patches/optional/10-blacksmith.patch) and [Stylist](tools/rathena/patches/optional/11-stylist.patch) patches are independent of the nine core patches. The helper skips both by default. These are server script changes for the Open Midgard Qt client. Ordinary rAthena dialogs still work on servers that leave their scripts unchanged.

From the Open Midgard source root, run the following commands. Use either name alone for a single window.

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only blacksmith stylist --check
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only blacksmith stylist
```

Back up local NPC customizations before installing. The helper checks the selected patches together, skips installed patches and stops on conflicting edits.

- **Blacksmith** updates `npc/merchants/refine.txt` for Hollgrehenn and six other standard smiths. It uses the classic script path with `feature.refineui` disabled. Check customized refine tables against the script’s safe limits of +4 for armor and +7, +6, +5 and +4 for weapon levels 1 through 4. Each safe step rechecks the price, material and success chance. Risky attempts require individual confirmation and can destroy the item and its cards.
- **Stylist** updates `npc/custom/stylist.txt`. Ensure `npc: npc/custom/stylist.txt` is enabled in `npc/scripts_custom.conf`. To offer the extra dyes, set `max_cloth_color: 27` in `conf/import/battle_conf.txt` and distribute the updated `data_hp.grf` to players. The patches leave server configuration untouched.

Restart the map server after installation or rollback. For already loaded scripts, use `@reloadnpcfile npc/merchants/refine.txt` and `@reloadnpcfile npc/custom/stylist.txt` as applicable. Run `@reloadbattleconf` if the dye limit changed.

To remove both script patches, run the following command and revert any configuration changes you made separately.

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only blacksmith stylist --reverse
```

## Optional buff timers

The [buff timer patch](tools/rathena/patches/optional/12-buff-timers.patch) enables countdowns for Open Midgard servers using the 20080910 Sakexe profile. Install it only if all clients on that profile accept the 25-byte `0x043f` packet. Unmodified September 2008 clients may lose packet synchronization.

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only buff-timers --check
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only buff-timers
```

Rebuild and restart the map server with `display_status_timers: yes`. Apply or refresh a timed buff such as Increase AGI. Its tooltip shows the remaining time and the icon fills clockwise during the final minute. Untimed statuses still show **Active**. Removal uses `0x0196` even when the status ends early.

To disable the extension, set `display_status_timers: no` and reload the battle configuration. To remove the code, use `--only buff-timers --reverse`, rebuild and restart the map server.

## Packet Version Setup

Set these in `src/custom/defines_pre.hpp`:

```cpp
#define PACKETVER 20080910
#define PACKETVER_SAK_NUM 20080910
```

### What these do

- `PACKETVER 20080910` selects the general packet family for `2008-09-10aSakexe`.
- `PACKETVER_SAK_NUM 20080910` is also required so the code can distinguish this old Sakexe client from newer packet layouts that still fall under older `PACKETVER` ranges.

Without `PACKETVER_SAK_NUM`, the server still compiles parts of the newer character-info layout and sends fields the client does not decode correctly.

## Source Patches

### 1. `src/map/clif_packetdb.hpp`

Add a guard so this client does not fall into the early Renewal packet-db branch when it should stay on the early Sakexe-compatible path:

```cpp
// Renewal Clients
#ifdef PACKETVER_RE_NUM

// 2008-08-27aRagexeRE
#if PACKETVER_RE_NUM >= 20080827
    parseable_packet(0x0072,22,clif_parse_UseSkillToId,9,15,18);
    packet(0x007c,44);
    parseable_packet(0x007e,105,clif_parse_UseSkillToPosMoreInfo,10,14,18,23,25);
    parseable_packet(0x0085,10,clif_parse_ChangeDir,4,9);
    parseable_packet(0x0089,11,clif_parse_TickSend,7);
    parseable_packet(0x008c,14,clif_parse_GetCharNameRequest,10);
    parseable_packet(0x0094,19,clif_parse_MoveToKafra,3,15);
    parseable_packet(0x009b,34,clif_parse_WantToConnection,7,15,25,29,33);
    parseable_packet(0x009f,20,clif_parse_UseItem,7,20);
    parseable_packet(0x00a2,14,clif_parse_SolveCharName,10);
    parseable_packet(0x00a7,9,clif_parse_WalkToXY,6);
    parseable_packet(0x00f5,11,clif_parse_TakeItem,7);
    parseable_packet(0x00f7,17,clif_parse_MoveFromKafra,3,13);
    parseable_packet(0x0113,25,clif_parse_UseSkillToPos,10,14,18,23);
    parseable_packet(0x0116,17,clif_parse_DropItem,6,15);
    parseable_packet(0x0190,23,clif_parse_ActionRequest,9,22);
    packet(0x02e2,20);
    packet(0x02e3,22);
    packet(0x02e4,11);
    packet(0x02e5,9);
#endif

// 2008-09-10aRagexeRE
#if PACKETVER_RE_NUM >= 20080910
    parseable_packet(0x0436,19,clif_parse_WantToConnection,2,6,10,14,18);
    parseable_packet(0x0437,7,clif_parse_ActionRequest,2,6);
    parseable_packet(0x0438,10,clif_parse_UseSkillToId,2,4,6);
    parseable_packet(0x0439,8,clif_parse_UseItem,2,4);
#endif

// 2008-11-12aRagexeRE
#if PACKETVER_RE_NUM >= 20081112
    packet(0x043f,8);
#endif

// 2008-12-17bRagexeRE
#if PACKETVER_RE_NUM >= 20081217
    packet(0x006d,114);
#endif

// 2009-01-21aRagexeRE
#if PACKETVER_RE_NUM >= 20090121
    packet(0x043f,25);
#endif

// 2009-05-20aRagexeRE
#if PACKETVER_RE_NUM >= 20090520
    parseable_packet(0x0447,2,clif_parse_blocking_playcancel,0);
#endif

#endif
```

### Why this patch was needed

This block is the map-server packet table for the early RE client family. In this compatibility patch, the point of calling it out is not that OpenMidgard should use that RE family. The point is to guard against rAthena selecting that nearby RE packet-db path for a client that is actually speaking the `2008-09-10aSakexe` opcode family.

The important note for OpenMidgard is that our client is intentionally following the `2008-09-10aSakexe` opcode family. The reason to call out this RE block is to make the boundary explicit: without the guard, rAthena can drift into the nearby early-RE opcode mappings for the same general era. If the server uses those RE mappings, it starts expecting different opcodes and field positions for core requests than the client actually sends.

The important consequence is that login/map bootstrap and normal gameplay traffic stop agreeing on the wire format. Requests such as `WantToConnection`, `ActionRequest`, `UseSkillToId`, `UseItem`, `TickSend`, `WalkToXY`, `TakeItem`, and the Kafra move packets get parsed using the wrong layouts, which leads to dropped requests, desync, or apparently random behavior once the client reaches the map server. In short: this patch exists so rAthena does not treat our Sakexe-style client as an early-RE client and switch to RE packet opcodes that OpenMidgard does not implement.

This patch also carries the early RE-side packet-size overrides for server packets that changed during that window, including the `0x006d` character-info packet becoming 114 bytes for `2008-12-17bRagexeRE` and the later `0x043f` size change in January 2009. Those overrides are part of the same compatibility story: the packet-db has to match the exact 2008 RE family, not just the broad `PACKETVER` date.

Compared against the upstream packet table in rAthena's `src/map/clif_packetdb.hpp`, this is the missing section needed to document and enforce that OpenMidgard must not be treated as one of those early-RE packet-db clients.

### 2. `src/common/packets.hpp`

Add a legacy Sakexe guard before `CHARACTER_INFO`:

```cpp
#if defined(PACKETVER_SAK_NUM) && PACKETVER_SAK_NUM > 0 && PACKETVER_SAK_NUM < 20090225
    #define PACKETVER_SAK_LEGACY_CHARINFO
#endif
```

Then make `CHARACTER_INFO` use the old 108-byte layout for this client:

```cpp
struct CHARACTER_INFO{
    uint32 GID;
#if PACKETVER >= 20170830
    int64 exp;
#else
    int32 exp;
#endif
    int32 money;
#if PACKETVER >= 20170830
    int64 jobexp;
#else
    int32 jobexp;
#endif
    int32 joblevel;
    int32 bodystate;
    int32 healthstate;
    int32 effectstate;
    int32 virtue;
    int32 honor;
    int16 jobpoint;
#ifdef PACKETVER_SAK_LEGACY_CHARINFO
    int16 hp;
    int16 maxhp;
    int16 sp;
    int16 maxsp;
#else
#if PACKETVER_RE_NUM >= 20211103 || PACKETVER_MAIN_NUM >= 20220330
    int64 hp;
    int64 maxhp;
    int64 sp;
    int64 maxsp;
#else
    int32 hp;
    int32 maxhp;
    int16 sp;
    int16 maxsp;
#endif
#endif
    int16 speed;
    int16 job;
    int16 head;
#if PACKETVER >= 20141022
    int16 body;
#endif
    int16 weapon;
    int16 level;
    int16 sppoint;
    int16 accessory;
    int16 shield;
    int16 accessory2;
    int16 accessory3;
    int16 headpalette;
    int16 bodypalette;
    char name[24];
    uint8 Str;
    uint8 Agi;
    uint8 Vit;
    uint8 Int;
    uint8 Dex;
    uint8 Luk;
#ifdef PACKETVER_SAK_LEGACY_CHARINFO
    int16 CharNum;
    int16 hairColor;
#else
    uint8 CharNum;
    uint8 hairColor;
    int16 bIsChangedCharName;
#endif
#if (PACKETVER >= 20100720 && PACKETVER <= 20100727) || PACKETVER >= 20100803
    char mapName[16];
#endif
#if PACKETVER >= 20100803
    int32 DelRevDate;
#endif
#if PACKETVER >= 20110111
    int32 robePalette;
#endif
#if PACKETVER >= 20110928
    int32 chr_slot_changeCnt;
#endif
#if PACKETVER >= 20111025
    int32 chr_name_changeCnt;
#endif
#if PACKETVER >= 20141016
    uint8 sex;
#endif
} __attribute__((packed));

#ifdef PACKETVER_SAK_LEGACY_CHARINFO
static_assert( sizeof( CHARACTER_INFO ) == 108, "Legacy Sakexe CHARACTER_INFO size mismatch" );
#endif
```

### Why this patch was needed

The old Sakexe client expects the classic 108-byte character block in the character list and character-create success packets. rAthena was otherwise sending a newer layout, which caused the client to decode the slot, class visuals, stats, and name fields incorrectly.

### 3. `src/char/char.cpp`

Inside `char_mmo_char_tobuf`, serialize the legacy fields with the old widths when `PACKETVER_SAK_LEGACY_CHARINFO` is active:

```cpp
#ifdef PACKETVER_SAK_LEGACY_CHARINFO
    info.hp = u32min( p.hp, INT16_MAX );
    info.maxhp = u32min( p.max_hp, INT16_MAX );
    info.sp = u32min( p.sp, INT16_MAX );
    info.maxsp = u32min( p.max_sp, INT16_MAX );
#else
    info.hp = p.hp;
    info.maxhp = p.max_hp;
    info.sp = min( p.sp, INT16_MAX );
    info.maxsp = min( p.max_sp, INT16_MAX );
#endif
```

Also serialize slot and hair color using the legacy field sizes and omit the rename flag in the old path:

```cpp
#ifdef PACKETVER_SAK_LEGACY_CHARINFO
    info.CharNum = p.slot;
    info.hairColor = u16min( p.hair_color, INT16_MAX );
#else
    info.CharNum = p.slot;
    info.hairColor = (uint8)u16min( p.hair_color, UINT8_MAX );
    info.bIsChangedCharName = ( p.rename > 0 ) ? 0 : 1;
#endif
```

### Why this patch was needed

Changing the struct definition alone is not enough. The serializer must write values using the old field sizes, or the packet layout still becomes invalid for the client.

### 4. `src/char/char_clif.cpp`

In `chclif_block_character`, do not send `HC_BLOCK_CHARACTER (0x020D)` to the old Sakexe client:

```cpp
void chclif_block_character( int32 fd, char_session_data& sd){
#ifdef PACKETVER_SAK_LEGACY_CHARINFO
    return;
#endif

    time_t now = time( nullptr );
    ...
}
```

### Why this patch was needed

This client does not handle that packet correctly. Suppressing it avoids sending a character-server packet that belongs to later client behavior.

### 5. `src/map/clif.cpp`

Adjust `clif_refresh_clothcolor` to use const-correct parameters:

```cpp
void clif_refresh_clothcolor( const block_list& bl, enum send_target target, const block_list* tbl = nullptr ){
#if PACKETVER < 20091103
    const view_data* vd = status_get_viewdata( &bl );

    if( vd == nullptr ){
        return;
    }

    if( vd->look[LOOK_CLOTHES_COLOR] == 0 ){
        return;
    }

    if( tbl == nullptr ){
        tbl = &bl;
    }

    clif_sprite_change( tbl, bl.id, LOOK_CLOTHES_COLOR, vd->look[LOOK_CLOTHES_COLOR], 0, target );
#endif
}
```

### Why this patch was needed

The older packet path exposed a compile-time mismatch in this helper. This change does not alter protocol behavior; it fixes the source so the old-client code path builds cleanly.

### 6. `src/map/battle.cpp`

In `battle_calc_attack`, do not collapse a missed attack's hit count for this client:

```cpp
		// Clients before the 2013 damage-packet rewrite play multi-hit skill
		// motions from div, including misses. Collapsing div to 1 stops
		// those animations after the first hit (Sonic Blow, Fire Bolt, ...).
#if PACKETVER >= 20131223
		if(bl->type == BL_PC)
			d.div_ = 1;
#endif
```

### Why this patch was needed

On a miss or a fully absorbed hit, rAthena forces a player attack's `div_` to 1. Clients before the 2013 damage-packet rewrite still play each hit of a multi-hit skill from that count, including misses. Leaving `div_` alone keeps Sonic Blow, Fire Bolt, and the other multi-hit motions running past the first hit.

### 7. `src/map/clif.cpp`

In `clif_displayexp`, do not send `ZC_NOTIFY_EXP (0x07f6)` before that packet exists:

```cpp
void clif_displayexp( const map_session_data* sd, t_exp exp, char type, bool quest, bool lost )
{
#if PACKETVER < 20091027
    // ZC_NOTIFY_EXP (0x07f6) does not exist yet. The running total is already
    // sent as ZC_LONGPAR_CHANGE (0x00b1). Sending 0x07f6 here is a zero-length
    // packet because packet_len() has no entry for it.
    return;
#else
    int32 fd;
    ...
    WFIFOSET(fd,packet_len(cmd));
#endif
}
```

### Why this patch was needed

`0x07f6` is the separate experience-gain popup added in `2009-10-27`. This client has no length for it, so the send became a zero-length packet. The running base and job totals are already delivered as `ZC_LONGPAR_CHANGE (0x00b1)`.

### 8. `src/map/packets_struct.hpp` and `src/map/clif.cpp`

Select the legacy homunculus property packet for `PACKETVER 20080910`. In `packets_struct.hpp`, lower the gate on `PACKET_ZC_PROPERTY_HOMUN1` from `20101005` to `20050530`:

```cpp
#elif PACKETVER_MAIN_NUM >= 20050530 || PACKETVER_RE_NUM >= 20080827 || defined(PACKETVER_ZERO)
// PACKET_ZC_PROPERTY_HOMUN1
// 0x022e/71 is already registered for packet_ver 17+ (2005-06-22 / 2008-09-10 MAIN).
// Keep the legacy 16-bit HP/SP layout available for PACKETVER 20080910 clients.
struct PACKET_ZC_PROPERTY_HOMUN {
    int16 packetType;
    char name[NAME_LENGTH];
    uint8 flags;
    uint16 level;
    uint16 hunger;
    uint16 intimacy;
#if PACKETVER_MAIN_NUM >= 20181121 || PACKETVER_RE_NUM >= 20180704 || PACKETVER_ZERO_NUM >= 20181114
    uint32 itemId;
#else
    uint16 itemId;
#endif
    uint16 atk2;
    uint16 matk;
    uint16 hit;
    uint16 crit;
    uint16 def;
    uint16 mdef;
    uint16 flee;
    uint16 amotion;
    uint16 hp;
    uint16 maxHp;
    uint16 sp;
    uint16 maxSp;
    uint32 exp;
    uint32 expNext;
    uint16 skillPoints;
    uint16 range;
} __attribute__((packed));
DEFINE_PACKET_HEADER(ZC_PROPERTY_HOMUN, 0x022e);
```

Use the same date in `clif_hominfo`:

```cpp
void clif_hominfo( const map_session_data* sd, const homun_data *hd, int32 flag ){
#if PACKETVER_MAIN_NUM >= 20050530 || PACKETVER_RE_NUM >= 20080827 || defined(PACKETVER_ZERO)
```

### Why this patch was needed

rAthena only built `ZC_PROPERTY_HOMUN` for main clients from `2010-10-05` onward, so a `2008-09-10` client never received homunculus stats. `PACKETVER 20080910` is a main client here (`PACKETVER_MAIN_NUM` follows `PACKETVER`), and that client already accepts `0x022e` at 71 bytes with 16-bit HP and SP. The lowered gate selects that layout instead of skipping the packet.

### 9. `src/map/homunculus.cpp`

In `hom_menu`, answer the information command by sending the property snapshot again:

```cpp
	switch(type) {
		case 0:
			// Client "Homunculus Information" sends CZ_COMMAND_HOMUN command 0.
			// Re-emit the property snapshot so the status window can populate.
			clif_hominfo(sd, sd->hd, 0);
			break;
```

### Why this patch was needed

The homunculus menu's information choice sends `CZ_COMMAND_HOMUN` command 0. That case did nothing, so opening the window never refreshed the stats from section 8.

## Resulting Behavior

With the packet version defines set to:

```cpp
#define PACKETVER 20080910
#define PACKETVER_SAK_NUM 20080910
```

and the nine source edits above applied:

- early RE map-server packet parsing follows the intended 2008 client family instead of later/default packet-db entries
- rAthena stays on the Sakexe-compatible opcode path the OpenMidgard client actually speaks, instead of falling into unsupported early-RE opcode mappings
- character creation uses the correct old Sakexe packet family
- character list packets use the expected 108-byte `CHARACTER_INFO` layout
- character slot and appearance data decode correctly on the client
- unsupported newer char-server packets are not sent to this client
- a missed or absorbed player attack keeps its hit count, so multi-hit skills keep playing after the first hit
- experience gain is not sent as `0x07f6`; the running totals still arrive as `0x00b1`
- homunculus stats use the 71-byte `0x022e` property packet with 16-bit HP and SP
- the homunculus information menu sends that property snapshot again

This is the source patch set required on the rAthena side for the old client compatibility work that was completed.

## Auction registration inventory reconciliation

For MAIN 20080910, apply the auction inventory patch from the rAthena source root after checking it with `git apply --check`. The patch follows the existing auction replies and pickup acknowledgements with authoritative inventory lists after a staged cancellation, a registration refund or a successful registration. Deploy the rebuilt map server alongside the selected client to verify this behavior on a live server. [Auction inventory patch](docs/packets/evidence/PK40.05-rathena-auction-inventory.patch) [Verification and packet order](docs/packets/evidence/PK40.05-selected-verification.md#authoritative-inventory-after-a-registration-settles)
