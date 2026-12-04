# Packet implementation status

**Staged release candidate.** The selected `20080910` services rebuilt from the ordered 18-patch source set. The packaged Windows client loaded Prontera, received both companion snapshots, and acknowledged movement with Qt and MinGW modules loaded from the package. A paired Windows fixture verified guild invitation acceptance and persisted membership against those services. The fresh runs passed 227 application and 484 standalone checks. [Local release inputs](evidence/PK49.01-current-inputs.json) [Live acceptance checklist](evidence/PK49.02-live-acceptance-checklist.md)

**Private chat rooms.** The selected Windows client joined with a full-width password, displayed private room speech, received ownership, removed the former owner, and closed the room. The selected server's compatibility patch bounds the password comparison to the packet field. [Live room evidence](evidence/PK31.04-room-verification.md#live-private-room-on-the-selected-server)

**Auction registration.** The client now defers the staging cancellation for a pre-debit refusal until the replacement map finishes loading. The isolated Windows client verified the fee refusal and sixth-listing refund across a game-mode replacement. The sixth refund also settled after a same-map warp. Reopening Own Sales showed the five accepted listings. [Auction overlap evidence](evidence/PK40.05-selected-verification.md#live-registration-with-intervening-inventory-and-warp)

**Matched character rename and world entry.** The isolated `20100623` Windows client renamed a character, loaded Prontera and received a walk acknowledgment. All four rename packets are classified for that profile. The selected `20080910` roster still lacks rename eligibility. The two remaining unreviewed discovery rows are the login OTP stub. [Rename disposition](evidence/PK48.02-character-rename-and-slot-move-review.md#discovery-disposition-for-the-matched-rename-flow)

**NPC refining.** The selected Windows client kept the refiner's choices visible over Equipment. The equipped weapon and its detail showed +4 after success and +3 after downgrade. Breaking the weapon cleared its equipment slot and closed its detail. The Whitesmith's separate Upgrade Weapon chooser passed cancellation and a successful retry. The Knife reached +1 and one Phracon remained after save. The stock refiner now opens its sparse weapon menu, quotes the fee and completes a safe refine. The costs, refusal and safe refine state were verified on the selected server. The live wire run also verified the stock risk warning, final decline, +8 success and break. Windows crafting verified both Iron cues with effects off and the replacement and suppression rules for Red Potion. [NPC refine evidence](evidence/PK35.02-refine-production-verification.md#live-npc-refine-with-equipped-item-detail)

**Local release evidence.** The `37ede002` Windows candidate reproduced byte for byte and passed isolated world entry, Tip navigation and CP949 arrow rendering, and `/where` with the archived map names before and after a warp. The `a07c85d0` package retains the Command List capture and the `58fbedde` package retains cutin and disguise pickup. The `9d370580` build retains the latest full regression evidence with 230 passing application and 484 passing standalone checks. Twelve numbered steps remain open, including matching deployed acceptance. [Current package evidence](evidence/PK49.04-independent-windows-build.md#windows-candidate-with-archived-map-names) [Deployed checklist](evidence/PK49.02-live-acceptance-checklist.md)

**Equipment inspection.** The isolated server verified privacy changes, permission override, and off-map or offline silence. The Windows player menu displayed the correct owner and one row for the two-handed weapon. The owner's public setting survived reconnect. Deployed acceptance remains open. [Equipment inspection](evidence/PK46.02-map-view-player-equipment-request.md#selected-live-privacy-and-window-acceptance)

**Auto Spell.** The isolated selected server offered Napalm Beat and Fire Bolt. Windows keyboard selection applied level 4 Auto Spell with Fire Bolt at cast level 3. Escape kept the status inactive. Vulkan swapchain readback verified both chooser rows over the world. The physical display and deployed run remain unverified. [Verification](evidence/PK45.03-auto-spell-list.md#selected-server-and-windows-keyboard-verification)

**Character creation.** The isolated Windows chooser showed a duplicate-name refusal, accepted a retry in the same slot, and entered the starting map with the new character. The fresh roster retained the character on return. [Windows creation evidence](evidence/PK44.04-server-integration.md#live-windows-character-creation-and-retry)

**Split-server whispers.** The selected server returned a local refusal before an earlier remote success. The Windows client kept both overlapping results generic and resumed named feedback on the next single request. A 24-byte recipient no longer leaves a request waiting for an acknowledgement. [Whisper result evidence](evidence/PK45.03-whisper-flow.md#split-server-ordering-and-result-ownership)

**GM warp restrictions.** Windows chat verified all four aliases with numeric character IDs. The selected server enforced source and destination map flags and blocked recalls of a detached vendor while allowing the issuer to jump to it. [Live command evidence](evidence/PK46.02-map-gm-shift-gaps.md#numeric-targets-and-map-restrictions)

**NPC target availability.** The isolated Windows client verified contact after leaving and re-entering the server's actor view. Two clients verified that the personal NPC appears only to its owner. Floating scripts retained their ordinary Next and Close actions. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#range-floating-scripts-and-personal-npcs)

**Hidden NPC contact.** The Windows client skips hidden NPCs in the world hit test and restores contact when they return. A placed NPC can disappear while its script dialogue continues to accept Next and Close. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#hidden-and-disabled-placed-npcs)

**NPC dialogue and revival.** The Windows client acknowledges a server-requested NPC Close while dead and suppresses further NPC contact until revival. Same-map save-point recovery now restores the standing pose, contact and movement. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#contact-after-dialogue-closes-on-death)

**NPC contact refusals.** The Windows client displays the selected server's `0291` busy reply when the legacy message table lacks ID 1923. Open storage has a separate silent refusal. Closing storage or clearing the explicit contact block allows the same NPC to open normally. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#explicit-busy-notice)

**NPC dialogue ownership.** A second NPC became clickable after the first dialogue closed in the isolated Windows run. Replay verifies Shift turns and Ctrl sends one contact. The mail-writing guard is tracked under its later RODEX profile. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#active-dialogue-click-modifiers-and-mail-profile)

**NPC contact during progress.** The isolated selected server silently refused the Windows click during NPC progress and opened the dialogue after a later click. Replay verifies that tomb expiry preserves a dead player's world-input lock. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#contact-while-an-npc-is-busy)

**MVP tomb lifecycle.** A normal player kill on the isolated selected server produced the credited killer. The Windows client closed the tomb's open dialogue when the boss respawned and the server removed the tomb. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#selected-subtype-routes-and-mvp-tomb-contact)

**MVP tomb contact.** The fallback marker lets the stock Windows client click a tomb when the sprite is unavailable. The isolated selected server produced the tomb dialogue, and the same marker could be reopened after Close. [NPC contact evidence](evidence/PK46.02-map-npc-contact-request.md#selected-subtype-routes-and-mvp-tomb-contact)

**GM warp and manner commands.** Windows chat invoked all four warp aliases and `/rc`. The selected-server probe verified account and rank boundaries. SQL confirmed the expected coordinates and the one targeted manner change. [Live command evidence](evidence/PK46.02-map-gm-shift-gaps.md#selected-live-warp-and-manner-commands)

**Character checks.** `/check` displays the requested name with the status reply. A silent refusal releases the request after the ordered time reply, allowing a new check. [Character check evidence](evidence/PK46.02-map-gm-novice-adopt-repair-friend-gaps.md#character-check-result-ownership)

**Full-width status.** On the isolated selected server, the stock Windows client showed STR 256 and its separate −7 equipment modifier after a successful upgrade and after returning from the roster. A map status update retains the exact base through capped acknowledgements. [Full-width status evidence](evidence/PK45.03-status-point-cost.md#full-width-base-stats-and-signed-bonuses)

**Status point allocation.** The status controls follow the server's cost and points. Stock Windows verified an upgrade from STR 99 to 100, a zero cost at the cap and one remaining point after logout. A raw burst verified rejection at the cap, with insufficient points and for an invalid stat ID. [Status increase evidence](evidence/PK46.02-map-status-increase-request.md#server-configured-cap-and-live-windows-acceptance)

**Ordinary shop and vending recovery.** The client now releases a silent NPC shop choice or vending browse when the ordered map-time reply arrives. The isolated Windows client recovered from an NPC refusal and reopened the same shop. A paired isolated Windows run verified the vending permission notice, silent refusal during an NPC dialog and a Qt board retry that opened the same quote. Production replay covers overlapping sellers and board removal and reappearance. Matching deployed verification remains open. [NPC transactions](evidence/PK37.09-npc-transactions.md#recovery-after-a-silent-choice-refusal) [Vending browses](evidence/PK37.02-vending-snapshots.md#overlapping-browse-requests)

**Login and character acceptance**. PK48.04 credits the selected sign-in, endpoint choice, and character controls through production loopback. Seven focused checks passed. Explicit roster refresh, slot moves, and the selected 0825 password form now close five routes in the local ledger. Six rows retain selected-profile or service gates. The four rename packets and the server's character-block snapshot pass paired production replay on the eligibility-capable 20100623 roster. The same paired check verifies selected password login, roster refresh and slot moves. [Login and character leaf audit](evidence/PK48.04-login-and-character-leaf-audit.md)

**Final acceptance audit**. PK48.04 recorded all 21 headline findings and the fresh deployment-disabled results, 213 application and 484 standalone checks. The guild and party leaf audit credited the verified local work and removed the stale incoming party leave route. The remaining package audit, two unreviewed login OTP rows, and live acceptance stay open. [Guild and party leaf audit](evidence/PK48.04-guild-and-party-leaf-audit.md)

**Trade and guild contract review**. The selected trade writer and client replay verify failure delivery to both sides of a pending trade with the server distance patch. The selected guild writer and Ref dispatcher agree on `017F` text and ownership. Live checks remain open. [Independent review](evidence/PK48.02-trade-guild-crosscheck.md)

**Skill and character-server contract review**. The selected skill writer and production replay confirm trap visibility and map AID cancellation. The rename patch now clears preparation before a list query can fail. The corrected isolated build compiled both server targets with all three patches present in source. [Contract review](evidence/PK48.02-skill-and-pk44-crosscheck.md)

**Full regression rerun**. The deployment-disabled MinGW application and standalone suites passed 213 and 484 checks after fixture and source-check corrections. Independent contract review and live acceptance remain open. [Regression evidence](evidence/PK48.03-local-regression.md#full-mingw-rerun)

**World entry and native companions**. Four focused MinGW checks passed on the local client candidate. All three isolated 20080910 server targets built and have recorded hashes. OldRO still runs a different executable when launched. A matching running service and authenticated acceptance remain open. [Candidate and scenarios](evidence/PK48.04-world-entry-and-companion-candidate.md)

**Login OTP boundary and server build**. The selected `0ACF` stub returns a constant `0AE3` frame. Production replay verifies that an unsolicited reply returns to sign-in without authentication. The combined SSO, rename, and slot-move patches build together for 20080910. [OTP evidence](evidence/PK44-otp-boundary.md) [Server build](evidence/PK44.04-server-integration.md)

**SSO login framing**. A server patch validates `0825` lengths before authentication and bounds the token copy. Isolated checks passed for fragmentation, coalescing, and invalid lengths. A verified credential issuer and server integration remain open. [Login request contract](contracts/PK44.LOGIN-REQUESTS.md#selected-sso-review)

**Character rename and slot moves**. The original rename exchange is traced through the chooser and login handlers. The selected roster omits rename eligibility. The 20100623 roster enables rename and passes production client replay. The selected slot-move action passes production client replay and an isolated patched-server SQL transaction. [Rename and slot-move review](evidence/PK48.02-character-rename-and-slot-move-review.md)

**Character slot moves**. A server patch bounds the failure reply's slot lookup. The selected writer passed byte-level checks for valid and invalid indices in an isolated probe. The patch still needs integration into an authoritative server release, and the client needs a supported chooser action. [Slot-move contract](contracts/PK44.CHAR-SLOT-MOVE.md)

**Character chooser paging**. A full nine-record selected list projects into the native chooser, navigates locally, and confirms the last slot with `0066` on the same connection. The server can serve optional `09A1` and `099D`, and both rows remain open for a supported client profile. [Character paging reachability review](evidence/PK48.02-character-paging-reachability-review.md)

**Guild speech**. A selected writer probe verified ordinary and maximum-size `017F` frames. Native replay and the Qt group chat fixture verify independent battle-history filters and history export. Live delivery and server permission checks remain open. [Guild evidence](evidence/PK17.04-group-chat-history.md)

**Trade results**. The selected `01F5` result carries the correlated partner's base level and, where applicable, the account code into the exchange window. Both clients on the patched isolated server recovered from a distance refusal and from either side's invitation timeout. Matching deployed verification remains open. [Live distance refusal](evidence/PK48.02-trade-guild-crosscheck.md#live-accept-time-distance-refusal) · [Live trade timeouts](evidence/PK48.02-trade-guild-crosscheck.md#live-outgoing-and-incoming-invitation-timeouts)

**Room membership and ownership**. The selected writers and production replay verify join confirmation, arrival, departure, metadata, and role changes. The replay covers a kicked member and a truncated departure. [Room evidence](evidence/PK09.21-room.md#selected-membership-and-metadata-writers)

**Whisper preferences and room listings**. Selected preference and list writers match the replay. A withdrawal for an unknown room leaves the room cache alone. The selected room listing and result writers pass. [Preference evidence](evidence/PK16.04-verification-boundary.md#selected-whisper-preference-responses) · [Room evidence](evidence/PK09.21-room.md#selected-room-writers-and-withdrawal)

**Stat allocation and command responses**. The client validates the `00BC`–`00BE` lengths and the allocation result byte. Selected source probes and replay also verify the `00C2` and `00CD` responses. [Stat evidence](evidence/PK24.04-resource-and-state-verification.md#selected-allocation-and-summary-writers) · [Command evidence](evidence/PK46.02-gm-player-context.md)

**Status and dialogue packets**. The client bounds `00B0` and `00B1` to eight bytes. The selected writers and production replay verify authoritative resource updates and the `00B4`–`00B7` NPC controls. Isolated live dialogue verified normal controls and reopening after Escape. Next, menu, numeric and string prompt timeouts also let both clients walk and reopen the conversation after Close. [Status evidence](evidence/PK24.04-resource-and-state-verification.md#selected-parameter-writers) · [Live dialogue evidence](evidence/PK25.04-verification-boundary.md#live-scripted-dialogue) · [Live timeout evidence](evidence/PK25.04-verification-boundary.md#live-menu-and-numeric-prompt-timeouts)

**Whispers and broadcasts**. Selected `0097`, `0098` and `009A` pass writer and receive replay. The acknowledgement has no recipient field, so overlapping whisper attribution remains open. [Whisper evidence](evidence/PK16.04-verification-boundary.md#selected-whisper-delivery-and-result) · [Broadcast evidence](evidence/PK45.03-broadcast-chat.md#selected-basic-broadcast-verification)

**Map transitions and actor names**. The client requires the exact `0091` and `0092` frame lengths and a complete `0092` endpoint. Selected writer probes and replay verify both transitions and the `0095` actor-name response. The live two-server case verifies that `0092` reconnects the client to the advertised Izlude service. [Live transfer](evidence/PK48.04-world-entry-and-companion-candidate.md#transfer-between-two-live-map-servers) [Transition evidence](evidence/PK45.03-map-change-receive.md#selected-map-transition-verification) · [Actor name evidence](evidence/PK45.02-actor-name-ack.md#selected-basic-actor-name-verification)

**Character selection and speech**. Ordinary character entry passes replay. The selected chooser sends slot moves with M and Enter and requests a roster refresh with F5. Isolated patched-server checks verified both exchanges. Selected `008D` nearby speech and `008E` self echo pass source and replay checks. [Slot-move contract](contracts/PK44.CHAR-SLOT-MOVE.md#selected-branch-recheck) · [Speech evidence](evidence/PK24.04-resource-and-state-verification.md#selected-legacy-spawn-and-speech-review)

**Login and script packets**. The optional SSO framing patch is verified in the isolated login build. A supported credential issuer and deployed server acceptance remain open. Selected `08B3` and `08D6` writers and production replays pass at the overhead text size and dialogue ownership boundaries. [Login contract](contracts/PK44.LOGIN-REQUESTS.md#selected-sso-review) [Dialog clear evidence](evidence/PK25-clear-dialog.md)

**Later map packet review**. Selected `07E2` cooldown notices and `081D` elemental snapshots pass exact writer and client replay checks. The isolated item reuse run verified the self-only notice, unchanged stock on refusal, and successful retry after expiry. The 26 framing-only rows and three later actor opcodes are inactive for the selected profile. [Map notice evidence](evidence/PK47.04-map-notice-continuation.md#live-item-reuse) · [Elemental evidence](evidence/PK29.03-elemental-snapshot.md)

**Font and legacy packet review**. Selected `02EB` and `02EF` keep the full font word, and the retained reference uses default typography. Preprocessing confirms 152 inactive selected map registrations. [Font evidence](evidence/PK45.03-accept-enter-variants.md#retained-font-presentation-2026-11-22) · [Registry evidence](evidence/PK47.04-legacy-02e2-02f8.md#pk4704-legacy-02f3-0389)

**Normal inventory and storage snapshots**. Selected `02E8` and `02EA` produce the expected frames at full capacity. Production replay and render verify category replacement, inventory slot reuse, and storage lifecycle. Live acceptance remains open. [Snapshot evidence](evidence/PK34.04-snapshot-ui-verification.md#selected-normal-item-writers-2026-11-22)

**Actor actions**. Selected `02E1` resolves both disguise IDs on the attacker's private copy. The installed monster speech table was verified in the archive. The selected `02E2` through `02E5` registrations are inactive. [Action evidence](evidence/PK45.02-actor-action-notify.md#both-actors-disguised-2026-11-22) · [Legacy evidence](evidence/PK47.04-legacy-02e2-02f8.md#pk4704-legacy-02e2-02e5)

**Equipment inspection and privacy**. Selected `02D7` preserves the trade partner and displays each worn item once. The selected `02D9` and `02DA` responses confirm and restore the relevant privacy settings. Live acceptance remains open. [Inspection evidence](evidence/PK45.03-commerce-viewed-equipment.md#selected-equipment-inspection-2026-11-22) · [Privacy evidence](evidence/PK16.04-verification-boundary.md#selected-equipment-and-recall-preferences-2026-11-22)

**Equipment snapshots and binding**. The selected `02D0` and `02D1` writers produce the expected frames at full inventory and storage capacity. The `02D3` binding notice uses the current inventory row. Production replay and render checks passed. [Snapshot evidence](evidence/PK34.04-snapshot-ui-verification.md#selected-equipment-writers-2026-11-22) · [Binding evidence](evidence/PK33.03-equipment-notices.md#selected-02d3-binding-notice-2026-11-22)

**Party invitation preference**. Selected `02C9` restores the server setting and confirms both `02C8` requests. The source probe and production replay pass. Live persistence remains open. [Preference evidence](evidence/PK46.02-party-guild-crosswalk.md#selected-invitation-preference-2026-11-22)

**Incoming party invitations**. Selected `02C6` reaches the invitation window with the server party name and ID. The replay verifies fragmented delivery, offline retry, and the seven-byte `02C7` responses. Live acceptance remains open. [Invitation contract](contracts/PK15.PARTY-ROSTER.md#pk15party-invitation)

**Party invitation results**. Selected `02C5` now reports an active-instance denial in system chat and requires the complete four-byte result. Live acceptance remains open. [Party invitation result contract](contracts/PK15.PARTY-ROSTER.md#pk15party-invite-result)

**Equipment break**. The selected source has no caller for the `02BB` notice. It sends an unequip acknowledgement and equipment snapshot when breaking an item. The retained notice and inventory mutation checks pass. [Equipment evidence](evidence/PK33.03-equipment-notices.md)

**Shortcut snapshot**. Selected `02B9` replaces all 27 slots and preserves the active page. The selected serializer probe and fragmented TCP replay pass. Live persistence across reconnect remains open. [Shortcut snapshot evidence](evidence/PK45.03-shortcut-key-list.md)

**Party loot pickup**. Selected `02B8` now produces a party-item chat notice for a known party member. Production TCP replay verifies fragmented delivery and the next frame. [Party loot contract](contracts/PK15.PARTY-ROSTER.md#pk15party-item-pickup)

**Incremental quest updates**. The source probe and replay verify add, remove, progress and activation replies. A generic objective accepts progress with the selected zero-ID sentinel. An unrelated monster ID leaves the entire update unapplied. [Quest evidence](evidence/PK50.03-quest-incremental.md)

**Quest snapshots**. The socket and packet decoder accept the selected `02B1` and `02B2` writers' full unsigned length. Loopback replay checks both maximum frames. [Quest snapshot evidence](evidence/PK50.02-snapshot-model-boundary.md)

**Legacy map entries `02A6`–`02A9`**. The selected profile retains four fixed lengths with no parsers or emitters. The later variable-length overrides for `02A6` and `02A7` do not apply. [Registry evidence](evidence/PK47.04-cross-stage-legacy.md#pk4704-legacy-02a6-02a9)

**Mercenary status updates**. The source probe and replay verify all 14 selected `02A2` selectors. Deltas require a live, initialized contract. Selected registry entries `02A3` and `02A4` have no parsers or emitters. [Mercenary evidence](evidence/PK29.04-mercenary-refresh.md#selected-02a2-status-parameters) · [Registry evidence](evidence/PK47.04-cross-stage-legacy.md#pk4704-legacy-02a3-02a4)

**Mercenary skill list**. Selected `029D` replaces skills only for the active mercenary. The client recognizes Mind Blaster (`8241`) from the selected server. [Mercenary refresh evidence](evidence/PK29.04-mercenary-refresh.md#selected-029d-skill-list)

**Mercenary initialization**. Selected `029B` preserves unsigned contract expiry in the status window. Replay verifies same-GID refresh and retirement of a replaced C++ controller. [Mercenary refresh evidence](evidence/PK29.04-mercenary-refresh.md)

**Mercenary contract lifecycle**. Live selected-service tests verify the first scroll use, duplicate refusal, and retirement on expiry and mercenary death. The refusal preserves the remaining scroll and the active contract. [Live evidence](evidence/PK48.04-world-entry-and-companion-candidate.md#live-mercenary-hiring-and-duplicate-refusal)

**Rental countdown and expiry**. Selected `0298` warns about the remaining time. Selected `0299` decrements one only if the inventory index still contains the named item. Scheduled expiry then applies the server's full-count `00AF`. [Rental evidence](evidence/PK33.05-rental-expiry.md)

**Historical cart equipment list**. Selected `20080910` emits `02D2`. The retained `0297` route decodes the older 24-byte rows and replaces only cart equipment. [Cart list evidence](evidence/PK45.03-commerce-cart-item-lists.md)

**Boss-map and read-book packets**. Isolated Convex Mirror runs verified all four `0293` packet types, including marker removal on defeat and restoration after respawn. An isolated script sent two `0294` frames, and the client consumed both without opening a book window or losing the following dialogue text. [Live boss-map evidence](evidence/PK47.04-boss-map-info.md#live-convex-mirror) · [Live book evidence](evidence/PK47.04-map-notice-continuation.md#live-book-notifications)

**Character rename and localized notices**. The selected chooser record lacks rename eligibility, so the client workflow remains open. Selected `0291` source and replay confirm that mercenary expiry and death notices retire the contract while a party notice preserves it. [Rename contract](contracts/PK44.CHAR-RENAME.md) · [Notice evidence](evidence/PK29-localized-system-notice.md)

**NPC ShowEFST update**. Selected `028A` carries an aura gate and an OPT3 update. The actor's existing OPTION controls effect concealment. The source probe and client replay cover field boundaries and ownership. [ShowEFST evidence](evidence/PK45.03-npc-show-effect-update.md)

**Map account echo and acceptance**. Selected `0283` precedes character authentication and `02EB` accepts the client. Production reconnect replay verifies a partial echo followed by coalesced acceptance and preserves the incoming mode's first packet. [World-entry evidence](evidence/PK10.02-0283-transition-boundary.md#selected-producer-and-coalesced-reconnect-verification)

**Mail return and missing-read replies**. Selected `0274` settles the matching return or missing read. Invalid result values preserve pending ownership. The character service still deletes the original before saving the returned mail. [Return evidence](evidence/PK32.04-mail-removal-compose-verification.md#selected-0274-return-and-missing-read-results)

**Mailbox open and close**. Selected `0260` opens the inbox and queues a refresh if a draft or staged attachment is active. The compatible close cancels the queued refresh. [Inbox window evidence](evidence/PK32.02-mail-inbox-verification.md#selected-0260-inbox-window-review)

**Cooking list and choice**. The selected `025A` producer and `025B` parser match the bounded client replay for list contents, choice, and cancel. Live recipe acceptance remains open. [Cooking evidence](evidence/PK35.04-cooking-verification.md)

**Map opcodes `0258` and `0259`**. The selected registry retains their lengths with null parsers. No selected sender or client handler was found. Historical direction and purpose remain open. [Registry evidence](evidence/PK47.04-cross-stage-legacy.md#pk4704-legacy-0258-0259)

**Mail deletion replies**. Selected `0257` settles the matching deletion on success or refusal. The client releases pending removal when the inbox snapshot drops its message. The selected map service still drops character-service deletion failures. [Deletion evidence](evidence/PK32.04-mail-removal-compose-verification.md#selected-0257-deletion-results)

**Mail attachment staging**. Selected `0255` accepts success and refusal for the pending slot. Replay verifies that an out-of-range result preserves the request. The selected server sends an inventory increment when clearing an unconsumed reservation. [Staging evidence](evidence/PK32.04-mail-removal-compose-verification.md)

**Star Gladiator Feeling confirmation**. Selected `0253` prompts for an unregistered sun, moon or star slot. `0254` confirms the pending slot. The source probe and focused client replay passed. [Special skill evidence](evidence/PK26.04-verification.md)

**Mail arrival notifications**. Selected `024A` distinguishes positive-ID arrivals from zero-ID unread updates. Replay verifies alert and refresh deduplication across an unread update. Live delivery and the selected server unread-delete null-string edge remain open. [Mail inbox evidence](evidence/PK32.02-mail-inbox-verification.md)

**Mail send result**. Selected `0249` carries a boolean result. The client keeps the pending composer and attachment state intact if a result falls outside that format. [Send-result evidence](evidence/PK32.04-mail-removal-compose-verification.md)

**Mail attachment claims**. Selected `0245` sends one receipt per delivered component. The client resumes deferred readback after an earlier read clears and keeps incomplete claims tied to their message. [Attachment claim contract](contracts/PK32.03-LEGACY-MAIL-CLAIM.md)

**Mail inbox and detail**. Selected `0240` and `0242` verify the inbox and read flow. An inbox refresh now releases an ordinary pending read when it removes that message. [Mail inbox contract](contracts/PK32.02-LEGACY-MAIL-INBOX.md)

**Homunculus skill upgrades**. The matching `0239` result updates the companion row. The client waits for `022E` before allowing another upgrade and keeps the player's upgrade request separate. [Homunculus skill contract](contracts/PK28.HOMUNCULUS-SKILLS.md)

**Homunculus status and feeding**. Selected `022E`, `022F`, and `0230` match the source layouts. The client scopes status deltas to the active homunculus, and TCP replay verifies the feeding sequence. [Homunculus status contract](contracts/PK28.HOMUNCULUS-STATUS.md)

**Actor walking compatibility**. The selected server emits `02EC`. The retained 65-byte `022C` route keeps the full weapon value and current facing. [Walking source probe and TCP replay](evidence/PK45.03-actor-walking-decoder.md)

**Actor spawn without font**. The selected server uses `02EE` and `02ED`. The retained `022A` and `022B` decoders now preserve 32-bit weapon values, and TCP replay verifies both boundaries. [Source layout and replay evidence](evidence/PK45.03-actor-nofont-022a-022b.md)

**Weapon refine**. Selected `0221` offers and `0223` results match the replay. A failed refine now shows a distinct message when the bundled table repeats the success text. Inventory updates still come from the authoritative packets. [Weapon-refine contract](contracts/PK35.02-WEAPON-REFINE.md)

**Adoption rejection**. Selected `0216` reports three eligibility failures to the first parent. Replay verifies the messages, full-width unknown codes, and isolation from a separate consent prompt. [Adoption rejection evidence](evidence/PK45.03-adoption-result-0216.md)

**Skill messages**. Selected `0215` displays eleven Gospel and Full Strip notices. Replay verifies their text and confirms that ignored IDs preserve the next packet boundary. [Skill message evidence](evidence/PK45.03-skill-message.md)

**GM status summary**. Selected `0214` sends the inspected stats to the authorized requester. Production replay verifies the five chat lines and unchanged local stats. [GM status summary contract](contracts/PK24.GM-STATUS-SUMMARY.md)

**Star skill results**. The selected `020E` producer emits six result values in the 32-byte frame. The client waits past the historical 24-byte boundary and processes the following Feeling confirmation separately. [Star skill evidence](evidence/PK45.03-star-skill-020e.md)

**Friend removal**. Selected `020A` removes the matching account and character pair. An open confirmation now checks that the friend is still in the roster before sending. [Friend removal contract](contracts/PK16.FRIEND-REMOVAL.md)

**Friend invitations**. A delayed `0209` updates its own roster entry while the newer `0207` prompt stays actionable. Selected-source checks cover reciprocal success, decline and both capacity failures. [Friend invitation contract](contracts/PK16.FRIEND-INVITATION.md)

**Divorce notice**. Selected `0205` delivers the other spouse's name to each participant when both sessions are on the map server. Replay verifies that only a matching divorce clears the pending recall name. [Divorce source and replay evidence](evidence/PK45.03-divorce-0205.md)

**Friend presence**. Selected `0201` replaces the roster before `0206` applies presence to matching rows. The client now shows localized login and logout notices when `/loginout` is enabled. [Friend presence contract](contracts/PK16.FRIEND-PRESENCE.md)

**Item repair**. The selected `01FC` offer and `01FE` result agree with the client replay. A result leaves the repairer's inventory alone when the same slot belongs to the owner. The owner receives the equipment refresh before the success notice. [Item repair contract](contracts/PK35.03-ITEM-REPAIR.md)

**Guild snapshots and adoption routing**. The selected source leaves legacy `016D` unused and the client replays coalesced snapshots. Selected `01F6` uses the implemented consent flow. Historical `01F8` has only a size registration in the selected source. [Guild snapshot contract](contracts/PK12.GUILD-PRESENCE-SNAPSHOT.md) · [Adoption contract](contracts/PK30.ADOPTION-INVITE.md)

**Guild member presence**. Selected `01F2` updates the roster and clears the member's marker on logout. The client now shows known-name notices when `/loginout` is enabled. [Guild member presence contract](contracts/PK06.GUILD-MEMBER-LOGIN.md)

**Legacy sign-in notice**. `01F1` has no outbound producer in the selected server source. Client replay verifies framing, handshake reset, native dialog text, and preservation of the reason on the sign-in screen. [Legacy sign-in notice contract](contracts/PK45.03.LOGIN-NOTIFY-ERROR.md)

**Guild departure**. Selected leave and expulsion show the named notice and supplied reason to other guild members. Local departure clears the guild window, skill state, and markers. Live acceptance remains open. [Guild departure contract](contracts/PK12.GUILD-DEPARTURE.md)

**Party roster**. Selected `01E9` applies independent loot flags and `00FB` replaces membership. Replay verifies that cached HP and markers stay with the matching account and character. The selected server uses `01E9` for member updates. [Party roster contract](contracts/PK15.PARTY-ROSTER.md)

**Skill damage presentation**. Selected `01DE` animation-only notifications skip the damage number while ordinary signed feedback and divided hits still display. The emitter probe and production replay cover the payload and queued delivery. [Skill receive contract](contracts/PK23.SKILL-RECEIVE.md)

**Actor appearance**. Selected `01D7` preserves the weapon and shield pair and applies shoe look to known remote PCs only. The primary renderer does not draw equipment shoes. Scripted costume reset leaves this client's headgear intact. [Actor look contract](contracts/PK24.ACTOR-LOOK.md)

**NPC string prompt**. Selected `01D4` checks that a nonzero NPC is registered before changing dialogue state. Replay verifies hidden NPC announcement, retry and reply bytes, and prompt retirement when its NPC vanishes. Live script acceptance remains open. [NPC string prompt contract](contracts/PK25.NPC-STRING-PROMPT.md)

**Server sound**. Selected `01D3` framing, repeat cadence and stop are verified. Repeats resolve local aliases and wait correctly across clock rollover. Map exit clears the schedule. Live sound playback remains open. [Server sound contract](contracts/PK45.03-SERVER-SOUND.md)

**Blade Stop pairs**. Selected `01D1` releases the original pose and freeze when the server reverses the IDs. Cursed Circle target expiry through `0196` releases only the tagged pair. Replay covers overlapping holds, player and NPC casters, death, vanish, and independent ShowEFST state. Live playback remains open. [Blade Stop contract](contracts/PK45.03-BLADE-STOP.md)

**Combo delay**. Selected `01D2` sets a relative deadline for the actor and supplies the duration to skill 272. Replay covers account aliases, actor removal and map exit. Live playback and the shared animation expiration check at system-clock rollover remain open. [Combo-delay contract](contracts/PK45.03-COMBO-DELAY.md)

**Spirit counts**. Selected `01D0` updates the actor's CHOOKGI orbs and clears them at zero. The production replay verifies job selection and replacement. The selected server has no `01E1` producer. Live playback remains open. [Spirit-count contract](contracts/PK24.SPIRIT-COUNT.md)

**Devotion links**. Selected `01CF` replaces effect 232 ribbons per devoter, preserves complete actor IDs, and retires a ribbon when either endpoint vanishes. Replay covers replacement after death and actor ID reuse. Live player and mercenary visual acceptance remains open. [Devotion contract](contracts/PK45.03-DEVOTION.md)

**Direct effects**. Selected `01F3` launches actor effects, and `0284` also displays a number. Replay covers both selected heal visuals and the green number while preserving authoritative HP/SP updates. The legacy self-only recovery codes use the session baseline and 32-bit wraparound. [Direct-effect contract](contracts/PK24.DIRECT-EFFECTS.md)

**Effect notifications**. Selected `019B` now plays refining and pharmacy feedback through the actor effect launcher. Replay verifies all nine visual mappings and limits local duplicate suppression to level-ups. [Effect notification contract](contracts/PK45.03-NOTIFY-EFFECT.md)

**Name replies**. Selected `0194` resolves character IDs for item producer names. Selected `0195` resolves actor names and affiliations, including the pending self-disguise lookup. Replay verifies that removal clears cached actor identity and that a late reply leaves it cleared. [Character-name contract](contracts/PK45.CHARACTER-NAME.md) [Actor-name contract](contracts/PK45.02-ACTOR-NAME.md)

**Talkie Box**. Selected `0191` frames are verified through the production router and Qt renderer. The label survives the trap appearance change and disappears at expiry or removal. The selected frame requires a nonzero skill-unit ID and accepts up to 80 bounded text bytes. [Talkbox contract](contracts/PK45.03-TALKBOX.md)

**Resurrection**. `0148` restores the actor's standing pose and pick eligibility. A known actor's resurrection releases the item acknowledgment, and self revival clears local death flags and retires the recovery option. Production replay covers the follow-up observer spawn. [Resurrection contract](contracts/PK45.03-RESURRECTION.md)

**NPC images**. The `01B3` cutin is verified through the real packet router and Qt image provider. The renderer covers the five placements, moving and closing the centered windows, fallback and missing BMPs, filename replacement, and explicit clear. [Cutin contract](contracts/PK45.03-CUTIN.md)

**Recovery**. Selected `013D` HP/SP recovery is verified under the signed-delta contract. The replay includes a synthetic AP-type frame and checks that it leaves legacy vitals and feedback untouched. The selected cutin emitter uses `01B3`, and historical `0145` is inactive. [Recovery evidence](evidence/PK45.03-recovery-notification.md) [Cutin profile evidence](evidence/PK45.03-show-image.md)

**Ammunition results**. `013B` now uses the localized normal chat route and opens chat for failures. Production replay verifies the class-specific notices, Ninja silence, and the `013C` inventory update before the success notice. [Ammunition result contract](contracts/PK45.03-ACTION-FAILURE.md)

**Attack chase**. `0139` corrects both positions for an active chase, and `013A` preserves the weapon range across target changes. Production replay captures the resulting movement and attack sends. Live diagonal and moving-target behavior remains open. [Distance hint evidence](evidence/PK45.03-attack-distance-hint.md) [Attack range evidence](evidence/PK45.03-attack-chase-range.md)

**Vending failure**. Selected `0110` clears the setup the server consumed. A fresh `012D` permits a new shop-open request, and legacy `0138` leaves the current shop intact. [Vending evidence](evidence/PK45.03-commerce-vending-shop-lifecycle.md#selected-vending-failure-verification)

**Cart lists**. Legacy `0123` now stores its wear word as the reference client did. Selected `02E9` keeps the server's allowed equip mask. Replay covers both normal and equipment formats in each profile. [Cart list evidence](evidence/PK45.03-commerce-cart-item-lists.md#cart-field-and-compatibility-verification)

**Storage close**. An empty `00F2` refresh clears the old rows and dismisses prompts that need those rows. Selected `00F8` closes storage and clears its state. Replay covers fragmented close and empty reopen. [Storage evidence](evidence/PK45.03-storage-lifecycle.md#selected-storage-close-verification)

**Trade invitations**. The selected server uses `01F4`. Replay verifies inviter identity, base-level prompt data, `/notrade` decline and the legacy name-only `00E5` route. [Trade invitation evidence](evidence/PK45.03-commerce-trade-lifecycle.md#selected-trade-invitation-verification)

**Return to character selection**. Production replay verifies that an accepted `00B3` cleans up the map connection, queues login, and reconnects to the saved character server through login initialization. [Character-select evidence](evidence/PK45.03-return-character-select-ack.md#production-verification)

**Actor state change**. Selected `0229` updates the existing actor, handles the local disguise pair, and closes the cart when its option disappears. `0119` remains a legacy receive path. [State change evidence](evidence/PK45.03-actor-state-change.md#production-verification)

**Actor action notifications**. `02E1` replay verifies damage and hit reactions, disguise routing, the local pet attack reaction, and remote monster speech using an authored table. The local deployment lacks the monster speech table at the supported paths. Live presentation remains open. [Action notification evidence](evidence/PK45.02-actor-action-notify.md#remote-monster-attack-speech)

**Emotion acknowledgment**. Selected `00C0` accepts IDs 0 through 87. The seven IDs beyond the reference action table use its action-0 fallback. A local reply clears the pending request. [Emotion evidence](evidence/PK45.03-emotion-request-ack.md#offline-verification)

**Actor direction**. Selected `009C` updates body and head facing for established actors, including a disguised self copy. Direction replies for unknown actors leave presence unchanged. [Direction verification](evidence/PK45.03-actor-direction.md#production-direction-verification)

**Self movement and correction**. `0087` uses the current world actor's ID, and `0088` stops a path even at its source cell. `01FF` relocates the actor while preserving the path, pose, and pending acknowledgement. Replay covers tick rollover, standalone slide, disguised self copies, and slide followed by correction. [Movement replay](evidence/PK45.03-actor-position-correction.md#production-movement-replay)

**Actor spawn and idle appearance**. `02ED` and `02EE` now apply the complete weapon look and preserve an existing shield. Selected `0078` reads its fixed idle layout and guild flag emblem. Selected `007C` applies the spawn size bytes. Replay verifies appearance, posture, position, actor identity, removal and re-entry. [Spawn and idle evidence](evidence/PK45.02-server-spawn-20080910-font-pair.md#production-verification)

**Actor walking and removal**. Selected `02EC` walking now applies the complete weapon look and preserves the shield and facing. Production replay verifies the timed path, all selected `0080` reasons, and re-entry with the same GID. Logout and teleport launch distinct effects at the departing actor's position. [Walking replay](evidence/PK45.02-server-walking-20080910.md#production-verification) [Removal evidence](evidence/PK45.02-actor-vanish.md#production-removal-checks)

**Server time synchronization**. PK45.03 verifies the selected `0089` request and `007F` reply locally. Clock and request cadence comparisons survive rollover. A delayed reply cannot use a newer request's timestamp as its ping sample. [Server time evidence](evidence/PK45.03-server-time-notification.md#selected-production-exchange)

**Local character font**. PK45.03 captures the full font value from selected map acceptance and local font notifications. New character selection resets it, and a legacy map reply preserves the current character's value. Speech styling remains open. [Accept-enter evidence](evidence/PK45.03-accept-enter-variants.md#selected-02eb-font)

**World-entry failures**. During map authentication, the client shows a dialog for refusals, a bad account echo, a broken connection, and a timeout. `0081` distinguishes an unavailable map service from a previous session still online. [World-entry evidence](evidence/PK05.05-world-entry.md#visible-map-authentication-failures)

**Character-list variants**. The selected `20080910` server leaves `082D`, `0840`, `0841`, and `09A0` inactive. `0841` is registered with a disabled handler body. The unguarded `09A1` and `099D` still need a verified client path. [Character-list contract](contracts/PK44.CHAR-LIST-ENTRY.md#later-and-paged-variants)

**Login and character disconnects**. PK44.04 verifies that `0081` closes the connection, displays the reason, and returns to sign-in. The character-server duplicate-session kick now has a specific message. [Disconnect contract](contracts/PK44.LOGIN-REPLIES.md#0x0081-sc_notify_ban-s2c-login-and-character-stages)

**Character deletion**. The isolated Windows client verified immediate email refusal, cancellation, successful deletion, and refresh after entering the world on a surviving character. The scheduled path has isolated Windows coverage for reservation, cancellation and confirmation. Independent review and deployed acceptance remain open. [Immediate deletion](evidence/PK46.03-character-delete-selected-replay.md#selected-windows-immediate-deletion) [Scheduled deletion](evidence/PK46.03-scheduled-deletion-controls.md#windows-chooser-and-native-dialog)

**Character creation**. PK44.04 verifies selected `006D` and `006E` locally. Creation success focuses the new character, and refusal keeps the attempted slot available for retry. Continue with the immediate deletion replies. [Creation success](evidence/PK44.04-character-record-conversion.md#character-creation-success) [Creation refusal](evidence/PK44.04-character-create-refusal.md#native-refusal-and-same-slot-retry)

**Login and character handoff**. PK44.04 verifies `0069`, `006A`, `006B`, `006C` and `0071` locally. Character-server denial returns to sign-in with its reason, and map entry uses the advertised endpoint after validating the reply. Continue with character-creation replies. [Character refusal](evidence/PK44.04-character-refusal.md#native-refusal-and-retry) [Map handoff](evidence/PK44.04-zone-notification.md#map-connection-and-wait-state)

**Party-booking review**. PK43.04 verifies the selected registration result through production command replay and Qt transcript checks. The selected delete sends no reply. Live acceptance and independent review remain open. Continue local review at PK44.04. [Booking verification](evidence/PK43.04-booking-self-review.md#selected-registry-and-result-ownership)

**Instance review**. Replay verifies that a differently named active `02CD` reopens a hidden window. In the isolated two-player test, `02CF` removed the leader's personal instance while the last snapshot named the surviving party instance. Destroy remains gated until the exchange can bind the confirmed runtime ID. [Instance verification](evidence/PK42.04-instance-target-ownership.md#live-force-command-target-mismatch)

**Battleground review**. PK41.04 verifies all five selected receives locally, including visible team chat and scores, camp rendering, minimap markers and teammate HP. Live acceptance and independent review remain open. Continue local review at PK42.04. [Battleground evidence](evidence/PK41.04-selected-battleground-verification.md#selected-receive-sources-and-presentation)

**Auction and cash-shop review**. PK40.05 verifies all seven selected rows locally. The isolated patched server also verified auction registration, staging cancellation, insufficient-fee restoration, bidding, seller stop, the asynchronous registration refund, and the Cash and Kafra Points split. Matching deployed verification remains open. [Auction verification](evidence/PK40.05-selected-verification.md) [Cash-shop verification](evidence/PK40.03-npc-cash-shop.md#live-cash-and-kafra-points-split)

**MVP, ranking, PvP and manner review**. PK39.04 verifies all 16 selected receives locally. Qt covers the chat notices, and replay covers the account-keyed MVP effect, PvP badge, actor honor and colored speech routing. Live checks and independent review remain open. Continue local review at PK40.05. [Verification evidence](evidence/PK39.04-selected-verification.md#pvp-and-manner-receipts)

**Item-action review**. PK38.04 verifies all 17 selected receipts locally. Qt covers identification and composition results and both special-item announcements. Deployed and live item-action checks remain open. [Item-action evidence](evidence/PK38.04-item-action-verification.md#identification-composition-and-special-announcements)

**Aggregate commerce review**. PK37.04 verifies all 24 selected receipt rows across cart, NPC shops, trade and vending. Live commerce and independent review remain open. [Review evidence](evidence/PK37.04-commerce-review.md#vending-owner-and-buyer-lifecycle)

**Commerce checks**. The full commerce runner passes standalone protocol checks, nine Vulkan scenes and eight application input scenes with loopback packet verification. Live commerce remains open. [Verification](evidence/PK37.01-cart-transfer-results.md#build-and-verification)

**Vending browse**. PK37.02 permits one unanswered browse per seller and keeps other vendors available. Delayed or malformed stock cannot replace the current quote. Live vending remains open. [Browse evidence](evidence/PK37.02-vending-snapshots.md#overlapping-browse-requests)

**NPC choice recovery**. PK37.02 makes Escape release an unanswered shop choice and its interaction lock. Native and Qt key routing use the existing local shop cancellation. [NPC choice recovery](evidence/PK37.02-npc-choice-recovery.md)

**Commerce contract**. PK37.01 links all 41 primary discovery rows to the selected NPC shop, cart, vending and trade contracts. An invalid zero-ID shop choice now preserves the pending or active shop. Service outcomes and independent review remain open. [Commerce contract](evidence/PK37.01-commerce-contract.md)

**Trade**. PK37.03 classifies the selected `00F1` undo emitter as inactive and verifies that the client drains the frame without changing a pending trade. The selected offer, lock, cancellation and completion packets are linked to their source evidence. [Trade results](evidence/PK37.03-trade-cancellation.md#pk3703-trade-results)

**Vending**. PK37.02 binds Buy to the quote shown on screen and rejects stale actions after a replacement arrives. The discovery ledger links the selected board, quote and sale packets to the source trace. Live multi-client outcomes remain open. [Vending evidence](evidence/PK37.02-vending-snapshots.md#pk3702-vending-transactions)

**Cart transfers**. PK37.01 verifies all four selected transfer requests and their reply sequences in packet replay. Native storage stack and single-item drags to the Qt cart and the reverse Qt drag emit the expected requests. Live service outcomes remain open. [Cart transfer evidence](evidence/PK37.01-cart-transfer-results.md)

**Crafting**. PK35.05 verifies the selected refine, production, repair and cooking flows together in replay and native and Qt UI checks. Live crafting, installed skin comparison and independent review remain open. [Aggregate evidence](evidence/PK35.05-crafting-verification.md)

**Full snapshots**. PK34.04 verifies inventory input and rendered state after category replacement. A reused slot releases stale click and drag references. Live and independent verification remain open. [Snapshot UI evidence](evidence/PK34.04-snapshot-ui-verification.md)

**Equipment lifecycle**. PK33.04 verifies rental, binding and damage notices in replay and rendered chat, followed by authoritative unequip and equipment snapshot updates. Live and independent review remain open. [Lifecycle evidence](evidence/PK33.04-equipment-lifecycle-verification.md)

**Legacy mail**. PK32.05 verifies the selected request and receipt inventory through packet replay, rendered inbox input and local application composer input. Live character-service delivery and independent review remain open. [Aggregate evidence](evidence/PK32.05-mail-verification.md)

**Player chat rooms**. PK31.04 reviews the selected request and receipt layouts and verifies room entry, settings, member actions and window lifetime in production replay and rendered chat checks. Selected live-server acceptance and independent review remain open. [Evidence](evidence/PK31.04-room-verification.md)

**Selected map request inventory**. PK46.02 classifies all 177 rows as 176 C2S requests and one inactive registration. The last requests traced were GM player kick and manner adjustment. Live outcomes, additional profiles, and PK46 self-review remain open. [Evidence](evidence/PK46.02-gm-player-context.md)

**Quest journal**. PK50.02 receives character quest membership and mission details with atomic validation. PK50.03 applies incremental updates and opens the journal with Q or the Quest button in Basic Info in native and Qt gameplay. Installed-skin and live verification remain open. [Quest updates and UI evidence](evidence/PK50.03-quest-incremental.md)

**Battleground chat**. PK41.03 verifies the command, selected send and receive paths, autosave and same-map reset in replay. Paired Windows clients verify team delivery, opposing-team exclusion, ignored-sender suppression, and the same-map leave notice and end of team delivery. Target deployment acceptance remains open. [Evidence](evidence/PK41.03-battleground-chat.md#live-ignored-speech-and-same-map-departure)

**Battleground state**. PK41.02 receives camp identity, scores, team HP and teammate minimap markers. The shared world renderer queues the original opposing-camp bitmap. Installed-client capture and live acceptance remain open. [Evidence](evidence/PK41.02-battleground-state.md)

**Storage password packets**. PK36.01 records the registered layouts and classifies the challenge flow as inactive in the selected server source. PK46 and PK47 carry that finding while review of other profiles remains open. [Evidence](evidence/PK36.01-storage-password-applicability.md)

**Relationship packets**. PK30.04 replays the job and skill updates after adoption and verifies both candidate prompts and parent-menu eligibility in native and Qt. Selected live adoption, wedding, partner recall, and divorce passed. PK48.04 owns independent review. [Evidence](evidence/PK30.01-relationship-wire.md)

**Social packets**. PK16.04 reviews the selected privacy and social paths and verifies equipment lookup refusal. PK34 validates and replaces friend snapshots atomically. Independent review and live verification remain open. [Verification evidence](evidence/PK16.04-verification-boundary.md)

**Privacy configuration**. PK16.02 wires the equipment control and privacy commands to selected server-confirmed settings. PK16.03 still owns the social packet audit. [Evidence](evidence/PK16.01-privacy-wire.md)

**Companion input and movement**. PK28.04 and PK29.04 route Alt+right to the homunculus and Alt+left to the mercenary. Replay verifies independent orders and cancellation, recovery from stalled pursuit, and paced follow during an attack animation. The isolated selected services confirm independent companion orders in Prontera and after both same-server and inter-server transfers to Izlude. Input through the installed client remains open. [Replay evidence](evidence/PK28-PK29-native-companion-ai.md) [Live evidence](evidence/PK48.04-world-entry-and-companion-candidate.md#live-companion-reset-on-transfer)

**Native companion lifecycle orders**. PK28.04 and PK29.04 cover order cleanup on death, vaporize, deletion, identity replacement, and same-map reuse. Same-GID mercenary refresh preserves orders. Visibility removal clears the retired controller's selection and preserves the owner status. A click before the actor appears leaves selection unchanged. The isolated selected server confirms that Mina can be dismissed while Lif stays active. [Replay evidence](evidence/PK28-PK29-native-companion-ai.md) [Live evidence](evidence/PK48.04-world-entry-and-companion-candidate.md#live-feed-and-dismissal)

**Companion skill approach recovery**. PK28.04 and PK29.04 verify stalled actor and ground approaches, movement progress, and the release of a reserved cast after a failed approach. The isolated selected server confirms Healing Touch and Double Strafe. Replay covers the stalled-approach branches, and the live Izlude transfer covers queued-order cleanup. [Replay evidence](evidence/PK28-PK29-native-companion-ai.md) [Live evidence](evidence/PK48.04-world-entry-and-companion-candidate.md#live-skill-effects)

**Native companion targeting**. PK28.04 and PK29.04 verify that an aggressive homunculus and a mercenary defending its owner pick living targets when a closer corpse is present. Six focused application checks and 473 standalone checks passed. Movement failure recovery and live verification remain open. [Evidence](evidence/PK28-PK29-native-companion-ai.md)

**Companion skill use levels**. PK28.04 verifies level controls, family-specific saved levels, SP cost, and cast and drag payloads. The production replay, native/Qt render fixture, 473 standalone checks, and Qt lint passed. [Evidence](evidence/PK28-companion-skill-lists.md)

**Companion list skin**. PK28.04 verifies the frame, Mini button, scrollbar, and resize grip with paired native and Qt captures using synthetic bitmap fixtures. The production packet replay also passed. The installed Basic Skin comparison matched archive samples in both renderers for each family’s status buttons, list frame, scrollbar, and resize grip. Physical modifier verification remains open. [Installed skin evidence](evidence/PK48.04-world-entry-and-companion-candidate.md#installed-basic-skin-companion-windows) [Evidence](evidence/PK28-companion-skill-lists.md)

**Companion skill list resizing**. PK28.04 verifies resize snapping, visible row updates, and independent geometry restore. Six focused application checks, 473 standalone checks, and Qt lint passed. [Evidence](evidence/PK28-companion-skill-lists.md)

**Companion window captions and placement**. PK28.04 uses the selected message entries and restores separate positions for both families. Six focused application checks and 473 standalone checks passed. Layout modes, scrollbar parity, and live UI verification remain open. [Evidence](evidence/PK28-companion-skill-lists.md)

**Companion windows on map transition**. PK28.04 replay verifies that same-map reuse closes both companion families' controls, clears learned rows and actor jobs, and cancels a companion skill drag. Six focused application checks and 473 standalone checks passed. [Evidence](evidence/PK28.03-companion-map-reset.md)

**Mercenary identity refresh**. PK29.04 verifies same-GID refresh, replacement cleanup, and job resolution after identity. Six focused application checks and 473 standalone checks passed. [Evidence](evidence/PK29.04-mercenary-refresh.md)

**Selected elemental lifecycle (2026-11-13)**. PK29.03 replay covers the `081D` snapshot, type `0x0A` spawn and movement, ordinary visibility removal, and snapshot retirement on owner death and map reset. Six focused application checks and 473 standalone checks passed. [Evidence](evidence/PK29.03-elemental-snapshot.md)

**Native companion attack cancellation (2026-11-13)**. PK28.04 replay verifies manual attack and cancellation for both companion families. Six focused application checks and 473 standalone checks passed. The main replay also passed two consecutive reruns. [Evidence](evidence/PK28-companion-actor-targets.md)

**Native companion cast progress (2026-11-13)**. PK28.03 replay verifies busy-animation retention for actor and ground skills and the mercenary ground approach within the legacy move limit. Six focused application checks and 473 standalone checks passed. Live validation and long approaches remain open. [Evidence](evidence/PK28-companion-ground-targets.md)

**Native companion skills (2026-11-13)**. PK28.03 and PK29.02 replay cover immediate and reserved actor commands, owner-targeted mercenary support skills 8238–8240, and an in-range mercenary ground skill. Six focused application checks and 473 standalone checks passed. Out-of-range casts and live validation remain open. [Actor evidence](evidence/PK28-pending-companion-actor-skills.md) and [ground evidence](evidence/PK28-companion-ground-targets.md)

**Native companion checkpoint (2026-11-13)**. PK29.02 replay covers contract retirement and selected `029B` and `02A2` stat updates. Reserved ground orders preserve the current target. Six focused application checks and 473 standalone checks passed. Native pending skill dispatch and live contract verification remain open. [Evidence](evidence/PK29.02-mercenary-contract-end.md)

**Selected map property verification (2026-11-11)**. PK19 covers the active `0199` and `01D6` layouts, world lifetime, gameplay rules, and recovery and siege presentation. The `02E7` compatibility receiver has synthetic replay, and the newer `099B` layout is inactive for the selected profile. Independent review and live verification remain open. [Evidence](evidence/PK19.04-map-properties-verification.md)

**Standing resurrection render checkpoint (2026-11-11)**. Native bitmap and Qt captures show the recovery choice for an eligible character. The event PvP packet removes the row from both menus. All 165 application and 473 standalone checks passed. [Evidence](evidence/PK19-recovery-menu-rendering.md)

**Native siege emblem checkpoint (2026-11-11)**. Vulkan captures verified the downloaded and legacy graffiti badges, with no emblem pixels outside siege, during concealment, or for a mismatched version. [Evidence](evidence/PK19-siege-emblem-native-verification.md)

**Previous siege actor emblem checkpoint (2026-11-11)**. The actor packet and concealment paths control siege emblem eligibility. Production lifecycle replay passed. [Evidence](evidence/PK19-siege-actor-emblems.md)

**Standing resurrection action checkpoint (2026-11-11)**. The dead-player menu now offers item 7621 recovery in eligible maps and sends the selected two-byte request. Packet and Qt state replay passed. Live recovery and rendered menu acceptance remain open. [Evidence](evidence/PK19-standing-resurrection.md)

**Map property lifetime checkpoint (2026-11-11)**. Real game-mode entry resets the four world rule flags. Loaded same-map reuse retains them, and session values follow their packet handlers. [Evidence](evidence/PK19-map-property-lifetime.md)

**Dynamic map cell native verification (2026-11-11)**. Vulkan captures on installed Prontera assets verified that `0192` removes the hover highlight on a blocked cell and restores it when the cell is walkable. Production pathfinding and lifecycle replay passed. Independent PK48 and live server checks remain pending. [Evidence](evidence/PK18.04-map-cell-native-verification.md)

**Dynamic map cell loading checkpoint (2026-11-11)**. Matching `0192` updates are retained until GAT binding. Reuse retains the world state, and mode replacement starts a fresh terrain bootstrap. [Evidence](evidence/PK18.03-map-cell-loading.md)

**Dynamic map cell implementation checkpoint (2026-11-11)**. In a loaded world, `0192` now updates the effective GAT type used by movement, skill approach and the hover renderer. Early updates and rendered acceptance remain open. [Evidence](evidence/PK18.02-dynamic-map-cell-updates.md)

**Dynamic map cell source checkpoint (2026-11-11)**. PK18.01 establishes the selected `0192` layout, GAT type mapping, Ice Wall lifecycle, and the collision and hover consumers for implementation. [Evidence](evidence/PK18.01-dynamic-map-cell-scope.md)

**Current map property checkpoint (2026-11-11)**. The variable `02E7` receiver now applies bounded updates to the map property table. The selected server source registers the frame, and the receiver is verified with synthetic replay. [Evidence](evidence/PK19-map-property-row-updates.md)

**Previous map property checkpoint (2026-11-11)**. The legacy `0199` and `01D6` receivers now apply map state and the original ally gates feed gameplay targeting. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK19-map-properties.md)

**Previous pending companion actor skill checkpoint (2026-11-11)**. Pending companion skills aimed at ordinary actors now follow the selected inactive AI branch and consume the click. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-pending-companion-actor-skills.md)

**Previous companion actor targeting checkpoint (2026-11-11)**. Alt-clicking an eligible actor records companion selection and toggles an existing attack target. Actor death clears matching targets. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-actor-targets.md)

**Previous companion ground targeting checkpoint (2026-11-11)**. Ground clicks now retain the selected companion target transitions with the inactive Lua VM. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-ground-targets.md)

**Previous companion summon checkpoint (2026-11-11)**. The existing skill-list and shortcut senders cover Call Homunculus and mercenary scroll use. The selected wire requests are now covered by replay. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-summon-requests.md)

**Previous homunculus upgrade checkpoint (2026-11-11)**. The companion list sends the selected `0112` skill-up request when the server snapshot grants points and the row is upgradable. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-homunculus-skill-upgrade.md)

**Previous localized system notice checkpoint (2026-11-11)**. The map receiver frames and displays `0291`, including selected mercenary expiry and death. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK29-localized-system-notice.md)

**Previous companion skill list checkpoint (2026-11-11)**. The status buttons open independent packet-backed companion lists with scrolling, skill activation, descriptions, and shortcut dragging. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-skill-lists.md)

**Previous companion action checkpoint (2026-11-11)**. Homunculus feed, rename, and dismissal and mercenary dismissal now run through the selected status controls and confirmation callbacks. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-status-actions.md)

**Previous companion status window checkpoint (2026-11-11)**. Alt+R and Ctrl+R open the homunculus and mercenary status windows from the session snapshots. Homunculus death and the local skill 244 reset close its window. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-status-windows.md)

**Previous companion command checkpoint (2026-11-11)**. Mode messages 198 through 200 now send the selected companion commands. Skill 244 resets the local homunculus alive flag. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-commands.md)

**Previous companion lifecycle checkpoint (2026-11-11)**. Companion actor entries and homunculus death now update the session alive flags. Homunculus hunger warnings use the selected thresholds. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-lifecycle.md)

**Previous homunculus feed checkpoint (2026-11-11)**. The registered `022F` path now applies feeding success state and missing-food feedback. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-homun-feed.md)

**Previous companion status checkpoint (2026-11-11)**. The selected homunculus and mercenary status packets now populate the session snapshots. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK28-companion-status.md)

**Previous companion identity checkpoint (2026-11-11)**. The selected `0230` and `029B` receive paths now establish companion GIDs. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK27-companion-identity.md)

**Previous ground prompt skin control checkpoint (2026-11-11)**. Gameplay Graphics settings now select Basic Skin, directory skins, and ZIP skins for the ground prompts. All 164 application checks and 473 standalone checks passed. [Evidence](evidence/PK27-prompt-picker.md)

**Previous ground prompt ZIP skin checkpoint (2026-11-11)**. The ground prompts now load selected ZIP skins in gameplay using the existing skin setting. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-skin-zip.md)

**Previous ground prompt skin checkpoint (2026-11-11)**. Ground prompt artwork and IME palettes now honor the selected directory skin in gameplay. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-skin.md)

**Previous ground prompt modern overlay checkpoint (2026-11-11)**. The Windows modern gameplay queue now submits the prompt and its IME popups with premultiplied alpha. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-modern-overlay.md)

**Previous ground prompt opacity checkpoint (2026-11-11)**. The Win32 prompts and their controls now fade as a single layer during drag and recover opacity on release. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-opacity.md)

**Previous ground prompt native paint checkpoint (2026-11-11)**. The Win32 prompt displays preedit with the source selection palette and blink. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-native-paint.md)

**Previous ground prompt keystroke checkpoint (2026-11-11)**. The Win32 ground prompts now render the Traditional Chinese keystroke cells and clear them when composition ends. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-keystrokes.md)

**Previous ground prompt candidate checkpoint (2026-11-11)**. The focused ground prompts can render Windows IMM candidates in the source layouts. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-candidates.md)

**Previous ground prompt IME checkpoint (2026-11-10)**. The ground prompts now render preedit independently of the committed text and support Qt IME cursor queries and replacement ranges. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-ime.md)

**Previous ground prompt clipboard checkpoint (2026-11-10)**. Talkie Box and Graffiti now route the original clipboard shortcuts through the selected service codepage. All 164 application checks, 473 standalone checks, and 3 focused checks passed. [Evidence](evidence/PK27-prompt-clipboard.md)

**Previous ground prompt selection checkpoint (2026-11-10)**. Talkie Box and Graffiti now support caret navigation, Shift selection, and replacement by typed text or an IME commit. All 164 application checks and 473 standalone checks passed. The focused suite passed all 3 checks. [Evidence](evidence/PK27-prompt-selection.md)

**Previous ground prompt encoding checkpoint (2026-11-10)**. Ground text now uses the service codepage on the wire and UTF-8 in the editor and skill bubble. All 164 application checks and 473 standalone checks passed. The focused suite passed 3 checks in 17.03s. [Evidence](evidence/PK27-prompt-codec.md)

**Previous ground prompt text checkpoint (2026-11-10)**. Native and Qt text now reach the focused ground prompt. All 164 application checks and 473 standalone checks passed. The focused suite passed 3 checks in 16.99s. Live IME, selection, and source packet encoding remain open. [Evidence](evidence/PK27-prompt-text.md)

**Previous ground prompt checkpoint (2026-11-10)**. Dragging, pointer release, typing and available palette sampling passed native replays. All 164 application checks and 473 standalone checks passed. The focused suite passed 3 checks in 18.69s, with native input and two palette renders. The full packet plan remains active. [Evidence](evidence/PK27-prompt-input.md)

**Previous ground proceed checkpoint (2026-11-10):** [Canonical65/66/77 and text owners](evidence/PK27-ground-proceed.md) replaces legacy ground transport, preserves raw levels/cells and adds source125/220 prompts84/101 through144. Skill tree unchanged. Deploy-OFF all-target and standalone builds pass; focused3/3 in17.85s, application164/164 in56.92s (-j4), standalone473/473 in13.17s (-j8). Twenty-two prior native/Qt frame pairs, two added native text-prompt frames and real Vulkan ground/capture/pending input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. Next text color-chip/keyboard/drag/focus/lifetimes, companion/control/picker and remaining plan gates.

**Previous source skill activation checkpoint (2026-11-10):** [Source UI producers and saved levels](evidence/PK27-skill-producers.md) restores backend list/shortcut126 dispatch, per-character raw levels and strict selector ownership. Skill tree window/model/catalog/QML/geometry are unchanged. Deploy-OFF all-target and standalone builds pass; focused3/3 in16.75s, application164/164 in56.44s (-j4), standalone473/473 in12.78s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture/pending input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. Next canonical ground65/66/77 and125/220 text owners, then broader companion/control/lifetime gates.

**Previous source pending-input checkpoint (2026-11-10):** [Source actor selectors and weight state](evidence/PK27-source-pending.md) connects stored selector/range/raw levels to actor/unit input and restores signed00B0 weight state/notices. Deploy-OFF all-target and standalone builds pass; focused3/3 in14.78s, application164/164 in53.56s (-j4), standalone473/473 in12.71s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture plus temporary-skill world input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. Next migrate legacy shortcut/list producers and remove the positive-level pending fallback, then ground65/66/77/text owners and broader companion/cursor/lifetime gates.

**Previous touch-skill checkpoint (2026-11-10):** [Canonical103 and virtual29/150](evidence/PK27-touch-proceed.md) restores source action dispatch and corrects a false base-no-op verifier assumption. Deploy-OFF all-target and standalone builds pass; focused2/2 in6.87s, application164/164 in51.51s (-j4), standalone473/473 in12.76s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. General pending input, shortcut/list producers, ground65/66/77 and broader companion/picker/lifetime gates remain strong-agent work.

**Previous automatic skill checkpoint (2026-11-10):** [0147/126/79 selectors and level policy](evidence/PK27-autorun.md) replaces identify-only dispatch with exact source types/canonical self targets and repairs numeric SP-table tokens. Deploy-OFF all-target and standalone builds pass; focused2/2 in7.20s, application164/164 in53.46s (-j4), standalone473/473 in15.87s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. General pending mouse/cursor/actor/ground/touch consumption, shortcut/list producers and broader interruption/companion/picker lifetimes remain strong-agent work.

**Previous shared player skill checkpoint (2026-11-10):** [PT_SKILL ownership and mode76 fallback](evidence/PK27-player-proceed.md) preserves old proceeds after rejected41 while90 overwrites level, dispatches through42/76/13 and restores temporary0147 storage. Deploy-OFF all-target and standalone builds pass; focused2/2 in7.01s, application164/164 in52.31s (-j4) and standalone473/473 in14.00s (-j8). Twenty-two native/Qt frame pairs and real Vulkan capture input pass. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the full plan remain open. General mode126, shortcut/list arming, attack/move/ground/touch lifetimes, companion identity/AI and broader picker/cursor/lock gates remain strong-agent work.

**Previous capture targeting checkpoint (2026-11-10):** [Primary019E capture loop](evidence/PK27-pet-capture-target.md) connects source level0 arm, actor predicates, approach and mode76 to the existing first-click162/019F/01A0 owner. Real socket and Vulkan billboard/picker/WindowProc evidence pass; NPC continuous turn/contact and primary source decisions are retained. Deploy-OFF all-target and standalone builds pass; application164/164 in51.90s (-j4) and standalone473/473 in14.33s (-j8). Twenty-two native/Qt frame pairs and zero QML warnings pass, plus real Vulkan texture/picker/WindowProc capture input. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the whole plan remain open. Shared proceed interruption/reentrancy, companion identity producers/AI and broader picker/cursor/lock gates remain strong-agent work.

**Previous pet taming checkpoint (2026-11-10):** [Factory91/mode76/01A0 owner](evidence/PK27-pet-taming.md) implements source one-attempt click, repeated owner/result semantics, native/passive Qt sprite projection and source frame/timer boundaries. Deploy-OFF all-target and standalone builds pass; focused2/2 in6.40s, application164/164 in53.44s (-j4) and standalone473/473 in16.17s (-j8). Twenty-two native/Qt frame pairs and zero QML warnings include four taming states. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the whole plan remain open. The next strong-agent work is019E arming, primary mouse picking/consumption and approach; server-driven capture is not yet complete.

**Previous capture request checkpoint (2026-11-10):** [Mode162/019F sender and strong-agent continuation](evidence/PK27-pet-capture-request.md) adds the exact6-byte request and socket/failure replay. All-target deploy-OFF build and application164/164 in50.89s pass. Selected-PE review resolves SlotMachine assets and animation boundary/timer traps. 019E targeting/approach, factory91,01A0 result, animation and reset integration remain open. DeployON restored configure-only; OldRO unchanged. PK27/PK09.21 and the whole plan remain open.

**Previous egg-selector checkpoint (2026-11-10):** [Pet egg receiver and copied-row selector](evidence/PK27-pet-egg-selector.md) restores01A6, factory90 and mode159/01A7. Reused lists append copies because source75 is ignored; selection preserves source snapshot/failure effects and keyboard/double-click semantics. Deploy-OFF all-target/standalone builds pass; focused2/2 in5.70s, application164/164 in201.47s and standalone473/473 in73.97s. Eighteen native/Qt frame pairs and zero QML warnings include five egg-selector states, source scrollbar/drag/cancel capture and actual125% OK input. Selected-PE/source and plan checks pass separately. Deploy ON restored configure-only; OldRO unchanged. PK27/PK09.21 and the whole plan remain open.

**Active step: PK09.21.** Continue [remaining chat lifecycle](work-items/PK09.21.md) under still-open PK09.04. Subject: `packet(PK27): restore canonical ground proceed and text owners`. Preserve earlier source/packet/item/corpse proofs; broad requests, PK47 and independent PK48/49/live/deployed gates remain open. The whole packet plan remains unfinished.

**World-entry repair:** [same-world handoff fix](evidence/PK05.05-world-entry.md) remains in the rebuilt candidate and its regression passes. OldRO still has the prior executable and requires redeployment/live retry; no installed acceptance is claimed.

**PetInfo checkpoint (2026-11-10):** [Current evidence](evidence/PK27-pet-window.md) records the implemented functional factory88/controller/native/passive Qt checkpoint. The signed level>=10000 alternate01A2 summary recipient (factory12/message29) is implemented; see [summary evidence](evidence/PK27-pet-summary.md). The mode26 pet context-menu producer and IDs29..33 are implemented; see [context-menu evidence](evidence/PK27-pet-context-menu.md). The 01A6 receiver, source factory90 egg-list window and mode159→01A7 sender are implemented; see [egg selector evidence](evidence/PK27-pet-egg-selector.md). Continue capture019E/01A0, feeding01A3, actor action/dialogue01AA and remaining follow/reset/failure lifetimes. Keep command entries68/87 open for actual DetailLevel and Up recipients. Snapshot validity alone is not presence. PK27 and PK09.21 remain open.


- PK09.14 restores parent detail rectangle/default/height lifecycle, fixed clipped scrolling, visible slot predicates, output reuse and safe child deletion. Separate WID82 card details/hit testing now pass PK09.15.
- PK09.13 restores inventory whole-record fallback, source dimensions/normalization, mini and original height, native/Qt resize and explicit managed close/recreation. Parent detail geometry now passes PK09.14; separate card and map/show lifetime now pass PK09.15/PK09.16.
- PK09.12 shares source-selected startup and manager runtime tab selection, with fresh-process, radio, viewport, native/Qt close/recreation and storage independence coverage. Inventory geometry now passes PK09.13; detail and remembered-show lifecycle pass PK09.14/PK09.15/PK09.16; full item/context acceptance remains open.
- PK37.09 verifies exact C5/C8/C9, strict signed-length/row/quote guards, failed immediate sends, local packetless cancel, ordered CA/CB receipts, native/Qt count prompts and map cleanup. Later NPC contexts cannot lose or be cleared by older replies. Selected market-stock applicability is adjudicated; broad server eligibility and full lifecycle remain open.
- PK37.08 preserves unsigned/zero list quotes, exact64-bit row/aggregate amounts and decimal strings through Qt, fixes overflow-prone deltas and zero sell stock, and fits full numeric labels in native/Qt panes. Broad request/result and transaction eligibility remain open.
- PK37.07 restores NPC catalog/buy/sell descriptions from exact copied rows, fixes final-row scrolling, scrolled-header selection, stale model offsets and Qt header alignment. Passive native input and125% conversion pass. Legacy grid fallback remains a geometry/signature boundary; do not invent a current gesture. Row-price arithmetic now passes PK37.08; broad NPC transactions remain open.
- PK09.11 restores same-key visible selection closure, hidden reopen, explicit forced assignment, owned native close/recreation and saved logical position. Native/Qt selections and force API checks pass; NPC detail fallback gestures remain open.
- PK09.10 shares source All-tab classification across native inventory/storage and visible Qt commerce, fixes Cash18/historical groups and unknown fallback, and verifies raw fields, actual tab delegates and snapshot/hover lifetime. Primary radio predicates have no connected selectable controls.
- PK37.06 resolves commerce detail contexts, remote ordinal identity and copied-offer ownership; merchant/trade/viewed-equipment right-clicks, scale, invalid-callback guards and tooltip layering pass. Broad transaction/placement acceptance stays open.
- PK33.05 verifies selected rental framing/notices/removal, absolute local expiry dates and owner-bound native/Qt detail lifetime. Popup layering, scale and description containment are corrected; broad PK33 stays open.
- PK09.09 restores named/created/forged item composition, message values, normalized-pet and raw-type-seven tab behavior and stationary delayed producer-name refresh in native/Qt UI. Rental expiry now passes PK33.05; other type/context work remains open.
- PK45.05 separates 0194 character-ID names from actor caches and adds selected 00A2 request, retries, reply isolation and map/mode cleanup. Special-item name/UI integration now passes PK09.09.
- PK09.08 restores card-ID grouping, postfix repeat position and slot-zero descriptor ownership; 17 native/Qt cases and 57 actual frames pass. Special named/crafted variants now pass PK09.09; expiry and other contexts remain open.
- PK09.07 repairs list-only socket suffixes leaking into hovers and Qt identification/refinement naming. Actual native/Qt names and quantity delegates/replacement pass. Generic cards now pass PK09.08; special-name variants now pass PK09.09; expiry and other contexts remain required.
- PK37.05 repairs same-index metadata loss, contents/presence conflation and unknown failure notices. Local options own cart removal; counters remain authoritative. Production packet/actor tests and actual QML Cart-button reopening/footer rendering pass. Broader PK37.01–.04 remain open.
- Prior bag/field/colour/map proofs and PK09.02/.03 mapping/route checkpoints remain verified. PK09.04 stays open for remaining type/tab/radio/detail contexts and historical acceptance.
- Deploy-off build and final validation: **118/118 CTest in 154.96s**, **173 PASS packet records**, eight fresh detail child processes, nine detail frames and zero detail-child QML errors. No installed client/live server or numeric row closure.
- NPC/status/mail implementations, PK46.02's177-row inventory/character paths (including broader scope beyond the bounded NPC sends), PK47 and independent PK48/49/deployed provenance remain open. The whole-plan goal remains active.

Preserve [PK09.15 card details](contracts/PK09.CARD-DETAIL.md): separate WID82 snapshot/geometry/toggle, own close and parent coexistence, hidden-band nonzero-prefix hits, strict gaps and child routing, viewport balloons above both panes, popup priority and mode cleanup. Painting and interaction remain separate predicates. Card description sends no combine transaction. Continue remaining full item/status/delta/context acceptance; broader scale/art/locale and PK47/48/49/deployment remain open.

Preserve [PK09.16 inventory show/map reconstruction](contracts/PK09.INVENTORY-SHOW.md): startup show=false despite savedShow1; MakeWindow sets remembered-open; raw hide preserves it; explicit close/button/Alt-E deletes and clears it; bulk map teardown preserves it; basic UI reconstructs valid geometry/tab/mini from the cached record. Do not conflate this with authoritative item-row or transaction retention. Keep earlier inventory/card/NPC proofs. Continue full item/status/delta/context acceptance, broad requests/commerce/NPC/status/mail, PK47 and independent PK48/49/deployment.

Preserve [PK09.17 acknowledgement state/notices](contracts/PK09.INVENTORY-ACKS.md): every active pickup result ends retry intent; additive indices retain metadata; use counts are authoritative and owned by the routed mode; remote use cannot consume local rows; equip result1 alone succeeds and missing rows cannot evict occupants; known notices load their original message IDs. Preserve zero-count drop rejection and pending-index correlation. PK09.18 now accepts the separate item acquisition notification. Follow its continuation instructions for remaining item/context/effect work; full PK09.04 and broad/independent/deployed gates remain open.

PK09.18 completes the prior WID58 item-notification gate. Follow [continuation instructions](work-items/PK09.18.md); preserve its snapshot/sizing/name/color/overflow/lifetime/passive-input boundaries. Money branch and remaining full item/context/effect acceptance stay open. 122/122 CTest in 171.33s; 174 PASS packet records; 9 notification GUI cases and 8 retained frames; zero QML errors.

PK09.19 accepts the bounded source item-use feedback contract. PK09.20 resolves the recovery arithmetic gate; continue remaining full item/context/effect work under its instructions. Money trigger, legacy Yggdrasil latch workflow, audio hardware/animation art and broad/independent/deployed gates remain open.

Preserve [PK09.20 recovery](contracts/PK09.RECOVERY-DELTA.md): signed words, session-owned modulo arithmetic, zero events, recognized statuses, shared RNG and independent maxima. Source-body units and production/native/Qt checks pass. Full item/context/art and broad/independent/deployed acceptance remain open.
