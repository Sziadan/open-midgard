# Companion skill lists

## Bundled skill metadata

The runtime resolves `skillnametable.txt`, `skilldesctable.txt`, and `leveluseskillspamount.txt` through the game-data resolver. `ro_skill` has no compiled reference-checkout path. The packet and skill replay builds stage their reference tables inside their test working directories and load them before entering scenarios that change directory.

A Windows probe linked to the production resource and skill libraries started in an empty data directory. Before mounting the archive, it found the Caprice ID with no name, description, or SP cost. Mounting the staged `data.grf` exposed the names and descriptions and the Caprice SP costs `22`, `24`, `26`, `28`, and `30`. It also verified that Caprice permits rank changes and Double Strafe uses its learned rank.

The rebuilt Windows client, SHA-256 `495e7c8985ba53ca06c02901ace732f115ae3093da4b38b72fb0707bdcaef816`, ran from an isolated directory containing the packaged GRFs and no loose copies of the skill tables. The ordinary controls reduced Caprice from learned rank 3 to rank 2. The selected server received `0438` with rank 2 and returned a matching rank 2 `01DE` hit. The metadata probe and Windows capture are under `build-pk49-current/companion-archive-skill-57029acb/`.

## First rank change and Windows casting

In the Windows Vanilmirth fixture, rank 3 Caprice (`8013`) had an unset saved rank. The first minus click armed rank 1 in the packaged `bbb64090` client. The companion control now starts from the displayed effective rank, so the same click arms rank 2. The reference normalizes out-of-range saved ranks to the learned rank when loading the list (`Ref/UIItemWnd.cpp:6843` onward). Replay exercises the first decrement from both an unset rank and a saved rank above the learned limit.

The fixed Windows build (SHA-256 `3d0c27028e30cec2cdf6c8c8077ee422cefc79740506be99ab992b81aedbcc5d`) sent `0438` with Caprice rank 2 and the selected target. The server replied with `01DE` for a rank 2 elemental bolt from the homunculus to that target. The isolated fixture retained the before and after frames under `build-pk49-current/release-inputs-bbb64090/companion-caprice-before-fix/` and `build-pk49-current/companion-caprice-bbb64090/`.

The separate packaged Mina run opened the mercenary skill list and cast Double Strafe (`8207`) with Windows Alt+left. Its `0438` carried learned rank 2, the `01DE` reply reported 482 damage, and `02A2` moved SP from 200 to 188. The selected level-use table supplies no rank control for Double Strafe. The capture is under `build-pk49-current/companion-double-strafe-bbb64090/`.

The installed Basic Skin check used live companion skill lists with more rows than fit at their default height. Both renderers matched archive pixels in each frame, the six scrollbar pieces, and the resize grip. [Installed Basic Skin comparison](PK48.04-world-entry-and-companion-candidate.md#installed-basic-skin-companion-windows)

Companion rows with level-use metadata show the selected and learned levels and the corresponding SP cost. The decrease and increase controls follow the reference row positions and clamp the family-specific saved value to 1 through the learned level. The companion window uses the displayed level for casts and shortcut drags. The shared skill dispatcher retains its existing raw-level behavior for other callers.

The companion list uses the existing title, side, footer, scrollbar, and resize bitmaps through the game-data resolver. Native drawing and the Qt overlay share the same bitmap geometry. The original list creates Base, Mini, and Close with IDs 134, 136, and 135 in `Ref/UIItemWnd.cpp:15521`. Its action switch handles Close and has no Base or Mini branch. Replay clicks Mini through the window manager and checks that the list stays open at its current height. Live visual comparison and original pressed scrollbar art remain open.

The companion scenario in `packet_command_window_render_checks` writes paired native and Qt captures to the build tree. It verifies exact pixels for the title, side and footer frame, Mini button, scrollbar arrow and thumb, and resize grip. It loads synthetic bitmaps through the production asset resolver, so the evidence covers bitmap loading, placement and layering. The installed asset appearance remains unverified.

The companion scrollbar uses the reference row count `(height - 38) / 32` and is shown when the learned list exceeds that count. Arrows step one row, the track pages by visible rows minus one, and the wheel is capped at three rows per event. Dragging the thumb updates the same offset used for draw and hit testing. The Qt overlay reads the thumb geometry from the native window. Replay verifies wheel input, the down arrow, thumb dragging, and independent family scroll state. The scrollbar skin remains open.

The resize grip follows `Ref/UIItemWnd.cpp` message 14. The requested width is clamped to 232–320 and snapped in 32-pixel steps around 280. Height is clamped to 120–288 and snapped around 120. Resizing recalculates the visible row count and scroll range. The list windows save and restore width and height alongside their independent positions, following the role of the placement record in message 34. The replay drags the grip from 280×120 to 312×152, checks that the third row appears and the scrollbar disappears, and verifies both lists' dimensions after reopen.

`Ref/UIItemWnd.cpp:16080` uses message IDs 937 and 1262 for the two companion captions and 284 for the skill-point footer. Both native and Qt use the same localized strings. The selected server sends homunculus skill points in `022E`. The mercenary footer displays zero because the selected mercenary packets supply no skill-point total.

The four companion windows restore independent saved positions. `Ref/UIWindowMgr.cpp` passes separate placement records on window creation. The port stores position in `UIWindows` settings when the window closes, checks the saved coordinates against the current viewport, and keeps the existing default placement and window dimensions. Replay verifies localization lookup and independent skill-list positions across close and reopen.

The selected status callbacks 223 and 283 in `Ref/UIFrameWnd.cpp` toggle the companion skill lists. `Ref/UIWindowMgr.cpp` selectors 114 and 133 create 280 by 120 instances with separate family selectors. The new native and Qt views use the existing homunculus and mercenary packet caches. The base layout shows two rows with skill icon, learned level, and SP cost. The homunculus footer reads the current skill point count.

`Ref/UIItemWnd.cpp` around 16274 routes valid, learned skills with an SP cost through mode message 126 on double-click. Around 16304, the source starts the family drag for valid learned active skills with the corresponding use level. The port uses the existing family-aware mode dispatch and shared shortcut drag payload. Right-click uses the existing description window. Dismissal closes both windows for the matching companion. The homunculus death and local skill 244 reset close both homunculus windows.

Replay exercises both family list packets, live row updates, empty list replacement, wheel scrolling, shortcut drag payload, double-click arming, and skill-window closure on dismiss and local skill 244. All 164 application checks and 473 standalone checks passed. The player skill tree files and the installed OldRO executable matched baseline. Those runs preceded the later skin, layout, scrollbar, target-cleanup, and selected-server upgrade checks. [Live skill upgrade evidence](PK28-homunculus-skill-upgrade.md#recovery-after-a-silent-rejection)
