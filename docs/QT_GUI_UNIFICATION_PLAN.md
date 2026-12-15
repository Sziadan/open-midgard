# Qt GUI control and menu unification plan

Date: 2026-12-13. Status: complete for implementation and automated validation.
All five phases are closed. See `QT_GUI_UNIFICATION_PROGRESS.md` for the complete inventory, validation evidence and live-session limitations.

This follows the completed `QT_GUI_MODERNIZATION_PLAN.md`. That work established
the light cream/slate theme, compact headers, and modern Basic Info presentation.
This pass closes remaining gaps in controls, legacy surfaces, and popup menus.

## Goal and visual direction

Make every production Qt window and control feel like one clean, compact game UI.
Build on `RoTheme.qml`: warm neutral surfaces, slate title bars, blue interaction
states, restrained borders, and small radii. Keep semantic HP/SP and warning colors.
Use the existing modern Basic Info, Status, and Equipment windows as references.

Retain the shared 17-logical-pixel window header. Use a 4-pixel spacing scale,
12-pixel body text, 10–11-pixel secondary captions where readable, consistent
baselines, and Segoe UI with tested fallback for multilingual text. Target 22-pixel
menu rows, a 14-pixel checkbox indicator, and an 8-pixel visible scroll rail within
a larger interactive region. Confirm these starting metrics in rendered fixtures
before applying them throughout the client. Compactness must not clip text or
make controls difficult to operate.

## Findings from source inspection

- `RoTheme`, `RoFrame`, `RoHeader`, `RoTextButton`, `RoChromeButton`, `RoField`,
  `RoTabButton`, and `RoGauge` already provide much of the foundation.
- Scrollbars have three presentations. `RoScrollBar` uses theme colors;
  `RoSourceScrollBar` has hardcoded dark rectangular rails and text arrows;
  `RoScrollColumn` separately draws themed arrow buttons. Source scrollbars occur
  in chat, whispers, NPC speech, egg lists, tips, and battle options.
- Checkboxes differ between Login, Options, Friend Options, Tip of the Day, and
  Battle Options. They use a mix of a check glyph, an X, bitmap artwork, and a
  solid inset square. There is no common checkbox component.
- `RoFriendOptions` draws two caption text layers in overlapping positions and
  retains bitmap controls and hardcoded grey chrome. `RoTipOfTheDay` also has
  separate title layers and artwork-based controls.
- `RoChatRoom`, `RoAutoMessage`, detached chat/history/mini controls, and Battle
  Options retain independently styled surfaces, labels, selection, and chrome.
- `RoPetInfo` retains bitmap frame pieces and a separate command-menu style.
  `RoQuestJournal` has independent light-blue chrome. Other windows mix themed
  controls with local definitions and should be checked as complete compositions.
- Companion actor menus are created by `OpenHomunculusContextMenu` and
  `OpenMercenaryContextMenu` in `GameMode.cpp`, using `UIChatRoomMenuWnd`.
  `RoChatRoomSettings` renders that shared menu as 14-pixel rows with hardcoded
  cyan hover highlighting. Pet actor and chat-room menus share this route.
- Player menus use `UIPlayerContextMenuWnd`, are exported through `QtCommerce`,
  and render in `RoCommerce` as a `RoCommercePanel` with 28-pixel buttons and
  2-pixel spacing. Native metrics use 30-pixel rows and substantial vertical
  padding. The initial Qt selected row is styled as a primary action.
- `RoCommercePanel` has 17-pixel inventory headers but 30-pixel other headers.
  Commerce also has local button/input/tooltip implementations and modal chrome.
- Native C++ windows still own input for many Qt-rendered controls. The bridge
  deliberately gives native popups priority. Styling, sizing, scale transforms,
  event ownership, and hit testing must be reviewed together.

These are source findings, not a claim that every screen has been visually
validated. Fresh renders and interaction checks are implementation deliverables.

## 1. Complete the screen inventory and capture baselines

Inventory every production section of `GameOverlay.qml` and every component in
`src/qtui/qml`, recording its shared controls, remaining local styles, input owner,
layout source, popup layer, and render fixture. Give every screen an explicit
review outcome, including already modern screens. Treat `SpikeOverlay.qml` as a
development diagnostic, separately from the production interface.

Cover these groups:

- Login/loading; Basic Info; Status; Equipment; skill tree and companion skills.
- Inventory/storage/cart; shops/vending/trade/mail; viewed equipment; quantity
  dialogs; appraisal/composition; item and skill descriptions.
- Options and keybindings; sliders; shortcuts; tabs; command list; tooltips/help.
- Main/detached/mini chat; whisper windows; chat-room list, room, settings,
  password and validation dialogs; friend options; automatic replies; battle filters.
- Guild and party surfaces, lists, invitations, confirmations, and member actions.
- Pet information/commands/eggs/taming; homunculus and mercenary information/actions.
- Quest Journal; Instance; Tip of the Day; NPC dialogue, menus and input;
  remaining HUD/map controls, notifications, and overlays in `GameOverlay`.

Capture modern reference windows beside representative legacy windows. Add
fixtures for previously uncovered surfaces using the real production QML and
state types in `tools/qtui_preview`.

## 2. Establish the missing shared controls

- Extend `RoTheme` with semantic text roles, control metrics, menu/tooltip metrics,
  and complete normal/hover/pressed/checked/disabled/focus states.
