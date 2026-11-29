# Companion status actions

The selected `UIHomunInfoWnd::SendMsg` at `0x46ABF0` handles button IDs 118, 224, and 225. Rename rejects 24 or more source bytes, prompts for confirmation, sends mode message 199, and hides its editor and button after acceptance. Feed and dismissal send mode message 198 with actions 1 and 2 after confirmation. `UIMerInfoWnd::SendMsg` at `0x46BB10` handles button 284 and sends mode message 200 with action 2. The selected `MsgStr` call for mercenary dismissal uses 1370 at `0x46BBFC`. The port loads prompts 601, 938, 939, 955, and 1370 through the existing message table.

The native and Qt views use the selected action bitmaps. The confirmation retains its owning window and captures the mode generation and companion GID. Acceptance applies the corresponding send and local action if those still match. Dismissal closes the status window and clears the companion alive flag. Target cleanup and companion skill list cleanup depend on those features having owners. The player skill tree source and assets matched baseline.

The replay opens Feed by clicking its native button, exercises cancel and accept, routes character input through the focused name editor, checks the 24-byte error, and captures the accepted rename and both dismissals through the production socket. All 164 application checks and 473 standalone checks passed. The OldRO executable matched baseline. Live input, prompts, and server behavior remain to be verified.
## Rename send failure

The confirmed rename uses the selected 26-byte `0231` request. The local name and rename lock now change only after the send succeeds. The production replay confirms that a disconnected send leaves the previous name, the typed text and the visible editor intact. The connected case continues to cover the selected one-time editor behavior.

The selected `hom_change_name_ack` normalizes the accepted name and publishes the result through property snapshots. Rejection can be a generic text notice or a silent parser return. A refused server-side rename remains a separate acceptance case from a failed local send.

The isolated selected peer verified Feed, permanent Homunculus deletion, and mercenary dismissal through the native status buttons and their confirmation callbacks. SQL confirmed the food debit and both removals after roster return. [Live companion status buttons](PK48.04-world-entry-and-companion-candidate.md#live-companion-status-buttons)

The client and replay targets rebuilt with deployment disabled. Stream replay, corpse lifecycle, skill-choice lifecycle and world-entry handoff passed in 17.38 seconds.
