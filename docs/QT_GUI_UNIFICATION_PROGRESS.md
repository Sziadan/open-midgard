# Qt GUI unification: implementation and validation

Date: 2026-12-13. Complete: implementation inventory and automated validation closed.
This records the work from QT_GUI_UNIFICATION_PLAN.md without replacing the
previous modernization history. All coordinates below are logical pixels.

## Shared presentation

The December 15 visual pass pairs pearl panels with sky-blue title bars.
RoHeader draws a winged gold jewel at twice logical resolution. It hides the
jewel below 220 logical pixels or when the supplied titleLabel needs that space.
Pass the caption Text item to RoFrame.titleLabel for variable-length titles.
Menu hover and keyboard selection use a diamond marker in the existing gutter.
The artwork is passive and uses the existing layout and input rectangles.

RoTheme supplies the palette and metrics. Production text
uses RoLabel with plain-text defaults, Segoe UI and normal platform glyph fallback;
explicit rich text remains enabled for server-colored dialogue and descriptions.
RoCheckBox supplies one vector tick and consistent checked/disabled/focus states.
RoMenuSurface and RoMenuRow supply compact actor menus. RoScrollBar,
RoScrollArrow, RoSourceScrollBar and RoScrollColumn share track/thumb/arrow styling.
RoFlickable adds a draggable rail to Qt-owned scrolling panes. RoNativeButton,
RoSlider and RoResizeGrip replace repeated passive/native-control presentations.
All added components are registered in QtUiSpikeAssets.qrc.

Shared window headers are 17 pixels, actor-menu rows 22 pixels with 4-pixel edge
padding, check indicators up to 14 pixels, and visible scroll rails 8 pixels.
Source-coordinate wrappers preserve native input rectangles and expose native
thumb bounds independently from inset paint. Native C++ remains the input owner
for source controls; the passive components do not dispatch duplicate actions.
Qt-owned editors use the same font and selection colors. Native chat dropdowns now export hover/pressed state to their themed buttons. Hidden pet rename controls remain hidden outside the owner, and duplicate legacy name-shadow text is suppressed.

## Tab, dropdown and spacing pass

RoTabButton draws an open edge toward the active panel. Horizontal tabs
use a top accent and side tabs use a left accent. Options, inventory, command
list, quests, storage, friends, chat, chat settings and guild panels share it.
Only inventory commerce and guild tabs handle their own Qt clicks.

RoDropDown provides a vector chevron and a single border for pet commands,
login provider, room settings, guild rank and ground prompt skin. The two
narrow main chat controls use its arrow-only presentation. RoMenuRow paints
popup rows at the native pitch. The pet command menu prefers the space below
the field, then above, and stays within the client area.

RoFieldText projects single-line native input with a six-pixel horizontal
inset and vertical centering. Chat transcripts, member names and editable
commerce and guild fields share RoTheme.textInset. Native message row pitch
and scroll geometry remain unchanged.

## Character creation

RoCharacterCreation draws the six-axis chart from the live stat array.
The visible + controls identify the stat they raise. The opposite stat loses
one point, preserving ten points per pair with limits of 1 and 9.
The appearance panel shows the hair style and color as one-based counts.
MakeCharLayout.h supplies all eleven Qt button rectangles to the runtime
and preview. Native fallback controls keep their original bitmap layout.

Run `python tools/tests/check_make_char_actions.py --cxx g++` to exercise
the production handlers for the six stat directions, limits, hair controls,
name submission, cancellation and release outside the pressed button.

## Completed component inventory

Every production QML file has a review outcome. Closely related files are grouped
here; the named files are in src/qtui/qml. GameOverlay sections are itemized below.

- RoTheme, RoFrame and RoHeader share panel, title and interaction colors.
- RoLabel, RoCheckBox: added shared typography and vector checked states; replaced
  primitive production Text nodes and the independent checkbox presentations.
- RoChromeButton, RoTextButton, RoNativeButton, RoTabButton: shared button/chrome
  states; bounded/elided captions; native controls remain passive presentations.
- RoField, RoSlider, RoResizeGrip: common field focus, slider rail/knob, resize mark.
- RoMenuSurface, RoMenuRow: one popup surface, selection, disabled/destructive text,
  centered baseline, bounded label and plain/rich label support.
- RoScrollBar, RoScrollArrow, RoScrollColumn, RoSourceScrollBar, RoFlickable:
  common paint; bounded inset thumbs; native hit geometry retained; Qt rails tested
  with actual mouse events. Rails stay outside layout flow and scrolling content.
- RoBasicInfo, RoBasicMenuIcon, RoStatus, RoEquipment: retained modern layouts;
  migrated labels and icon inks to shared roles. Native geometry fixtures retained.
