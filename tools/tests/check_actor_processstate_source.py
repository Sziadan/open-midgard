#!/usr/bin/env python3
"""Compare base actor ProcessState against Ref/EXE at state and branch level."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
REF = (ROOT / "Ref/GameActor.cpp").read_text(encoding="utf-8", errors="replace")
EXE = (ROOT / "HighPriest.exe.c").read_text(encoding="utf-8", errors="replace")
IMPL = (ROOT / "src/world/GameActor.cpp").read_text(encoding="utf-8")
HEADER = (ROOT / "src/world/GameActor.h").read_text(encoding="utf-8")
errors: list[str] = []


def check(ok: bool, message: str) -> None:
    if not ok:
        errors.append(message)


def function_body(text: str, marker: str) -> str:
    start = text.index(marker)
    opening = text.index("{", start)
    depth = 0
    for pos in range(opening, len(text)):
        if text[pos] == "{":
            depth += 1
        elif text[pos] == "}":
            depth -= 1
            if depth == 0:
                return text[opening + 1:pos]
    raise AssertionError(f"unclosed function body: {marker}")


def case_blocks(body: str) -> dict[str, str]:
    match = re.search(r"switch\s*\(\s*(?:this->)?m_stateId\s*\)", body)
    if not match:
        return {}
    opening = body.index("{", match.end())
    depth = 1
    labels: list[tuple[int, int, str]] = []
    pos = opening + 1
    while pos < len(body):
        if depth == 1:
            label = re.match(r"\s*(case\s+([^:]+)|default)\s*:", body[pos:])
            if label:
                key = label.group(2).strip() if label.group(2) else "default"
                labels.append((pos + label.start(), pos + label.end(), key))
                pos += label.end()
                continue
        if body[pos] == "{":
            depth += 1
        elif body[pos] == "}":
            depth -= 1
            if depth == 0:
                break
        pos += 1
    blocks: dict[str, str] = {}
    for index, (_, content_start, key) in enumerate(labels):
        end = labels[index + 1][0] if index + 1 < len(labels) else pos
        blocks[key] = body[content_start:end]
    return blocks


ref_marker = "unsigned __int8 __thiscall CGameActor::ProcessState(CGameActor *this)\n{"
impl_marker = "u8 CGameActor::ProcessState() {"
ref = function_body(REF, ref_marker)
exe = function_body(EXE, ref_marker)
impl = function_body(IMPL, impl_marker)
normalize = lambda value: re.sub(r"\s+", " ", value).strip()
check(normalize(ref) == normalize(exe), "complete Ref/EXE CGameActor::ProcessState bodies differ")
if normalize(ref) == normalize(exe):
    print("PASS complete Ref/EXE ProcessState body equality")

ref_cases = case_blocks(ref)
exe_cases = case_blocks(exe)
impl_cases = case_blocks(impl)

# Resolve the actual current C++ state constants rather than hard-coding only
# the state values represented by their names.
constant_exprs: dict[str, str] = {}
for source in (HEADER, IMPL):
    for name, value in re.findall(r"constexpr\s+int\s+(\w+)\s*=\s*([^;]+);", source):
        constant_exprs[name] = value.strip()
constant_values: dict[str, int] = {}


def resolve_constant(name: str, active: set[str] | None = None) -> int | None:
    if name in constant_values:
        return constant_values[name]
    active = active or set()
    if name in active or name not in constant_exprs:
        return None
    active.add(name)
    expression = constant_exprs[name]
    if re.fullmatch(r"-?\d+|0[xX][0-9a-fA-F]+", expression):
        value = int(expression, 0)
    elif re.fullmatch(r"\w+", expression):
        value = resolve_constant(expression, active)
    else:
        value = None
    if value is not None:
        constant_values[name] = value
    return value


def id_for(label: str) -> int | str:
    if re.fullmatch(r"-?\d+|0[xX][0-9a-fA-F]+", label):
        return int(label, 0)
    resolved = resolve_constant(label)
    return resolved if resolved is not None else label


def ordered_ids(cases: dict[str, str]) -> list[int | str]:
    return [id_for(label) for label in cases if label != "default"]


source_ids = set(ordered_ids(ref_cases))
exe_ids = set(ordered_ids(exe_cases))
current_ids = set(ordered_ids(impl_cases))
check(source_ids == exe_ids, f"Ref/EXE ProcessState IDs differ: {source_ids ^ exe_ids}")
check(ordered_ids(ref_cases) == ordered_ids(exe_cases), "Ref/EXE ProcessState branch order differs")
check(source_ids.issubset(current_ids),
      f"current ProcessState IDs missing source states: {source_ids-current_ids}")
check(current_ids - source_ids == {6},
      f"unexpected current-only ProcessState IDs: {current_ids-source_ids}")
current_source_order = [state for state in ordered_ids(impl_cases) if state in source_ids]
check(current_source_order == ordered_ids(ref_cases), "current ProcessState source state order differs")
print(f"Source ordered state IDs: {ordered_ids(ref_cases)}")
print(f"Current ordered state IDs: {ordered_ids(impl_cases)}")
print("Current-only state 6 is the CPc sit-animation route; its class guard is checked by the CPc comparator")


def has(text: str, pattern: str) -> bool:
    return re.search(pattern, text) is not None


def branch_source(cases: dict[str, str], state: int) -> str:
    return " ".join(value for label, value in cases.items() if id_for(label) == state)


def current_group(*states: int) -> str:
    return " ".join(value for label, value in impl_cases.items() if id_for(label) in states)


# Assert the canonical source itself still contains the audited decisions,
# protecting these current-client anchors from a stale/manual interpretation.
source_anchors = {
    "freeze expiry and vanish alpha": r"m_freezeEndTick[\s\S]*?m_vanishTime[\s\S]*?m_sprColor\.a",
    "movement path and Asura preset": r"GetNextCellInfo[\s\S]*?m_isAsuraAttack[\s\S]*?m_forceAct\s*=\s*96[\s\S]*?m_forceStateEndTick",
    "idle pet-emotion branch": r"m_petEmotionStartTick[\s\S]*?rand\(\)\s*%\s*100\s*<\s*25[\s\S]*?PetTalkNumber",
    "death corpse gate": r"m_willBeAttackedList\._Size[\s\S]*?SendMsg\([^;]*13[\s\S]*?MakeCorpse",
    "knockback interpolation": r"m_damageDestX[\s\S]*?m_lastProcessStateTime[\s\S]*?m_damageDestZ",
    "casting attack/recharge": r"IsSecondAttack[\s\S]*?SetAction\(this,\s*88[\s\S]*?m_skillRechargeEndTick[\s\S]*?83",
    "shared timestamps and height": r"m_lastProcessStateTime\s*=\s*v38[\s\S]*?m_lastServerTime\s*=\s*v39[\s\S]*?GetHeight",
}
for description, pattern in source_anchors.items():
    check(has(ref, pattern), f"canonical source anchor missing: {description}")

# Required source-to-current branch behavior. Each grouped case arm is checked
# as a whole because adjacent labels in C++ share one body.
global_anchors = {
    "cast freeze expiry runs during actor upkeep": r"ExpireCastMotionFreeze\(\s*timeGetTime\(\)\s*\)",
    "vanish early return and alpha update": r"if\s*\(\s*m_vanishTime\s*!=\s*0\s*\)\s*\{\s*const auto ticksRemaining = ro::timer::TickDelta\(m_vanishTime, timeGetTime\(\)\);\s*if\s*\(ticksRemaining\s*<\s*0\)\s*\{\s*return\s+0;\s*\}\s*const u32 alpha = static_cast<u32>\(ticksRemaining\)\s*>>\s*1;[\s\S]*?m_(?:u28\.)?m_sprColor(?:\.u\.s)?\.a",
}
for description, pattern in global_anchors.items():
    check(has(impl, pattern), f"current implementation mismatch: {description}")

current_anchors = {
    "state 0 idle completion; pet chat explicitly scoped out": (0, r"m_motionType\s*==\s*1[\s\S]*?ProcessMotion\(\)[\s\S]*?Pet chat depends on session tables/data absent from this client and is outside the skill/effect port scope"),
    "state 1 dispatches movement processing": (1, r"ProcessMovementState\(\)"),
    "state 1 legacy stance/screen route explicitly scoped out": (1, r"old stance/screen-specific GID 3 route depends on legacy UI state not represented by the Qt client[\s\S]*?SetState\(0\)"),
    "state 1 applies Asura force tuple and timeout": (1, r"m_isAsuraAttack[\s\S]*?m_forceAct\s*=\s*96[\s\S]*?SetForceAnimEndTick\(\s*3000\s*\)"),
    "states 2/9/12 process then return idle": (2, 9, 12, r"ProcessMotion\(\)[\s\S]*?m_isMotionFinished[\s\S]*?SetState\(0\)"),
    "state 3 waits for attacks, removes cell registration, and makes an independent eligible corpse": (3, r"m_isForceState\s*=\s*0[\s\S]*?ProcessMotion\(\)[\s\S]*?m_willBeAttackedList\.empty\(\)[\s\S]*?UnRegisterPos\(\)[\s\S]*?!m_isPc[\s\S]*?ro::corpse::IsEligible\(m_job, m_objectType\)[\s\S]*?MakeCorpse\(\)[\s\S]*?return\s+0"),
    "state 4 interpolates damage destination from prior process time": (4, r"m_damageDestX[\s\S]*?m_lastProcessStateTime[\s\S]*?m_damageDestZ[\s\S]*?SetState\(0\)"),
    "states 5/7 process motion without added freeze behavior": (5, 7, r"m_isCounter\s*=\s*0[\s\S]*?ProcessMotion\(\)[\s\S]*?m_isMotionFinished[\s\S]*?SetState\(0\)"),
    "state 8 periodically faces target without recharge handling": (8, r"m_targetGid[\s\S]*?%\s*34[\s\S]*?std::atan2[\s\S]*?m_roty\s*=\s*static_cast<float>\(rotation\)"),
    "state 10 clears counter only": (10, r"m_isCounter\s*=\s*0"),
    "state 11 repeats state after motion finishes": (11, r"ProcessMotion\(\)[\s\S]*?SetState\(11\)"),
    "state 13 selects attack action, freezes, then completes recharge": (13, r"IsSecondAttack\([\s\S]*?SetAction\(secondAttack\s*\?\s*88\s*:\s*80[\s\S]*?m_isMotionFreezed\s*=\s*1[\s\S]*?HasSkillRechargeEnded\(timeGetTime\(\)\)[\s\S]*?SendMsg\(this,\s*83"),
    "states 16-28 and 30-42 clear counter and process motion": (*range(16, 29), *range(30, 43), r"m_isCounter\s*=\s*0[\s\S]*?ProcessMotion\(\)"),
}
for description, entry in current_anchors.items():
    *states, pattern = entry
    check(has(current_group(*states), pattern), f"current implementation mismatch: {description}")
movement_lambda = re.search(r"const auto ProcessMovementState\s*=\s*\[[^]]*\]\(\)\s*\{", impl)
check(bool(movement_lambda), "current implementation mismatch: state-1 movement lambda is missing")
if movement_lambda:
    movement_open = impl.index("{", movement_lambda.start())
    depth = 0
    movement_close = -1
    for pos in range(movement_open, len(impl)):
        if impl[pos] == "{":
            depth += 1
        elif impl[pos] == "}":
            depth -= 1
            if depth == 0:
                movement_close = pos
                break
    movement_body = impl[movement_open + 1:movement_close] if movement_close >= 0 else ""
    check(has(movement_body, r"FindActivePathSegment[\s\S]*?m_lastServerTime[\s\S]*?m_dist[\s\S]*?ProcessMotionWithDist\(\)\s*;"),
          "current implementation mismatch: movement lambda lacks path timing, traveled distance, or distance-based motion")
    movement_calls = list(re.finditer(r"ProcessMovementState\s*\(\s*\)", impl))
    state1_start = impl.find("case kMoveStateId:")
    state1_end = impl.find("case 2:", state1_start)
    check(len(movement_calls) == 1 and state1_start < movement_calls[0].start() < state1_end,
          "current implementation mismatch: movement lambda must be called only by source state 1")
check(has(impl, r"m_lastProcessStateTime\s*=\s*timeGetTime\(\)[\s\S]*?m_lastServerTime\s*=\s*serverTime[\s\S]*?if\s*\(\s*posChanged\s*\)[\s\S]*?GetHeight"),
      "current implementation mismatch: common timestamp and conditional terrain-height tail")

# The port combines original CNpc and CPc sprite storage. Player-style state3
# retains its actor as Ref CPc::ProcessState does; generic NPC deaths own a corpse.
corpse_state = (ROOT / "src/world/CorpseState.h").read_text(encoding="utf-8")
check(has(corpse_state, r"job > 28 && job < 4000[\s\S]*?objectType == 9[\s\S]*?job > 6000 && job < 6048"),
      "corpse eligibility must retain original NPC/type9/strict mercenary boundaries")
corpse = (ROOT / "src/world/Corpse.cpp").read_text(encoding="utf-8")
check("CGameObject::Get8Dir(m_roty)" in corpse and "frames < 255.0" in corpse,
      "independent corpse must use generic direction and its source fade lifetime")
check("static_cast<double>(0.041666668f)" in corpse_state and "static_cast<float>" in corpse_state,
      "corpse clock must use the original float multiplier and float storage")
check("m_stateId = 10" not in current_group(3), "corpse must not be replaced by an idle actor state")

# These client-only integrations are allowed to coexist with the source
# state machine, and are required to remain reachable after the port.
integration_anchors = {
    "queued attack dispatch": r"ProcessWillBeAttacked\(\)",
    "current hide-fade integration": r"CancelHideFade\(\)",
    "current effect-state integration": r"ProcessEffectState\(\)",
    "queued hit-wave integration": r"ProcessQueuedHitWave\(\s*(?:\*this)?\s*\)",
    "movement-stall diagnostic integration": r"g_moveStallTraceByGid",
}
for description, pattern in integration_anchors.items():
    check(has(impl, pattern), f"permitted current integration missing: {description}")
check(impl.find("ProcessEffectState()") < impl.find("ProcessWillBeAttacked()"),
      "current ProcessEffectState call must precede queued-hit dispatch as in source OnProcess")

if errors:
    for error in errors:
        print(f"FAIL {error}")
    raise SystemExit(1)
print("PASS ProcessState source inventory and in-scope branch/integration anchors")
print("Documented scope/architecture differences: pet chat data and legacy UI stance route; independent SPR and GR2 corpse lifecycles have separate production acceptance")
