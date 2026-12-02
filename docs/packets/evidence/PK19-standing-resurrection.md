# Standing resurrection action

## Same-map Return To Save Point

The isolated Windows client acknowledged the server's NPC Close after death and selected **Return To Save Point** in Prontera. The server sent `0091` for the same map. Earlier builds reset the death flags and allowed contact, while the reused player still rendered as a corpse after movement. The updated client restores its standing pose during map reuse. It opened the second NPC and then walked to (153,149) from the save cell (150,150). Replay asserts the restored pose, motion and hit test after the same-map transition. [Isolated run manifest](PK49.01-isolated-server-patch-set.json)

## Live token use on the isolated selected server

The Windows release client built from `eb0c5103` entered Prontera as a dead character carrying one Token of Siegfried. Its recovery menu showed **Use Token of Siegfried**. Clicking the action stood the character up in the same cell at 40/40 HP and 11/11 SP. The client logged the local resurrection handler, and the post-exit SQL record confirmed HP 40, SP 11, and zero tokens. The existing production replay supplies the literal two-byte request check. [Build, traces and captures](PK49.01-isolated-server-patch-set.json)

The [selected contract](../contracts/PK19.STANDING-RESURRECTION.md) traces the client menu through the server's two-byte `0292` request. The port adds the option to its existing recovery and quit menu. A dead character needs a usable inventory row for item 7621, and PK, siege, and event PvP each hide the action. Selection checks the same rules immediately before sending. Native rendering uses the selected `esc_05a/b/c.bmp` assets. Qt projects the extra entry through the existing menu model.

The client keeps its death and inventory state after sending. The server can reject silently, so the menu may be opened again while the character remains eligible. A successful resurrection uses the existing `0148` route. Loaded same-map warps now clear stale death state through the reuse path, following the selected client's `Initialize`.

The production replay starts with a local death packet, checks the visible recovery choice and its Qt projection, exercises each map restriction and token loss, then captures the literal `92 02` frame from the keyboard menu action on a loopback connection. It routes `0148` and checks the choice disappears. The transition replay covers the loaded same-map death reset.

All 164 application checks and 473 standalone checks passed. The existing Firewall fixture missed its timing assertion in the first parallel run and passed in isolation and on the full rerun. The installed OldRO executable and player skill tree matched the prior checkpoint. [Native and Qt menu captures](PK19-recovery-menu-rendering.md) cover the eligible and restricted presentation. Live recovery remains open.
