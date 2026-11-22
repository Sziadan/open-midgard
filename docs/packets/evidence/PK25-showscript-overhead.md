# PK25-SHOWSCRIPT

The selected-source probe compiled `clif_showscript` and verified its 256-byte ceiling, 247 text bytes plus the terminating NUL, the actor ID and the caller's destination. The production stream now exercises the full-size frame and verifies that it updates the existing actor's overhead bubble without adding a chat event. Live display remains open.

Selected rAthena registers variable map S2C `08B3` in the base table (`src/map/clif_packetdb.hpp:267`). The `showscript` builtin sends through `clif_showscript`. The sender provides a 16-bit frame length, 32-bit actor GID, and NUL-terminated text from offset 8, bounded by its 256-byte buffer (`script.cpp:24365`, `clif.cpp:20569–20591`). The selected server documentation describes overhead text visible to the script's audience and absent from the chat window.

The production receiver uses the existing actor text presentation and lifetime. The text stays literal, including the ` : ` separator normally interpreted by the player chat path. Frames for missing actors are consumed without creating actors or queuing text. Replay covers a fragment followed by a coalesced packet, an unterminated payload, literal overhead text, no chat event, and a removed actor.

Live rendering and independent review remain open. The reference client does not establish a separate visual contract for this server extension.
