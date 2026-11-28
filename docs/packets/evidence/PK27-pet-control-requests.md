# Source pet request recipients

Root implementation, 2026-11-10, baseline `fd68f10d`. The pending command-window PetInfo74 recipient exposed missing real pet-control requests. This checkpoint implements mode158/163 senders and pins the source/selected-server prerequisites for the actual pet window. It does not replace that window with a read-only approximation or claim it exists.

[Contract](../contracts/PK27.PET-CONTROL.md) specifies exact bytes, source buffer dispositions, action mapping and the remaining state/UI/receive dependencies. Root inspected primary source and selected original PE statically, without launching it: rename block58A192..58A1E8 stores01A5, copies/truncates24 bytes and terminates the last byte; action block58A280..58A299 stores01A1 and AL at payload offset2. Original message-dispatch owner is5833A0. Selected server source hashes match `source-baseline.json`; exact parser/helper slices are retained alongside static PE excerpts and the corrected preparatory agent report.

Production `CGameMode::SendMsg` now sends01A5/26 with raw name bytes,23-byte maximum content, NUL and defined zero padding;163 sends01A1/3 with the low byte of its argument. Callers retain authority over validation, confirmation, optimistic name/egg changes and owner deletion. No status validity gate or local permission guess was added to the senders. Null rename pointer is explicitly rejected as an undefined-source disposition.

Actual socket-peer replay exercises six name cases (short, empty,23 bytes, overlong, a DBCS boundary split and embedded NUL), action0..4 and low-byte truncation of0x1234/-1, no local name mutation, null rejection without a frame and disconnected send failures. These are real production sender tests, not packet-builder-only comparisons. Full pet-menu/UI/parser/follow/receive/live server acceptance remains open. Build/test results and hashes are retained in the adjacent provenance.

## Current replay coverage

Production replay now exercises the pet menu, feed confirmation, rename and egg selector. It also covers feed-result emotion, owner teardown and the Profile 22 status frame. Live pet service outcomes and deployed behavior remain open. [Independent request review](PK48.02-pet-and-native-companion-request-review.md)

## Original integration follow-up

Continue by integrating source pet identity/job/egg state and receive/reset paths, then actual factory88/controller/edit/menu/confirmation/native/passive Qt behavior. Preserve the source hotkey's distinction from menu action0, and the exact1/2/4/3 menu mapping. Address01A2's level>=10000 alternate owner before claiming full pet-status integration. Keep PetInfo74 explicitly pending until its actual owner and callers pass. DetailLevel68 and87-to-Up38, rich command/Tip fonts/skin/charset/global6/options, remaining item/context and all broader packet-plan requirements remain open.