- RoGauge uses rose for HP, sky blue for SP, mint for base experience and
  violet for job experience. Tall gauges have a narrow upper highlight.
- RoSkillTree, RoCompanionSkillList, RoCompanionStatus: shared labels/chrome/rails;
  retained skill icons, job graph behavior, companion status and HP/SP semantics.
- RoLogin, RoLoading: retained responsive cards and native login layout; common
  checkbox/labels and disabled/focus states. Password masking remains source-owned.
- RoFriendOptions, RoTipOfTheDay: single shared title/frame, vector checkboxes,
  source rails and shared chrome. Native checkbox bounds include label spacing;
  Tip startup labels cannot overlap or intercept footer controls.
- RoChatContent, RoChatRoom, RoWhisperWindows, RoAutoMessage: shared surfaces,
  fields, labels, selection, close/resize controls and source scrollbars. Chat
  channel colors and server message colors remain meaningful game data.
- RoChatRoomEntries: shared world chat-board chrome and password prompt controls.
- RoChatRoomSettings: common native buttons and actor/menu rows; themed source
  combo/validation surfaces. Source dropdowns keep their native 16-pixel rows.
- RoCommandList, RoSourceHelpBalloon: shared labels and rails; one tooltip text
  layer replaces the legacy shadow duplicate.
- RoPetInfo, RoPetEggList: bitmap frame/control decoration replaced with shared
  frame, buttons and labels. Portraits/egg icons retained and clipped correctly.
  The status command dropdown now shares actor-menu metrics and presentation.
- RoPetTaming: retained game animation artwork, with the shared surrounding UI.
- RoQuestJournal, RoInstance: common header, title controls, tabs, selection,
  list/detail labels and resize grip; corresponding native header geometry updated.
- RoCommercePanel, RoCommerce: all panels use compact headers and the configured
  scale. Shared fields/buttons, modal surfaces, tooltip and scrolling panes.
  Mail forms scroll in short panels; trade footer wraps without leaving its frame.
  Stable inventory/cart delegate hosts remove the Repeater reparenting warning.
- RoGuild: shared header/labels/scrolling, vector permission checkboxes and scale;
  retained guild emblem, permissions and native actions.
- GameOverlay: reviewed all production sections as listed next.
- SpikeOverlay: intentionally excluded development diagnostic; no production use.

## GameOverlay screen inventory and input ownership

All source-driven sections retain native controllers and adapter rectangles unless
an explicit metric change is named above. Their paint now uses shared theme/control
components; Qt-owned commerce/guild interactions retain their existing signal APIs.

- Frontend: login/loading, disconnect chooser, server list, character selection
  and creation. Character panels now have shared frames, labels, selections and
  buttons. Image providers paint only character sprites and accessories.
  Decorative bitmap panel/button artwork is no longer painted in the Qt path.
- Core HUD: Basic Info, Status, shortcuts, minimap, status icons, recharge gauge,
  hover actor/guild labels, notifications, broadcast notices and item-obtain text.
  Common typography/neutral controls reviewed; world markers retain semantic colors.
- NPC: speech, option menus, number/string input and shop choice; dialogue/rich
  text and native option rectangles preserved. NPC menu rows reuse RoMenuRow at
  their native 18-pixel height. Shop buy/sell lists, quantities, totals and action
  controls use shared fields/buttons/labels and existing native source geometry.
- Items: native inventory/storage, equipment, appraisal, card composition,
  production/skill choices and material lists, item/card/skill descriptions and
  collection views. Existing modern chrome retained; labels and scrolling share
  the common family. Source scrolling and native hit rectangles remain tested.
- Social: friend/party lists, party setup/invites, guild dialogs, main chat tabs,
  detached chat, mini chat, room/settings/password/validation, whispers, automatic
  replies and battle filters. Common frame/chrome, text, fields, selection, vector
  checks and scrollbar presentation applied; transcript/channel colors preserved.
- Options: native settings buttons, toggles, sound/music sliders and shortcut
  controls use the common family; original controller dispatch remains in place.
- Pets/companions: pet information, command dropdown, egg list, taming artwork,
  homunculus/mercenary status and skills, all actor menus. Native action order,
  ownership/eligibility and confirmation dialogs retained.
- Commerce: inventory/cart, vending, trade, player shop/boards, mail composer/inbox,
  viewed equipment, quantity/invitation dialogs, item tooltips and drag ghost.
  Scaled parent transforms, native drop fallback coordinates and drag geometry
  reviewed together. Popups and modal blockers keep their existing priority.
- Cutins: game illustration retained; common header/close chrome. The special
  unscaled artwork window keeps its existing 24-pixel drag strip and placements.

