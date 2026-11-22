# PK25-CLEAR-DIALOG

The selected-source probe compiled the direct `clif_scriptclear` sender and verified the exact six-byte SELF frame. The production dialogue replay now rejects different and zero NPC IDs and accepts a repeated matching clear without a reply. It keeps the dialog open for subsequent text. Live display remains open.

The selected server's `clear` script command clears the current dialog text and continues without waiting for a player action (`src/map/script.cpp:4974–4988` and `doc/script_commands.txt:1249`). `clif_scriptclear` sends the packed six-byte `ZC_CLEAR_DIALOG` directly to the attached player. The frame contains `08D6` and a 32-bit NPC GID (`src/map/clif.cpp:2528–2540`, `src/map/packets.hpp:318–322`). The explicit send length allows this packet even though the selected map registry has no entry.

The client accepts the packet for the active visible dialog with the matching GID. It clears text and the action button, preserves the dialog and interaction owner, and sends no reply. The Qt adapter projects the same dialog state. Production replay checks a matching clear, a clear for a different NPC, no outbound reply, and a subsequent text frame on the same dialog. Live native and Qt presentation and independent review remain open.

The deployment-disabled MinGW build passed the full packet replay, focused NPC dialogue actions, and world-entry handoff. The packet plan validator passed.
