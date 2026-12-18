# Legacy rAthena mail patch for review

This patch targets the single-attachment mail path before PACKETVER 20150513. It is separate from the automatic Open Midgard patch series. No installed server files were modified.

## Why this matters

The legacy sender removes inventory with the client notification suppressed. The client therefore settles the stack on a successful 0249 reply. The original map server also leaves the staged item in the session after handing a copy to the char server. A later letter can reuse it. On a delivery failure, the normal refund can be skipped if the player has left, or fail if the bag has filled up.

The patch checks the debit, clears the consumed draft before forwarding the message, and returns the item and postage on failure. If a direct refund is unavailable, the map server requests a Postmaster letter addressed to the original character ID. A failed system letter does not recursively generate another refund.

## Verification

The patch passed git apply --check against the supplied rAthena source. Both patched translation units passed MSVC /Zs with the supplied headers and legacy configuration. The server was not linked, restarted, or tested live.

For staging, check these cases with disposable test accounts and compare inventory, mail, and Zeny after reconnecting.

- Send two of five arrows, then send a letter without an attachment. Only two arrows should leave the sender and only the first letter should contain arrows.
- Send a full stack to an invalid recipient. The original quantity and charged postage should return exactly once, including when a lower inventory slot is empty.
- Reject a send before charging due to rate limits or insufficient Zeny. Inventory and Zeny should remain unchanged.
- Disconnect after the debit and before a failed delivery reply. Verify the Postmaster letter and claim it once. Repeat with a full bag and with a failed system delivery.

## Limits

The fallback uses the existing map-to-char mail service. It cannot guarantee recovery if that service or its database fails, the process crashes, or the original delivery result never reaches the map server. A durable transaction journal would be needed for those cases. Review the server logs and persisted inventory before manually restoring any item.