## Menu behavior and native changes

Player menus now use a measured, viewport-clamped width, caption and 22-pixel
neutral action rows. Long lists scroll; Up/Down skip disabled actions, Enter
activates, Escape dismisses and outside clicks are consumed. The blocked-whisper
row correctly changes to Allow whispers. Rare/administrative/adoption/guild/shop
actions retain their existing IDs and eligibility checks.

Homunculus, mercenary, pet-actor, chat-member and whisper menus share the same
surface/rows. Their native item geometry matches the rendered rows. Removed the
post-construction companion position override that bypassed viewport clamping.
Source popups support keyboard navigation and outside-press dismissal through the
shared native/Qt input helper; dismissal consumes the matching release and avoids world-click leakage.
A release that started inside and ends outside retains its original semantics.

Actor-bound menus record the actor ID. Authoritative target retirement closes
matching player/companion menus, leaving unrelated actor and non-actor menus
alone. Reopening retains the producer's target, ownership checks and action order.

## Deliberate exceptions

Game portraits, sprites, equipment/item/skill icons, emblems, minimap art, cutins,
and pet-taming animation remain artwork. HP/SP, status,
rarity, damage/warning, world marker and server-provided chat/dialogue colors
retain their meaning. Native fallback renderers still load source assets for
legacy rendering and control geometry; this work replaces the Qt presentation.

Source combo rows (16), NPC option rows (18), fixed native window sizes and the
24-pixel cutin drag strip retain input/artwork compatibility. Ordinary windows
share 17-pixel headers; actor menus share 22-pixel rows. Large fixed native windows
are not advertised as fitting every 640x480 viewport at 200% UI scale. Small-view
checks target responsive frontend cards and viewport-clamped menus.

## Verification

The complete MinGW client and test targets build successfully. The final build
log is build-mingw-preset/qt-unification-final-polish-build.log; the client executable is
build-mingw-preset/open-midgard.exe. The real-QML preview tool also builds.

The repeatable preview matrix passes 178/178 checks at 100%, 125%, 150% and 200%
scale, including responsive 640x480 cards/menus and the 1920x1080 HUD case.
The latest counts are in build-qt-preview/unification-report.json.
Six additional long-menu checks pass after the final input-layer adjustment:
long target-caption elision, disabled-row clicks, keyboard navigation/activation,
scroll-to-selection, Escape, outside dismissal and small viewport bounds.
Shared mail/inbox rails receive real Qt mouse events and stay within scroll bounds.
The preview runner rejects load/binding errors and invalid property assignments.

All 232 registered Windows CTest checks were exercised. The broad acceptance run
passed 231; its remaining chat fixture/input failure was resolved and now passes.
The final focused run passes 5/5: qt_chat_input_routing_checks,
packet_stream_replay_checks, packet_gm_player_context_checks,
packet_chat_state_render_checks and packet_pet_window_render_checks.
Evidence: build-mingw-preset/qt-unification-acceptance-ctest.log and
qt-unification-input-ctest.log. The last pet-label spacing adjustment also passes
packet_pet_window_render_checks (qt-unification-final-polish-ctest.log).
No known test failures remain. The Linux-only
qt_companion_modifier_checks target is not registered in this Windows build.

Native input checks include actual WindowProc dispatch, source/native capture,
modal layering, outside press/release, scrollbar drag, checkbox state, editor
selection and accented input, per-name whispers, compact menu hit rectangles,
actor retirement, action IDs and loopback packet routing. Native fallback bitmap
assertions remain; modern Qt chrome has separate style/state/geometry assertions.

check_ui_invalidate_source.py and git diff --check pass. All 49 QML files have
recorded outcomes (48 production components plus the excluded SpikeOverlay),
and every QML file is packaged in QtUiSpikeAssets.qrc. Reviewed captures include
social, pet/companion, quest/instance, commerce/mail/shop, six guild tabs,
character selection/creation, modern HUD references and long menus at fractional
and integer scale. Representative files in build-qt-preview/renders include
gui-1-unified-pets.png, gui-1-unified-commerce.png,
gui-1-unified-guild-positions.png, gui-1-unified-social.png and
gui-2-controls-long-small.png.

No live server login was used. Synthetic previews render the production QML;
native replay/render checks exercise actual controllers, event dispatch and
loopback packet fixtures. Live-server IME, multilingual fallback and gameplay
appearance remain manual integration checks, not claims made by these fixtures.

Development deployment remains disabled (RO_ENABLE_DEV_DEPLOY=OFF); no OldRO
installation or external publish was performed. Screenshots and logs remain in
build-qt-preview and build-mingw-preset. See tools/qtui_preview/README.md to repeat.
