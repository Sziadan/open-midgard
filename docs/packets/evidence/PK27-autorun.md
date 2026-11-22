# Automatic skill selectors and source level policy

## Selected item-grant writer and production replay

The current server's `clif_item_skill` writes a 39-byte 0x0147 SELF frame with the skill's ID, type, level, SP cost, range, 24-byte name and disabled upgrade flag. The compiled writer reproduced the Fire Bolt grant used by the replay. `buildin_itemskill` validates the skill ID before setting the server's item-skill fields. Hocus Pocus also sets an item skill before calling the writer. The server consults this separate authorization when processing the cast.

The client rejects a zero-ID grant before changing the armed cast. A valid record enters the temporary cache and drives the normal targeting or auto-use path. Replay verifies separation from learned skills and the existing legacy signed-word and duplicate-row behavior from the selected client reference. The learned snapshot and the skill tree window received no changes. Live item use remains unverified.

Baseline0c24b63c. Actual0147 framing now stores the temporary snapshot and dispatches its incoming row through source virtual message126. The selected executable calls through the mode vtable; decompiled CMode syntax is not proof of a base no-op. Exact source types1/2/8/16/32 arm79 selectors2/1/3/4/5. Type4 sends76 to canonical player AID or the corresponding homun/merc GID, then resets only pending useType through79(0,null). Unknown/combined type values do nothing. The identify-only sender has been replaced by this general route, preserving source raw levels and family targets instead of forcing rank1/GID fallback.

Message79 guards own shop, copies the incoming id/range, chooses raw requested level for level-use skills or a valid learned family rank otherwise, and updates the source good-skill global. Its learned lookup does not fall back to the temporary list. Null79 changes only useType. Neither arming nor immediate self dispatch cancels an older PT_SKILL proceed. A duplicate temporary receipt retains its source four-field storage policy while126 consumes the incoming packet's new type/range.

The level-use classifier is backed by source leveluseskillspamount.txt. Review uncovered and fixed an existing parser defect: numeric15# tokens had been mistaken for skill-name headers, leaving SP vectors empty. Hash-delimited numeric tokens now populate the current skill. Source defines level-use as a nonempty description SP vector; missing descriptors share the initialized null descriptor's zero SP vector. Bounds outside source0..8237 are guarded rather than emulating invalid access.

## Validation

Deploy-OFF all-target and standalone builds pass; focused2/2 in7.20s, application164/164 in53.46s (-j4), standalone473/473 in15.87s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open.

Real-socket replay checks all six source type branches, unknown combined types, signed levels, incoming-vs-retained metadata, positive/negative good-skill classification, null79 retained fields, unchanged older proceed, normal and companion self IDs, zero AID, vending/state6 guards, and failure-side reset/42-then13 retirement. It independently checks the asset's ten Decrease AGI SP amounts and level-use/default cases. The current native/Qt and real Vulkan capture checks continue to pass.

[Root source/selected-PE review](PK27-autorun-source-review.json), [provenance](PK27-autorun-provenance.json), [application checks](PK27-autorun-root-ctest.log), [standalone checks](PK27-autorun-unit-ctest.log). Original HighPriest was read statically and never executed.

## Continue here; do not close the package

The126/79 dispatch and state contract are implemented. Strong agent must now connect the general source useType/range/raw level to pending mouse/cursor/actor/ground/touch consumption. Current generic click/cursor code still derives behavior from learned metadata and positive ranks; arming alone is not end-to-end auto-run acceptance, especially temporary-only and zero/negative levels. Preserve the tested source state rather than adding positive-rank checks to79.

Review normal shortcut/list producers against source79 and retained older proceeds, then broader attack/move/ground/touch interruption and clearing. Do not clear old proceeds merely when arming79, do not erase retained fields on null79, do not reuse76 temporary fallback for79. Preserve exact type matching, canonical self AID/companion GIDs, incoming row dispatch after temporary duplicate storage, and failure-side79 reset. The source data asset is present; aLeveluseskills is a truncated decompiler symbol for leveluseskillspamount.txt, not a missing file.

Metadata still uses the existing source-checkout filesystem root; GRF/resource override and independent deployed data acceptance remain open. Own-shop ownership, session self-effect lifetime, PK28/29 companion identity producers/AI, full picker/cursor/lock lifetimes, feeding01A3/022F, mode161/01A9, actor action/dialogue01AA, follow/reset/failure, command68/87, request discovery, PK47 and independent PK48/49/live/deployed gates remain open. No request classification or package status is closed here.