- Introduce `RoCheckBox` with a crisp vector check, aligned label, and consistent
  disabled/focus states. Expose visual state independently of event handling so
  native-driven and Qt-driven windows can reuse it without duplicate dispatch.
- Introduce `RoLabel` for title/body/caption/value roles, plain-text defaults,
  explicit wrapping/elision, and consistent alignment. Preserve intentional
  colored game text and multilingual fallback.
- Consolidate scrollbar visuals. Keep source-coordinate wrappers where needed,
  but have them render the same track, thumb, arrows, and states. Clamp painted
  geometry inside short tracks; empty/full content and minimum thumbs must work.
- Add shared menu surface/row components, separators, and semantic destructive
  states. Reuse shared button, field, tab, tooltip, and chrome primitives instead
  of introducing another parallel control family.
- Export required hover/pressed/enabled/focus information from C++ where absent.
  Use common C++ layout metrics for any revised native hit rectangles; extend
  `UiMetrics.h` or focused layout helpers rather than duplicating QML constants.
- Register added components in `QtUiSpikeAssets.qrc` and verify packaged loading.

## 3. Unify all right-click menus first

Use one compact popup presentation for players, homunculi, mercenaries, pets,
chat-room/member actions, and related command menus. Use neutral rows with one
subtle selection/hover treatment, left-aligned text, consistent padding, a thin
border, and a restrained shadow. Avoid making every row look like a push button.
Show a target caption only when useful, using the same menu caption style.

Preserve native action IDs, eligibility/ownership rules, localized strings, action
order, target identity, and existing confirmations. Grouping/separators must not
change the action index mapping. Retain rare player actions, including guild,
adoption, administration, whisper allow/block, and Browse shop variants.

Size menus from measured labels within viewport limits. Replace repetitive
target names in rows only where the caption provides equivalent context and
localization remains supported. Clamp both native bounds and rendered bounds at
all viewport edges; the current companion path explicitly positions at mouse+1
without clamping. Handle oversized menus with scrolling, keeping actions reachable.

Verify hover, press/release, disabled rows, Up/Down, Enter, Escape, outside-click
dismissal, reopening on a different target, and target disappearance. Establish
one input owner per menu; make selection/focus state agree across native and Qt
routes. Popups must appear above ordinary windows, below modal confirmations,
without leaking clicks to the world or blocking unrelated areas of the overlay.

## 4. Replace remaining legacy controls and surfaces

Migrate in small reviewable groups, using the shared controls from step 2:

1. Friend Options, Tip of the Day, Options toggles, Battle Options, and Login
   remember-account row. Remove duplicate captions and bitmap checkbox chrome.
2. Source scrollbars and their host chat/whisper/room/NPC/egg/tip windows. Apply
   shared labels, close/collapse controls, selection, and fields at the same time.
3. Pet windows and command menus, Quest Journal, Instance, automatic reply, and
   remaining legacy dialogs. Keep portraits, item/skill icons, and game artwork;
   replace decorative bitmap frames and control artwork with shared chrome.
4. Commerce panels, modal dialogs, tooltips, list rows, and inline buttons/fields.
   Standardize header treatment, accounting for drag geometry and content offsets.
5. Review already modern windows against the completed control family. Consolidate
   remaining duplicate styling in guild, skills, companion status, shortcuts,
   gauges, descriptions, NPC panels, and small overlays.

Update native layout and adapter data together for changed dimensions. Preserve
saved placement behavior, dragging, resizing, collapse, keyboard/IME input, scroll
positions, chat selection, and modal priority. Recheck old saved positions after
resizing a window. Every group receives before/after renders and a short checklist
of its affected interactions before proceeding.

## 5. Validate and close the inventory

- Render real QML at 100%, 125%, 150%, and 200% UI scale. Include 640x480 and
  1920x1080 viewport checks, long localized labels/names, missing artwork,
  empty/full lists, disabled/checked/focused states, and expanded/collapsed modes.
- Add focused geometry assertions for revised controls and menus: painted bounds
  match native hit regions, rows do not overlap, and edge placement stays reachable.
  Add input regression checks where dispatch changes; retain existing scrollbar,
  chat routing, companion modifier, and packet/action checks as applicable.
- Build the MinGW Qt client and preview tool. Run the existing preview matrix and
  the new legacy/menu fixtures. Require clean QML loading and binding diagnostics,
  `check_ui_invalidate_source.py`, and `git diff --check`.
- Inspect captured images, including several different windows open together.
  Check baselines, spacing, clipping, contrast, glyph fallback, borders, and
  fractional-scale sharpness. Source scans for old palette literals and bitmap
  control paths supplement visual inspection; document intentional exceptions.
- Exercise actual client input: scrolling/arrows/thumb drag; checkbox activation;
  window drag/resize/collapse; menu mouse and keyboard actions at each screen edge;
  modal layering and world-click isolation. Offscreen previews alone cannot prove
  these interactions. Record any live-session limitation explicitly.

Completion requires every production screen to have a recorded review outcome,
all common controls to use the shared style, all actor context menus to share the
compact menu presentation, and changed geometry/actions to pass focused checks.
Keep evidence in a follow-up validation document without overwriting the earlier
modernization history. Deployment is a separate execution step, outside this
planning request.
