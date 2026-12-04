#!/usr/bin/env python3
"""Verify the current local PK49 Windows package and its pinned test inputs."""

import argparse
import csv
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path
from xml.etree import ElementTree


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "docs/packets/evidence/PK49.01-current-inputs.json"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def verify_file(record, root=ROOT):
    path = root / record["path"]
    require(path.is_file(), f"missing artifact {path}")
    require(path.stat().st_size == record["bytes"], f"size mismatch for {path}")
    require(sha256(path) == record["sha256"], f"SHA-256 mismatch for {path}")
    return path


def verify_candidate(candidate):
    commit = candidate["commit"]
    tree = subprocess.check_output(
        ["git", "rev-parse", "--verify", f"{commit}^{{tree}}"], cwd=ROOT, text=True
    ).strip()
    require(tree == candidate["tree"], "candidate tree differs from the Git source")
    require(candidate["application_cache"]["RO_ENABLE_DEV_DEPLOY"] == "OFF",
            "candidate was configured with development deployment enabled")

    executables = [verify_file(record) for record in candidate["executables"]]
    client, = [path for path in executables if path.name == "open-midgard.exe"]
    for role in ("qt_runtime_config", "client_info", "client_settings", "standalone_picker"):
        verify_file(candidate[role])
    for role in ("colocated_runtime", "asset_archives"):
        for record in candidate[role]:
            verify_file(record)

    platform_plugin = verify_file(candidate["qt_platform_plugin"])
    runtime_inventory = verify_file(candidate["qt_runtime_files"])
    qt_root = client.parent / "thirdparty" / "qt"
    require(platform_plugin.parent == qt_root / "platforms",
            "platform DLL is outside the staged Qt plugins directory")
    for record in json.loads(runtime_inventory.read_text(encoding="utf-8")):
        verify_file(record, qt_root)
    return client


def verify_selected_services(manifest):
    selected = manifest["isolated_selected_reference"]
    require(selected["packetver"] == 20080910, "unexpected selected server packet date")
    binaries = [verify_file(record) for record in selected["executables"]]
    require({path.name for path in binaries} == {"login-server.exe", "char-server.exe", "map-server.exe"}
            and len(binaries) == 3, "missing or duplicate selected service binaries")
    for record in selected["profile_sources"]:
        verify_file(record)
    scenario_manifest = verify_file(manifest["isolated_patched_scenario_manifest"])
    patch_set = json.loads(scenario_manifest.read_text(encoding="utf-8"))
    named_assembly = selected.get("assembly")
    combined = patch_set[named_assembly or "combined_room_password_build"]
    verify_file(combined["source_assembly_tool"])
    assembly = json.loads(verify_file(combined["evidence"]["source_assembly"]).read_text(encoding="utf-8"))
    require(assembly["packet_version"] == combined["packet_version"] == selected["packetver"],
            "server assembly record has a different packet date")
    for record in assembly["patches_in_order"]:
        path = ROOT / record["path"]
        normalized = path.read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(normalized).hexdigest() == record["sha256_lf"],
                f"patch SHA-256 mismatch for {path}")
    for record in selected["executables"]:
        name = Path(record["path"]).name
        service = combined["services"][name]
        require(service["run_copy"]["sha256"] == record["sha256"],
                f"selected {name} differs from the verified server assembly")
        if named_assembly:
            require(service["run_copy"] == record and service["build_output"]["sha256"] == record["sha256"],
                    f"selected {name} does not match the recorded build and staged copy")
            verify_file(service["build_output"])
    for record in combined["run_libraries"]:
        verify_file(record)
    if named_assembly:
        evidence = combined["evidence"]
        require({"source_assembly_log", "configure_log", "build_log"} <= evidence.keys(),
                "named server assembly is missing its build evidence")
        for role, record in evidence.items():
            if role != "source_assembly":
                verify_file(record)


def verify_report(run, candidate):
    name = run["suite"]
    require((run["commit"], run["tree"]) == (candidate["commit"], candidate["tree"]),
            f"{name} report belongs to a different source tree")
    require(run["ctest_exit_code"] == 0 and not run["failing_tests"], f"{name} run did not pass")
    verify_file(run["output"])
    verify_file(run["build_output"])
    if run["configure_output"]:
        verify_file(run["configure_output"])
    report = ROOT / run["report"]
    require(sha256(report) == run["report_sha256"], f"JUnit SHA-256 mismatch for {report}")
    suite = ElementTree.parse(report).getroot()
    cases = list(suite.iter("testcase"))
    require(len(cases) == run["counts"]["tests"] == run["counts"]["passed"] and cases,
            f"{name} passed count differs from the JUnit report")
    require(all(run["counts"][key] == 0 and int(suite.attrib.get(key, 0)) == 0
                for key in ("errors", "failures", "disabled", "skipped")),
            f"{name} report has incomplete or failing results")
    require(all(case.find(tag) is None for case in cases for tag in ("error", "failure", "skipped")),
            f"{name} report contains an incomplete or failing test")
    if name == "application":
        replay, = [case for case in cases if case.attrib.get("name") == "packet_stream_replay_checks"]
        transcript = replay.findtext("system-out", "")
        require(f'"source_commit_at_configure":"{candidate["commit"]}"' in transcript
                and '"source_tree_status_at_configure":"clean"' in transcript,
                "packet replay was configured from a different or dirty source tree")
    return len(cases)


def verify_world_smoke(manifest, client):
    smoke = manifest["isolated_world_smoke"]
    startup = manifest["companion_startup_wire_capture"]
    client_record, = [record for record in manifest["candidate"]["executables"]
                      if Path(record["path"]).name == client.name]
    require(smoke["client_sha256"] == startup["client_sha256"] == client_record["sha256"],
            "world-entry evidence belongs to a different executable")
    evidence = {role: verify_file(record) for role, record in smoke["evidence"].items()}
    timeline = json.loads(verify_file(startup["timeline"]).read_text(encoding="utf-8"))
    require(timeline["client"] == client_record and timeline["run"]["evidence"] == smoke["evidence"],
            "the companion timeline refers to a different world-entry capture")

    trace = evidence["client_trace"].read_text(encoding="utf-8", errors="replace")
    markers = ("active packet profile=packetver23", "map loading finished world='prontera.rsw'",
               "trace recv id=0x02E8 len=26", "trace recv id=0x0087 len=12", "WinMain returning 0")
    require(all(marker in trace for marker in markers)
            and all(f"trace recv id=0x{opcode}" in trace
                    for opcode in (*startup["startup_opcodes"], startup["earlier_delta_opcode"]))
            and "unknown recv packet; disconnecting" not in trace,
            "packaged client trace does not show successful world entry, companion startup and exit")
    modules = evidence["modules"].read_text(encoding="utf-8-sig").splitlines()
    require(len(modules) >= 5 and all(Path(module).is_relative_to(client.parent) for module in modules),
            "world-entry run did not load the staged Qt and MinGW modules")
    if "guild_chat_result" in evidence:
        guild = json.loads(evidence["guild_chat_result"].read_text(encoding="utf-8"))
        request = bytes.fromhex(guild["request"])
        result = bytes.fromhex(guild["result"])
        if "normal_chat_notice_sha256" in guild:
            normal_lines = evidence["emotion_normal_export"].read_bytes().splitlines(keepends=True)
            received_notice = sum(hashlib.sha256(line).hexdigest() == guild["normal_chat_notice_sha256"]
                                  for line in normal_lines) == 1
        else:
            received_notice = "trace recv id=0x015E len=6" in trace
        require(len(request) == 42 and request[:2] == b"\x5d\x01"
                and evidence["c2s_bin"].read_bytes().count(request) == 1
                and result == bytes.fromhex("5e0100000000") and result in evidence["s2c_bin"].read_bytes()
                and received_notice,
                "packaged guild chat capture did not show an exact request and successful result")
        require(all(guild[field] == 0 for field in
                    ("persisted_character_guild", "remaining_guild_rows", "remaining_member_rows")),
                "packaged guild chat run left persisted affiliation or guild records")
    if "emotion_command_result" in evidence:
        emotion = json.loads(evidence["emotion_command_result"].read_text(encoding="utf-8"))
        ids = [605, 548, *range(555, 574), *range(772, 784)]
        require(emotion["client_sha256"] == client_record["sha256"] and emotion["message_ids"] == ids,
                "emotion list evidence belongs to a different executable or message list")
        for role, expected in (("emotion_normal_export", 1), ("emotion_battle_export", 0)):
            lines = evidence[role].read_bytes().splitlines(keepends=True)
            matches = sum(hashlib.sha256(b"".join(lines[i:i + len(ids)])).hexdigest()
                          == emotion["message_list_sha256"] for i in range(len(lines) - len(ids) + 1))
            require(matches == expected, f"unexpected emotion list count in {role}")
        outgoing = evidence["c2s_bin"].read_bytes()
        before = b"emotion-probe-before\0"
        after = b"emotion-probe-after\0"
        require(outgoing.count(before) == outgoing.count(after) == 1,
                "packaged emotion capture is missing its public chat markers")
        first_start = outgoing.rfind(b"\xf3\x00", 0, outgoing.index(before))
        first_end = outgoing.index(before) + len(before)
        require(first_start >= 0 and first_start + int.from_bytes(outgoing[first_start + 2:first_start + 4], "little")
                == first_end, "invalid leading chat frame in the packaged emotion capture")
        last_end = outgoing.index(after) + len(after)
        last_start = outgoing.rfind(b"\xf3\x00", first_end, last_end)
        require(last_start >= first_end and last_start + int.from_bytes(outgoing[last_start + 2:last_start + 4], "little")
                == last_end, "invalid trailing chat frame in the packaged emotion capture")
        between = outgoing[first_end:last_start]
        require(len(between) % 8 == 0 and all(between[i:i + 2] == b"\x89\x00" for i in range(0, len(between), 8)),
                "packaged emotion command emitted a packet other than normal time sync")


def verify_archive_companion_skill(manifest, client, scenario, skill_id, damage_ids, source_prefix, sp_cost=None):
    evidence = {role: verify_file(record) for role, record in manifest[scenario].items()}
    candidate = manifest["candidate"]
    client_record, = [record for record in candidate["executables"] if Path(record["path"]).name == client.name]
    archive_hashes = {Path(record["path"]).name: record["sha256"] for record in candidate["asset_archives"]}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client_record["sha256"] and result["archive_sha256"] == archive_hashes,
            "archive companion skill run used different release inputs")

    before, after = (result["server_samples"][sample] for sample in ("1", "2"))
    target = before[7].to_bytes(4, "little")
    cast = bytes.fromhex(result["cast"])
    if scenario == "archive_mercenary_ground_skill":
        cell_x, cell_y = result["ground_cell"]
        expected_cast = struct.pack("<H3xH2xHxh6xh80x", 0x007E, 2, skill_id, cell_x, cell_y)
    else:
        expected_cast = struct.pack("<HHH", 0x0438, 2, skill_id) + target
    require(cast == expected_cast
            and evidence["c2s_bin"].read_bytes().count(cast) == 1
            and before[:6] == after[:6] and before[7] == after[7] and after[8] < before[8],
            f"{scenario} did not cast the rank 2 skill at the sampled target")
    damage, = [bytes.fromhex(reply) for reply in result["damage_replies"]]
    incoming = evidence["s2c_bin"].read_bytes()
    require(len(damage) == 33 and damage[:2] == bytes.fromhex("de01")
            and int.from_bytes(damage[2:4], "little") in damage_ids
            and source_prefix + damage[4:8] in incoming
            and damage[8:12] == target and int.from_bytes(damage[24:28], "little", signed=True) > 0
            and damage[28:30] == b"\x02\x00" and incoming.count(damage) == 1,
            f"{scenario} did not record rank 2 damage from the companion")
    if scenario == "archive_mercenary_ground_skill":
        confirmation = struct.pack("<HH4shhh", 0x0117, skill_id, damage[4:8], 2, cell_x, cell_y)
        require(incoming.count(confirmation) == 1, f"{scenario} did not confirm the requested ground cell")
    if sp_cost is not None:
        initial_sp = result["initial_sp"]
        sp_updates = result["sp_updates"]
        require(sp_updates and initial_sp - sp_updates[0] == sp_cost
                and bytes.fromhex("a2020700") + sp_updates[0].to_bytes(4, "little") in incoming,
                f"{scenario} did not record the {sp_cost} SP debit")
    else:
        require(before[6] == after[6], f"{scenario} changed the mercenary target")
    trace = evidence["client_trace"].read_bytes()
    require(b"WinMain returning 0" in trace and b"unknown recv packet; disconnecting" not in trace,
            "archive companion skill run did not exit cleanly")


def verify_windows_reproduction_files(record):
    build = json.loads(verify_file(record).read_text(encoding="utf-8"))
    commit_info = subprocess.check_output(
        ["git", "show", "-s", "--format=%T%n%ct", build["source_commit"]], cwd=ROOT, text=True
    ).splitlines()
    require(commit_info == [build["source_tree"], str(build["source_date_epoch"])],
            "independent build tree or timestamp differs from Git")
    executables = build["independent_executables"]
    require(len(executables) == 2 and len({Path(item["path"]).parent for item in executables}) == 2,
            "expected executable outputs from two independent build directories")
    for item in [*executables, build["candidate"]]:
        require(item["sha256"] == build["candidate"]["sha256"], "reproduced Windows executables differ")
        verify_file(item)
    for evidence in build["independent_build_output"].values():
        for item in evidence.values():
            verify_file(item)
    return build


def verify_independent_windows_build(record, candidate):
    build = verify_windows_reproduction_files(record)
    if build["source_commit"] == candidate["commit"]:
        release, = [item for item in candidate["executables"] if Path(item["path"]).name == "open-midgard.exe"]
        require(release == build["candidate"], "current release differs from the independent build artifact")
    verify_file(build["reference_fixture_inventory"])
    for role in ("application_reference_fixture_inventory", "standalone_reference_fixture_inventory"):
        if role in build:
            fixtures = verify_file(build[role])
            for item in json.loads(fixtures.read_text(encoding="utf-8")):
                verify_file(item, fixtures.parent / "source-a")
    for artifacts in build["packaged_runtime_and_archives"].values():
        for item in artifacts:
            verify_file(item)
    world = build["isolated_selected_world"]
    verify_file(world["test_log"])
    selected_trace = verify_file(world["client_trace"])
    artifacts = {Path(item["path"]).name: verify_file(item) for item in world["artifacts"]}
    emotion = json.loads(artifacts["emotion-command-result.json"].read_text(encoding="utf-8"))
    require(emotion["client_sha256"] == build["candidate"]["sha256"],
            "independent build world capture belongs to a different executable")
    if "isolated_chat_map_handoff" in build:
        handoff = build["isolated_chat_map_handoff"]
        require(handoff["client"] == build["candidate"],
                "independent build chat capture belongs to a different executable")
        verify_file(handoff["capture"])
        verify_file(handoff["output"])
    if "alternate_roster_refresh" in build:
        selected = selected_trace.read_text(encoding="utf-8", errors="replace")
        require(selected.count("recv trace id=0x099D size=328") == 1
                and selected.count("recv trace id=0x099D size=4 ") == 1,
                "selected client's 108-byte roster refresh is missing")
        alternate = build["alternate_roster_refresh"]
        require(alternate["client"] == build["candidate"] and alternate["packetver"] == 20100623,
                "rename-capable roster capture belongs to different release inputs")
        for service in alternate["services"]:
            verify_file(service)
        verify_file(alternate["output"])
        trace = verify_file(alternate["trace"]).read_text(encoding="utf-8", errors="replace")
        require(trace.count("recv trace id=0x099D size=340") == 2
                and trace.count("recv trace id=0x099D size=4 ") == 2
                and "trace recv id=0x07D9 len=268" in trace
                and "map loading finished world='prontera.rsw'" in trace
                and "trace recv id=0x0087 len=12" in trace and "WinMain returning 0" in trace,
                "rename-capable client's refresh, map entry, or clean exit is missing")

    runs = build["regression_reports"]
    require(len(runs) == 2 and {run["suite"] for run in runs} == {"application", "standalone"},
            "independent build is missing an application or standalone regression suite")
    source = {"commit": build["source_commit"], "tree": build["source_tree"]}
    counts = [f'{run["suite"]} {verify_report(run, source)} passed' for run in runs]
    normalized = build["normalized_regression"]
    require(normalized["executable"]["sha256"] == build["candidate"]["sha256"],
            "normalized regression executable differs from the clean builds")
    verify_file(normalized["executable"])
    require(verify_report(normalized["replay"], source) == 1, "expected the focused normalized packet replay")
    return ", ".join(counts)


def verify_who_count(record):
    client = verify_file(record["client"])
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == record["client"]["sha256"] and client.name == "open-midgard.exe",
            "WHO capture belongs to a different Windows executable")
    replies = [struct.pack("<HI", 0x00C2, count) for count in (1, 2)]
    incoming = evidence["s2c"].read_bytes()
    require(result["requests"] == ["c100", "c100"]
            and result["replies"] == [reply.hex() for reply in replies]
            and all(incoming.count(reply) == 1 for reply in replies)
            and incoming.index(replies[0]) < incoming.index(replies[1])
            and result["observer_reply_count"] == 0,
            "WHO capture did not record two ordered requester-only count replies")
    normal = [hashlib.sha256(line).hexdigest()
              for line in evidence["normal_export"].read_bytes().splitlines(keepends=True)]
    battle = {hashlib.sha256(line).hexdigest()
              for line in evidence["battle_export"].read_bytes().splitlines(keepends=True)}
    first, second = result["normal_lines_sha256"]
    require(result["message_id"] == 178 and normal.count(first) == normal.count(second) == 1
            and normal.index(first) < normal.index(second) and first not in battle and second not in battle,
            "WHO notices were absent, out of order, or routed to battle chat")


def verify_rankings(record):
    client = verify_file(record["client"])
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == record["client"]["sha256"] and client.name == "open-midgard.exe",
            "ranking capture belongs to a different Windows executable")

    requests = evidence["c2s"].read_bytes()
    replies = evidence["s2c"].read_bytes()
    normal = evidence["normal_export"].read_bytes().splitlines()
    battle = set(evidence["battle_export"].read_bytes().splitlines())
    cases = (
        (0x0217, 0x0219, "Blacksmith"),
        (0x0218, 0x021A, "Alchemist"),
        (0x0225, 0x0226, "Taekwon"),
        (0x0237, 0x0238, "Killer"),
    )
    require(len(result["rankings"]) == len(cases), "expected four captured rankings")
    previous_request = previous_reply = previous_heading = -1
    for ranking, (request_opcode, reply_opcode, title) in zip(result["rankings"], cases):
        request = struct.pack("<H", request_opcode)
        request_offset = ranking["request_stream_offset"]
        reply_offset = ranking["reply_stream_offset"]
        reply = replies[reply_offset:reply_offset + 282]
        require(request_offset > previous_request and reply_offset > previous_reply
                and requests[request_offset:request_offset + 2] == request
                and len(reply) == ranking["reply_length"] == 282
                and reply[:2] == struct.pack("<H", reply_opcode),
                f"{title} ranking request or reply differs from its capture")
        previous_request, previous_reply = request_offset, reply_offset

        rows = [
            [reply[2 + 24 * index:26 + 24 * index].split(b"\0", 1)[0].decode("ascii"),
             struct.unpack_from("<I", reply, 242 + 4 * index)[0]]
            for index in range(10)
        ]
        require(rows == ranking["rows"], f"{title} ranking rows differ from the captured reply")
        heading = f"--- {title} Rank ---".encode()
        require(normal.count(heading) == 1, f"{title} ranking heading is missing or duplicated")
        heading_index = normal.index(heading)
        expected = [heading]
        for index, (character, points) in enumerate(rows, 1):
            prefix = "" if index == 10 else " "
            expected.append(f"{prefix}[ {index} ] {character:>16}  :  {points:4} POINT".encode())
        expected.append(b"--------------------")
        require(heading_index > previous_heading
                and normal[heading_index:heading_index + len(expected)] == expected
                and battle.isdisjoint(expected),
                f"{title} ranking was missing, out of order, or routed to battle chat")
        previous_heading = heading_index


def verify_fame_updates(record):
    client = verify_file(record["client"])
    cases = {
        "blacksmith": (10, 0x021B, 901),
        "alchemist": (18, 0x021C, 902),
        "taekwon": (4046, 0x0224, 926),
    }
    require(set(record["captures"]) == set(cases) and client.name == "open-midgard.exe",
            "expected one Windows fame capture for each selected class")
    for name, (job, opcode, notice) in cases.items():
        evidence = {role: verify_file(item) for role, item in record["captures"][name].items()}
        result = json.loads(evidence["result"].read_text(encoding="utf-8"))
        require(result["client_sha256"] == record["client"]["sha256"]
                and result["job"] == job and result["notice_id"] == notice,
                f"{name} fame capture belongs to different release inputs")
        seed_job, initial = map(int, evidence["seed"].read_bytes().split())
        saved_job, saved_total, online = map(int, evidence["persistence"].read_bytes().split())
        require(seed_job == saved_job == job and initial == result["initial_fame"]
                and saved_total == result["persisted_fame"] == initial + 26 and online == 0,
                f"{name} fame award did not persist at logout")

        incoming = evidence["s2c"].read_bytes()
        award = struct.pack("<Hii", opcode, 37, initial + 37)
        debit = struct.pack("<Hii", opcode, -11, saved_total)
        first, second = result["replies"]
        start, end = first["stream_offset"], second["stream_offset"]
        require(0 <= start < end and incoming[start:start + 10] == award
                and incoming[end:end + 10] == debit,
                f"{name} fame award and debit differ from the captured packets")
        normal = b"".join(evidence["normal_export"].read_bytes().splitlines())
        battle = b"".join(evidence["battle_export"].read_bytes().splitlines())
        awarded, debited = map(bytes.fromhex, result["lines_hex"])
        require(normal.count(awarded) == normal.count(debited) == 1
                and normal.index(awarded) < normal.index(debited)
                and awarded not in battle and debited not in battle,
                f"{name} fame notices were missing, out of order, or routed to battle chat")


def verify_pvp(record):
    verify_file(record["client"])
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == record["client"]["sha256"] and result["points_notice_id"] == 853,
            "PvP capture belongs to different release inputs")

    incoming = evidence["s2c"].read_bytes()
    outgoing = evidence["c2s"].read_bytes()
    captures = {}
    for role, stream in (("requests", outgoing), ("replies", incoming),
                         ("rank_updates", incoming), ("map_properties", incoming)):
        captures[role] = []
        previous = -1
        for item in result[role]:
            frame = bytes.fromhex(item["hex"])
            start = item["offset"]
            require(start > previous and stream[start:start + len(frame)] == frame,
                    f"PvP {role} differ from the captured stream")
            captures[role].append(frame)
            previous = start
    require(captures["requests"] == [struct.pack("<HII", 0x020F, 2001010, 501001)] * 2
            and captures["replies"] == [struct.pack("<HIIiii", 0x0210, 501001, 2001010, 0, 0, 5)] * 2,
            "PvP points exchange differs from the selected profile")
    rank, reset = captures["rank_updates"]
    require(rank == struct.pack("<HIii", 0x019A, 2001010, 1, 1)
            and reset == struct.pack("<HIii", 0x019A, 2001010, 0, 0)
            and b"\x99\x01\x00\x00" in captures["map_properties"]
            and b"\x99\x01\x01\x00" in captures["map_properties"],
            "PvP rank-one update or reset is missing")
    notice = bytes.fromhex(result["points_notice_hex"])
    normal = b"".join(evidence["normal_export"].read_bytes().splitlines())
    battle = b"".join(evidence["battle_export"].read_bytes().splitlines())
    require(normal.count(notice) == 2 and notice not in battle,
            "PvP points notices differ from the packaged chat export")
    trace = evidence["client_trace"].read_bytes()
    require(trace.count(b"LaunchEffect id=159 actor=2001010") == 1
            and b"OnInit world='izlude.rsw'" in trace and b"WinMain returning 0" in trace,
            "PvP marker, destination world, or clean exit is missing from the client trace")


def verify_mvp(record):
    verify_file(record["client"])
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == record["client"]["sha256"],
            "MVP capture belongs to a different Windows executable")
    effect = struct.pack("<HI", 0x010C, 2001010)
    rewards = [effect, struct.pack("<HI", 0x010B, 73), struct.pack("<HH", 0x010A, 501)]
    winner = evidence["winner_s2c"].read_bytes()
    observer = evidence["observer_s2c"].read_bytes()
    require(result["reward_frames"] == [frame.hex() for frame in rewards]
            and result["observer_frames"] == [effect.hex()]
            and winner.startswith(struct.pack("<HI", 0x0283, 2001010))
            and observer.startswith(struct.pack("<HI", 0x0283, 2001011))
            and all(winner.count(frame) == 1 for frame in rewards)
            and observer.count(effect) == 1 and all(frame not in observer for frame in rewards[1:]),
            "MVP effect or direct reward delivery differs from the capture")
    require(evidence["seed"].read_bytes().split() == [b"100", b"0"]
            and evidence["persistence"].read_bytes().split() == [b"173", b"1", b"0"],
            "MVP item and EXP were not persisted at logout")
    experience, item = map(bytes.fromhex, result["notices_hex"])
    normal = b"".join(evidence["normal_export"].read_bytes().splitlines())
    battle = b"".join(evidence["battle_export"].read_bytes().splitlines())
    require(normal.count(experience) == normal.count(item) == 1
            and normal.index(experience) < normal.index(item)
            and experience not in battle and item not in battle,
            "MVP rewards differ from the packaged chat export")
    trace = evidence["client_trace"].read_bytes()
    require(trace.count(b"LaunchEffect id=68 actor=2001010") == 1 and b"WinMain returning 0" in trace,
            "MVP winner effect or clean exit is missing from the client trace")


def verify_chat_map_handoff(record, candidate):
    require(record["client"] == candidate["executables"][0],
            "chat map handoff belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == record["client"]["sha256"],
            "chat map handoff was recorded with a different executable")

    before = b"Chat handoff notice from Prontera"
    after = b"Chat handoff notice from Izlude"
    require(result["broadcasts"] == [before.decode(), after.decode()],
            "chat map handoff did not record both expected broadcasts")
    incoming = evidence["s2c"].read_bytes()
    frames = [struct.pack("<HH", 0x009A, len(message) + 5) + message + b"\0"
              for message in (before, after)]
    require(all(incoming.count(frame) == 1 for frame in frames)
            and incoming.find(frames[0]) < incoming.find(b"\x91\x00izlude.gat") < incoming.find(frames[1]),
            "chat map handoff broadcasts were absent or out of order on the wire")
    for role in ("normal_export", "battle_export"):
        lines = evidence[role].read_bytes().splitlines()
        require(lines.count(before) == lines.count(after) == 1 and lines.index(before) < lines.index(after),
                f"chat map handoff lost or duplicated a broadcast in {role}")
    trace = evidence["client_trace"].read_bytes()
    require(b"OnInit world='izlude.rsw'" in trace and b"WinMain returning 0" in trace,
            "chat map handoff did not enter the destination and exit cleanly")


def verify_public_chat_charset(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "multilingual chat capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "multilingual chat was recorded with a different executable")

    export_line = "Probe Alpha : Café in Prontera"
    payload = b"Probe Alpha : |00Caf\xe9 in Prontera\0"
    headers = {
        "send": ("sender_c2s", struct.pack("<HH", 0x00F3, len(payload) + 4)),
        "echo": ("sender_s2c", struct.pack("<HH", 0x008E, len(payload) + 4)),
        "nearby": ("observer_s2c", struct.pack("<HHI", 0x008D, len(payload) + 8, 2001010)),
    }
    for role, (stream, header) in headers.items():
        frame = header + payload
        require(result[role] == frame.hex() and evidence[stream].read_bytes().count(frame) == 1,
                f"multilingual chat {role} differs from the expected Windows-1252 packet")
    lines = evidence["normal_export"].read_bytes().splitlines()
    require(result["export_line"] == export_line and lines.count(export_line.encode("utf-8")) == 1,
            "multilingual chat export lacks the decoded UTF-8 line")
    trace = evidence["client_trace"].read_bytes()
    require(b"active packet profile=packetver23" in trace
            and b"map loading finished world='prontera.rsw'" in trace and b"WinMain returning 0" in trace,
            "multilingual chat fixture lacked world entry or clean exit")


def verify_isolated_whisper_charset(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "isolated whisper capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated whisper was recorded with a different executable")

    local = b"Probe Alpha"
    remote = b"Charset Observer"
    outgoing_body = b"|00Caf\xe9 secret\0"
    incoming_body = b"|00R\xe9ponse priv\xe9e\0"
    frames = {
        "send": ("sender_c2s", struct.pack("<HH24s", 0x0096, 28 + len(outgoing_body), remote) + outgoing_body),
        "delivery": ("observer_s2c", struct.pack("<HH24s", 0x0097, 28 + len(outgoing_body), local) + outgoing_body),
        "incoming": ("sender_s2c", struct.pack("<HH24s", 0x0097, 28 + len(incoming_body), remote) + incoming_body),
        "ack": ("sender_s2c", struct.pack("<HB", 0x0098, 0)),
    }
    for role, (stream, frame) in frames.items():
        require(result[role] == frame.hex() and evidence[stream].read_bytes().count(frame) == 1,
                f"isolated whisper {role} differs from the expected typed frame")
    observer_send = struct.pack("<HH24s", 0x0096, 28 + len(incoming_body), local) + incoming_body
    require(evidence["observer_c2s"].read_bytes().count(observer_send) == 1,
            "isolated whisper return message is missing the observer's request")
    lines = evidence["normal_export"].read_bytes().splitlines()
    expected_lines = ["( To Charset Observer ) : Café secret".encode("utf-8"),
                      "( From Charset Observer ) : Réponse privée".encode("utf-8")]
    require(result["export_lines"] == [line.decode("utf-8") for line in expected_lines]
            and all(lines.count(line) == 1 for line in expected_lines),
            "isolated whisper transcript differs from the expected exact export")
    trace = evidence["client_trace"].read_bytes()
    require(trace.count(b"whisper send opcode=0x0096 target='Charset Observer'") == 1
            and b"map loading finished world='prontera.rsw'" in trace
            and b"WinMain returning 0" in trace,
            "isolated whisper client trace lacks the exact send, world entry, or clean exit")


def verify_isolated_group_chat_charset(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "isolated group chat capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "group chat charset capture was recorded with a different executable")

    sender_c2s = evidence["sender_c2s"].read_bytes()
    sender_s2c = evidence["sender_s2c"].read_bytes()
    peer_s2c = evidence["peer_s2c"].read_bytes()
    export = evidence["normal_export"].read_bytes().splitlines()
    for channel, opcode in (("party", 0x0108), ("guild", 0x017e)):
        item = result["channels"][channel]
        text = (b"Probe Alpha : |00Caf\xe9 party\0" if channel == "party"
                else b"Probe Alpha : |00R\xe9union de guilde\0")
        expected = {"send": struct.pack("<HH", opcode, len(text) + 4) + text,
                    "echo": (struct.pack("<HHI", opcode + 1, len(text) + 8, 2001010) + text
                             if channel == "party" else
                             struct.pack("<HH", opcode + 1, len(text) + 4) + text)}
        require(item["send"] == expected["send"].hex()
                and item["echo"] == expected["echo"].hex()
                and item["delivery"] == expected["echo"].hex(),
                f"group chat {channel} result differs from the exact frames")
        require(sender_c2s.count(expected["send"]) == 1
                and sender_s2c.count(expected["echo"]) == 1
                and peer_s2c.count(expected["echo"]) == 1,
                f"group chat {channel} frame is missing from a member wire capture")
        line = f"Probe Alpha : {'Café party' if channel == 'party' else 'Réunion de guilde'}"
        require(item["export_line"] == line
                and export.count(line.encode("utf-8")) == 1,
                f"group chat {channel} is absent from the UTF-8 export")
    trace = evidence["client_trace"].read_bytes()
    require(b"active map gameplay send profile=packetver23" in trace
            and b"map loading finished world='prontera.rsw'" in trace
            and b"WinMain returning 0" in trace,
            "group chat charset client trace lacks world entry or clean exit")


def verify_isolated_battle_chat_charset(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "isolated battle chat capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "battle chat charset capture was recorded with a different executable")
    teammate = [bytes.fromhex(value) for value in result["teammate_frames"]]
    opponent = [bytes.fromhex(value) for value in result["opponent_frames"]]
    guild = b"Probe Alpha : |00\xc9quipe via guilde\0"
    battle = b"Probe Alpha : |00Caf\xe9 de bataille\0"
    control = b"Probe Alpha : |00Arena public control\0"
    expected = [struct.pack("<HHI24s", 0x02dc, len(guild) + 32, 2001010, b"Probe Alpha") + guild,
                struct.pack("<HHI24s", 0x02dc, len(battle) + 32, 2001010, b"Probe Alpha") + battle,
                struct.pack("<HHI", 0x008d, len(control) + 8, 2001010) + control]
    require(teammate == expected and opponent == [expected[2]],
            "battle chat teammate or opponent frames differ from the exact transcript")
    lines = ["Probe Alpha : Équipe via guilde", "Probe Alpha : Café de bataille"]
    export = evidence["normal_export"].read_bytes().splitlines()
    require(result["export_lines"] == lines
            and all(export.count(line.encode("utf-8")) == 1 for line in lines),
            "battle chat charset export differs from the exact UTF-8 lines")
    trace = evidence["client_trace"].read_bytes()
    require(b"active map gameplay send profile=packetver23" in trace
            and b"map loading finished world='bat_a01.rsw'" in trace
            and b"WinMain returning 0" in trace,
            "battle chat client trace lacks selected-map entry or clean exit")


def verify_isolated_auction_late_page(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "isolated auction capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated auction was recorded with a different executable")

    events = result["events"]
    poll_order = [
        ("search", 1), ("server_page", 1), ("delivered_page", 1),
        ("search", 2), ("server_page", 2), ("held_page", 2), ("released_page", 2),
        ("search", 3), ("server_page", 3), ("delivered_page", 3),
    ]
    require([(event["event"], event["number"]) for event in events] == poll_order,
            "isolated auction retry sent an extra request or changed the page order")
    ticks = [event["tick_ns"] for event in events]
    require(ticks == sorted(ticks) and ticks[7] > ticks[6]
            and ticks[6] - ticks[5] >= 15_000_000_000
            and abs(result["held_seconds"] - (ticks[6] - ticks[5]) / 1e9) < 0.001,
            "isolated auction page was released before the retry became overdue")
    frames = [bytes.fromhex(event["frame"]) for event in events]
    initial_query = struct.pack("<HHI24sH", 0x0251, 4, 0, b"", 1)
    jellopy_query = struct.pack("<HHI24sH", 0x0251, 4, 0, b"Jellopy", 1)
    require(frames[0] == initial_query and frames[3] == frames[7] == jellopy_query,
            "isolated auction queries differ from the expected page-one requests")
    require(frames[1] == frames[2] and frames[4] == frames[5] == frames[6]
            and frames[8] == frames[9], "isolated auction relay changed a server page")
    expected_row_header = struct.pack("<HHIII24sH", 0x0252, 95, 1, 1, 59603, b"Fixture Vendor", 909)
    require(all(len(frames[i]) == 95 and frames[i].startswith(expected_row_header) for i in (1, 4, 8)),
            "isolated auction reply differs from the seeded one-row Jellopy page")
    for role, indices in (("raw_client", (0, 3, 7)), ("raw_server", (1, 4, 8)),
                          ("delivered", (2, 6, 9))):
        capture = evidence[role].read_bytes()
        expected = [frames[index] for index in indices]
        require(all(capture.count(frame) == expected.count(frame) for frame in set(expected)),
                f"isolated auction replies or queries differ from the {role} capture")
    overdue = evidence["overdue_draw"].read_bytes()
    settled = evidence["settled_draw"].read_bytes()
    require(b"AUCTION_STATUS_AT_DRAW" in overdue
            and b'"No auction reply yet. Re-enter the world to refresh."' in overdue
            and b'\t"Page 1 / 1"' in settled and b"AUCTION_STATUS_AFTER_PAGE" in settled
            and result["status_after_page"] == "Page 1 / 1",
            "isolated auction draw did not clear the overdue warning when the page arrived")
    trace = evidence["client_trace"].read_bytes()
    require(b"active map gameplay send profile=packetver23" in trace
            and b"map loading finished world='prontera.rsw'" in trace
            and b"WinMain returning 0" in trace,
            "isolated auction client trace lacks selected-map entry or clean exit")


def verify_isolated_npc_number_boundary(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "NPC number boundary capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "NPC number boundary was recorded with a different executable")

    expected = (2147483647, -2147483648, -27, 0)
    cases = result["cases"]
    require(len(cases) == len(expected), "NPC number boundary has the wrong number of cases")
    prompt = bytes.fromhex(cases[0]["prompt"])
    require(len(prompt) == 6 and prompt[:2] == struct.pack("<H", 0x0142),
            "NPC number boundary has an invalid prompt frame")
    npc_id, = struct.unpack_from("<I", prompt, 2)
    replies = [struct.pack("<HIi", 0x0143, npc_id, value) for value in expected]
    require(npc_id != 0 and cases == [
        {"prompt": prompt.hex(), "reply": reply.hex(), "script_value": value}
        for reply, value in zip(replies, expected)],
        "NPC number boundary transcript differs from the exact signed 32-bit cases")
    c2s = evidence["sender_c2s"].read_bytes()
    s2c = evidence["sender_s2c"].read_bytes()
    require(s2c.count(prompt) == len(expected) and all(c2s.count(reply) == 1 for reply in replies),
            "NPC number prompts or replies differ from the expected typed frames")
    for value in expected:
        text = f"NPC boundary observed {value}\0".encode("ascii")
        echo = struct.pack("<HHII", 0x02C1, 12 + len(text), 2001010, 0x00B5FFB5) + text
        require(s2c.count(echo) == 1, f"selected server script did not echo NPC number {value}")
    trace = evidence["client_trace"].read_bytes()
    expected_trace = [f"npc input number npc={npc_id} value={value} sent=1".encode("ascii") for value in expected]
    require(all(trace.count(line) == 1 for line in expected_trace)
            and b"WinMain returning 0" in trace,
            "NPC number client trace differs from the exact values or lacks a clean exit")


def verify_isolated_teleport_interval(record, candidate, *, silent=False):
    client = candidate["executables"][0]
    require(record["client"] == client,
            "isolated Teleport capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated Teleport was recorded with a different executable")

    account_id = 2001010
    target_id = result["target"]
    cast = struct.pack("<HHHI", 0x0438, 2, 26, account_id)
    attack = struct.pack("<HIB", 0x0437, target_id, 7)
    hit_header = struct.pack("<HII", 0x02e1, account_id, target_id)
    failure = struct.pack("<HHHHBB", 0x0110, 26, 0, 0, 0, 4)
    chooser = struct.pack("<HH16s16s16s16s", 0x011c, 26, b"Random.gat", b"izlude.gat", b"", b"")
    selection = struct.pack("<HH16s", 0x011b, 26, b"izlude.gat")
    arrival = struct.pack("<H16sHH", 0x0091, b"izlude.gat", 128, 140)
    require(target_id != 0 and result["attack"] == attack.hex() and result["cast"] == cast.hex()
            and result["chooser"] == chooser.hex()
            and result["selection"] == selection.hex() and result["arrival"] == "izlude"
            and 0 <= result["hit_to_cast_ms"] < result["retry_ms"],
            "isolated Teleport result differs from the exact attack, refusal, or destination")

    c2s = evidence["sender_c2s"].read_bytes()
    s2c = evidence["sender_s2c"].read_bytes()
    require(c2s.count(cast) == 2 and c2s.count(selection) == 1
            and 0 <= c2s.find(attack) < c2s.find(cast) < c2s.rfind(cast) < c2s.find(selection),
            "isolated Teleport client capture lacks the attack, retry, or save-point selection")
    require(s2c.count(chooser) == s2c.count(arrival) == 1 and s2c.find(chooser) < s2c.find(arrival),
            "isolated Teleport server capture lacks the chooser or Izlude entry")
    trace = evidence["client_trace"].read_bytes()
    expected = (
        b"map loading finished world='prontera.rsw'",
        b"warp list window skill=26 destinations=2",
        b"map loading finished world='izlude.rsw'",
        b"WinMain returning 0",
    )
    diagnostic = b"skill fail ack opcode=0x0110 skill=26 reason=0 item=0 result=0 cause=4"
    if silent:
        continued_hit = bytes.fromhex(result["continued_hit"])
        walk = bytes.fromhex(result["walk_ack"])
        require(len(continued_hit) == 33 and continued_hit.startswith(hit_header)
                and len(walk) == 12 and walk.startswith(struct.pack("<H", 0x0087))
                and 0 < result["cast_to_continued_hit_ms"] < result["retry_ms"],
                "isolated silent Teleport result lacks a continued hit or walk acknowledgment")
        require(failure not in s2c and diagnostic not in trace
                and b"Skill delay failures are now shown" not in s2c
                and attack in c2s[c2s.find(cast) + len(cast):c2s.rfind(cast)]
                and 0 <= s2c.find(continued_hit) < s2c.find(walk) < s2c.find(chooser)
                and s2c[:s2c.find(continued_hit)].count(hit_header) >= 2,
                "isolated silent Teleport capture lacks continued attacks or recovery without diagnostics")
    else:
        require(result["failure"] == failure.hex() and s2c.count(failure) == 1
                and s2c[:s2c.find(failure)].count(hit_header) >= 2
                and s2c.find(failure) < s2c.find(chooser),
                "isolated Teleport server capture lacks repeated hits or the diagnostic refusal")
        expected = (expected[0], diagnostic, *expected[1:])
    positions = [trace.find(line) for line in expected]
    require(positions[0] >= 0 and positions == sorted(set(positions)),
            "isolated Teleport client trace lacks the refusal, chooser, transfer, or clean exit")


def verify_isolated_warp_portal(record, candidate, *, effects_enabled=False):
    client = candidate["executables"][0]
    require(record["client"] == client, "isolated Warp Portal capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated Warp Portal was recorded with a different executable")

    x, y = result["cell"]
    ground = struct.pack("<H3xH2xHxH6xH", 0x0113, 4, 27, x, y)
    chooser = struct.pack("<HH16s16s16s16s", 0x011c, 27, b"izlude.gat", b"", b"", b"")
    cancel = struct.pack("<HH16s", 0x011b, 27, b"cancel")
    selection = struct.pack("<HH16s", 0x011b, 27, b"izlude.gat")
    arrival = struct.pack("<H16sHH", 0x0091, b"izlude.gat", 128, 140)
    gemstone_delta = struct.pack("<HHH", 0x00af, 2, 1)
    require(result["ground_requests"] == [ground.hex(), ground.hex()]
            and result["chooser"] == chooser.hex() and result["cancel"] == cancel.hex()
            and result["selection"] == selection.hex() and result["arrival"] == arrival.hex(),
            "isolated Warp Portal result differs from the casts, choices, or arrival")
    require(result["gemstone_initial"] == 3 and result["gemstone_final"] == 2
            and result["gemstone_delta"] == gemstone_delta.hex()
            and result["saved_position"] == ["izlude", "128", "140"],
            "isolated Warp Portal result lacks the persisted gemstone count or position")
    portal = bytes.fromhex(result["portal"])
    move = bytes.fromhex(result["entry_walk"])
    require(len(portal) == 16 and portal[:2] == struct.pack("<H", 0x011f)
            and struct.unpack_from("<I", portal, 2)[0] != 0
            and portal[6:] == struct.pack("<IHHBB", 2001010, x, y, 0x81, 1)
            and len(move) == 8 and move[:2] == struct.pack("<H", 0x00a7)
            and ((move[5] << 2) | (move[6] >> 6), ((move[6] & 0x3f) << 4) | (move[7] >> 4)) == (x, y),
            "isolated Warp Portal unit or entry walk differs from the ground target")
    unit_id, = struct.unpack_from("<I", portal, 2)
    activation = struct.pack("<HIBHH", 0x01d7, unit_id, 0, 0x80, 0)
    require(result["activation"] == activation.hex(), "isolated Warp Portal result lacks the unit opening")

    c2s = evidence["sender_c2s"].read_bytes()
    s2c = evidence["sender_s2c"].read_bytes()
    require(c2s.count(ground) == 2 and c2s.count(cancel) == c2s.count(selection) == c2s.count(move) == 1
            and c2s.find(ground) < c2s.find(cancel) < c2s.rfind(ground) < c2s.find(selection) < c2s.find(move),
            "isolated Warp Portal client capture lacks the cancel, recast, or entry walk")
    require(s2c.count(chooser) == 2
            and all(s2c.count(frame) == 1 for frame in (gemstone_delta, portal, activation, arrival))
            and s2c.rfind(chooser) < s2c.find(gemstone_delta) < s2c.find(portal) < s2c.find(activation) < s2c.find(arrival),
            "isolated Warp Portal server capture lacks the offer, single gemstone debit, opening, or transfer")
    trace = evidence["client_trace"].read_bytes()
    prontera = trace.find(b"OnInit world='prontera.rsw'")
    izlude = trace.find(b"OnInit world='izlude.rsw'")
    require(0 <= prontera < izlude < trace.find(b"WinMain returning 0"),
            "isolated Warp Portal client trace lacks world entry, transfer, or clean exit")
    if effects_enabled:
        require(b"isEffectOn=1" in evidence["effects_config"].read_bytes().splitlines()
                and f"LaunchEffect id=317 actor={unit_id}".encode("ascii") in trace,
                "isolated Warp Portal effects run lacks the enabled option or the open portal effect")


def verify_wire_sequence(path, expected, description):
    capture = path.read_bytes()
    require(all(capture.count(frame) == expected.count(frame) for frame in set(expected)),
            f"{description} has incorrect frame counts")
    offset = 0
    for frame in expected:
        position = capture.find(frame, offset)
        require(position >= 0, f"{description} has frames out of order")
        offset = position + len(frame)


def verify_isolated_magnifier_appraisal(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client, "isolated magnifier capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated magnifier appraisal was recorded with a different executable")

    account_id = 2001010
    magnifier_index = result["magnifier_index"]
    knife_index = result["knife_index"]
    require(magnifier_index >= 2 and knife_index >= 2 and magnifier_index != knife_index,
            "isolated magnifier and Knife must occupy distinct inventory indices")
    use = struct.pack("<HHI", 0x0439, magnifier_index, account_id)
    cast = struct.pack("<HHHI", 0x0438, 1, 40, account_id)
    offer = struct.pack("<HHH", 0x0177, 6, knife_index)
    cancel = struct.pack("<Hh", 0x0178, -1)
    selection = struct.pack("<HH", 0x0178, knife_index)
    success = struct.pack("<HHB", 0x0179, knife_index, 0)
    require(result["use"] == use.hex() and result["cast"] == cast.hex()
            and result["offer"] == offer.hex() and result["cancel"] == cancel.hex()
            and result["selection"] == selection.hex() and result["result_ack"] == success.hex(),
            "isolated magnifier result differs from the item use, appraisal, or selection")
    require(result["magnifier_initial"] == 3 and result["magnifier_final"] == 0
            and result["saved_knife"] == ["1201", "1", "1"],
            "isolated magnifier result lacks the persisted identification or consumed stack")
    grants = [bytes.fromhex(value) for value in result["grants"]]
    require(len(grants) == 3 and all(len(grant) == 39 and grant[:4] == struct.pack("<HH", 0x0147, 40)
                                    for grant in grants),
            "isolated magnifier result lacks the three temporary appraisal grants")

    stack_acks = [struct.pack("<HHHIHB", 0x01c8, magnifier_index, 611, account_id, amount, 1)
                  for amount in (3, 2, 1)]
    debit = struct.pack("<HHH", 0x00af, magnifier_index, 1)
    expected_client = [use, cast, cancel, use, cast, selection, use, cast]
    expected_server = [
        stack_acks[0], grants[0], debit, offer,
        stack_acks[1], grants[1], debit, offer, success,
        stack_acks[2], grants[2], debit,
    ]
    for role, expected in (("sender_c2s", expected_client), ("sender_s2c", expected_server)):
        verify_wire_sequence(evidence[role], expected, f"isolated magnifier capture {role}")
    trace = evidence["client_trace"].read_bytes()
    require(0 <= trace.find(b"OnInit world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
            "isolated magnifier trace lacks world entry or clean exit")


def verify_isolated_card_composition(record, candidate):
    client = candidate["executables"][0]
    require(record["client"] == client, "isolated card composition capture belongs to different release inputs")
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["client_sha256"] == client["sha256"],
            "isolated card composition was recorded with a different executable")

    card_index = result["card_index"]
    knife_index = result["knife_index"]
    require(card_index >= 2 and knife_index >= 2 and card_index != knife_index,
            "isolated Drops Card and Knife must occupy distinct inventory indices")
    request = struct.pack("<HH", 0x017a, card_index)
    offer = struct.pack("<HHH", 0x017b, 6, knife_index)
    compose = struct.pack("<HHH", 0x017c, card_index, knife_index)
    ack = struct.pack("<HHHB", 0x017d, knife_index, card_index, 0)
    unequip = struct.pack("<HH", 0x00ab, knife_index)
    unequip_ack = struct.pack("<HHHB", 0x00ac, knife_index, 2, 1)
    time_request = bytes.fromhex(result["time_request"])
    time_reply = bytes.fromhex(result["time_reply"])
    require(result["request"] == request.hex() and result["offer"] == offer.hex()
            and result["compose"] == compose.hex() and result["ack"] == ack.hex()
            and result["unequip"] == unequip.hex() and result["unequip_ack"] == unequip_ack.hex(),
            "isolated card composition result differs from the card, target, or unequip frames")
    require(len(time_request) == 8 and time_request[:2] == struct.pack("<H", 0x0089)
            and len(time_reply) == 6 and time_reply[:2] == struct.pack("<H", 0x007f),
            "isolated card composition result lacks the time-sync exchange after the silent request")
    require(result["saved_inventory"] == ["1201", "1", "0", "4004", "0", "0", "0"],
            "isolated card composition result lacks the persisted socketed Knife")

    verify_wire_sequence(evidence["sender_c2s"], [request, time_request, unequip, request, request, compose],
                         "isolated card composition client capture")
    verify_wire_sequence(evidence["sender_s2c"], [time_reply, unequip_ack, offer, offer, ack],
                         "isolated card composition server capture")
    trace = evidence["client_trace"].read_bytes()
    require(0 <= trace.find(b"OnInit world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
            "isolated card composition trace lacks world entry or clean exit")


def verify_cursed_circle(record):
    require(record["packetver"] == 20080910, "unexpected Cursed Circle server profile")
    tree = subprocess.check_output(
        ["git", "rev-parse", "--verify", f"{record['commit']}^{{tree}}"], cwd=ROOT, text=True
    ).strip()
    require(tree == record["tree"], "Cursed Circle client tree differs from the Git source")
    services = [verify_file(service) for service in record["services"]]
    require(len(services) == 3 and {service.name for service in services}
            == {"login-server.exe", "char-server.exe", "map-server.exe"},
            "Cursed Circle stage lacks one of the selected services")
    for artifact in record["client_files"]:
        verify_file(artifact)
    for patch in record["patches"]:
        normalized = (ROOT / patch["path"]).read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(normalized).hexdigest() == patch["sha256_lf"],
                f"Cursed Circle patch SHA-256 mismatch for {patch['path']}")

    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}
    original_db = evidence["baseline_skill_db"].read_bytes().replace(b"\r\n", b"\n")
    patched_db = evidence["patched_skill_db"].read_bytes().replace(b"\r\n", b"\n")
    start = original_db.index(b"  - Id: 2334\n    Name: SR_CURSEDCIRCLE\n")
    boundary = original_db.index(b"  - Id: 2335\n", start)
    require(patched_db == original_db[:boundary] + b"    Status: CursedCircle_Target\n" + original_db[boundary:],
            "Cursed Circle skill data differs from the pinned one-line status mapping")

    caster, first, final = record["caster_and_targets"]
    def icon(which, actor, active):
        return struct.pack("<HHIB", 0x0196, which, actor, active)

    def pair(source, target, active):
        return struct.pack("<HIII", 0x01D1, source, target, active)

    def stream(path):
        return [(bytes.fromhex(row["bytes"]), row["monotonic"])
                for row in map(json.loads, path.read_text(encoding="ascii").splitlines())]

    sequence = [
        icon(417, first, 1), pair(caster, first, 1), icon(417, final, 1), pair(caster, final, 1),
        icon(416, caster, 1), icon(417, first, 0), pair(final, caster, 0),
        icon(417, final, 0), icon(416, caster, 0),
    ]
    prefixes = (b"\xd1\x01", b"\x96\x01\xa0\x01", b"\x96\x01\xa1\x01")
    observer = [(packet, tick) for packet, tick in stream(evidence["observer"]) if packet.startswith(prefixes)]
    source = stream(evidence["caster"])
    require([packet for packet, _ in observer] == sequence
            == [packet for packet, _ in source if packet.startswith(prefixes)],
            "Cursed Circle staged activation or release differs between the two captures")
    counts = [packet for packet, _ in source if packet.startswith(struct.pack("<HI", 0x01D0, caster))]
    require(counts == [struct.pack("<HIH", 0x01D0, caster, count) for count in (1, 2, 0)],
            "Cursed Circle sphere allocation or consumption differs from the capture")
    initial, first_clear, final_clear = observer[0][1], observer[5][1], observer[-1][1]
    require(1.7 < first_clear - initial < 2.5 and 6.7 < final_clear - initial < 7.3,
            "Cursed Circle first release or natural final expiry fell outside the observed interval")
    require(b"isolated Cursed Circle observer capture complete" in evidence["run_log"].read_bytes(),
            "Cursed Circle observation did not finish cleanly")
    require(b"db/pre-re/skill_db.yml" in evidence["map_server_log"].read_bytes(),
            "Cursed Circle run did not load the staged pre-renewal skill database")
    client_trace = evidence["client_trace"].read_bytes()
    require(0 <= client_trace.find(b"map loading finished world='prontera.rsw'")
            < client_trace.find(b"WinMain returning 0"),
            "Cursed Circle observer did not load the world and exit cleanly")


def verify_npc_progress_stage(record):
    tree = subprocess.check_output(
        ["git", "rev-parse", "--verify", f"{record['commit']}^{{tree}}"], cwd=ROOT, text=True
    ).strip()
    require(tree == record["tree"] and record["packetver"] == 20080910,
            "NPC progress stage has an unexpected source tree or packet profile")
    client = verify_file(record["client"])
    inventory = verify_file(record["package_inventory"])
    for artifact in json.loads(inventory.read_text(encoding="utf-8")):
        verify_file(artifact, client.parent.parent)
    evidence = {role: verify_file(item) for role, item in record["evidence"].items()}

    trace = evidence["client_trace"].read_bytes()
    require(0 <= trace.find(b"LoginSubMode_CharSelect ready")
            < trace.find(b"OnInit world='prontera.rsw'")
            < trace.find(b"map loading finished world='izlude.rsw'")
            < trace.find(b"WinMain returning 0"), "NPC progress stage lacks a complete Windows session")

    def captured_packets(path):
        with path.open(encoding="ascii") as stream:
            for line in stream:
                row = json.loads(line)
                yield bytes.fromhex(row["bytes"]), row["monotonic"]

    server = list(captured_packets(evidence["server_stream"]))
    starts = [(packet, tick) for packet, tick in server if packet[:2] == b"\xf0\x02"]
    require([struct.unpack("<HII", packet)[2] for packet, _ in starts] == [3, 6, 6],
            "NPC progress stage has unexpected gauge durations")
    first, second, third = [tick for _, tick in starts]
    abort, = [tick for packet, tick in server if packet == b"\xf2\x02"]
    completed, = [tick for packet, tick in server if b"Fixture progress completed" in packet]
    accepted_walk, = [tick for packet, tick in server if packet[:2] == b"\x87\x00"]
    warp, = [tick for packet, tick in server if packet.startswith(b"\x91\x00izlude.gat\0")]
    require(all(b"unexpectedly resumed" not in packet for packet, _ in server),
            "The interrupted script resumed after the map transition")

    lengths = {0x0436: 19, 0x007D: 2, 0x008C: 11, 0x0089: 8, 0x00A7: 8, 0x02F1: 2}
    buffer = bytearray()
    client = []
    for segment, tick in captured_packets(evidence["client_stream"]):
        buffer.extend(segment)
        while len(buffer) >= 2:
            opcode, = struct.unpack_from("<H", buffer)
            require(opcode in lengths, f"Unexpected NPC progress stage request {opcode:04X}")
            length = lengths[opcode]
            if len(buffer) < length:
                break
            client.append((opcode, bytes(buffer[:length]), tick))
            del buffer[:length]
    require(not buffer, "NPC progress stage client stream ends with a partial request")
    require([opcode for opcode, _, _ in client[:2]] == [0x0436, 0x007D],
            "NPC progress stage is missing map authentication or loaded acknowledgment")
    finish_ack, abort_ack = [tick for opcode, _, tick in client if opcode == 0x02F1]
    (first_walk, attempt), (retry_walk, retry) = [(packet, tick) for opcode, packet, tick in client if opcode == 0x00A7]
    require(first_walk[-3:] == retry_walk[-3:], "NPC progress retry did not use the same tile")
    require(first + 3 <= finish_ack <= completed < second < attempt <= abort <= abort_ack
            < retry <= accepted_walk < third < warp < third + 6 <= server[-1][1],
            "NPC progress stage timestamps do not prove completion, abort, retry and silent map teardown")

    report = ElementTree.parse(evidence["focused_tests"]).getroot()
    require(report.get("tests") == "2" and report.get("failures") == "0"
            and report.get("disabled") == "0" and report.get("skipped") == "0"
            and {case.attrib["name"] for case in report.findall("testcase") if case.get("status") == "run"}
            == {"packet_npc_progress_checks", "packet_npc_progress_render_checks"},
            "NPC progress stage is missing one of its two passing focused checks")


def verify_focused_windows_reproduction(record):
    build = verify_windows_reproduction_files(record)
    require(set(build["independent_build_output"]) == {"a", "b"},
            "focused Windows reproduction is missing one clean checkout's build record")
    for artifacts in build["independent_build_output"].values():
        configure_arguments = (ROOT / artifacts["configure_arguments"]["path"]).read_text(encoding="utf-8-sig")
        require("-DRO_ENABLE_DEV_DEPLOY=OFF" in configure_arguments.splitlines(),
                "focused Windows reproduction had development deployment enabled")
        require((ROOT / artifacts["epoch"]["path"]).read_text().strip() == str(build["source_date_epoch"]),
                "focused Windows reproduction used a different source epoch")
    for artifacts in build["inventories"].values():
        inventory = verify_file(artifacts)
        for item in json.loads(inventory.read_text(encoding="utf-8")):
            verify_file(item)

    expected_cases = {"packet_combat_send_22_checks", "packet_npc_dialogue_actions_checks"}
    replay = verify_file(build["focused_replay_executable"])
    require(replay.parent == (ROOT / build["independent_executables"][0]["path"]).parent,
            "focused replay did not use the first clean build directory")
    report = ElementTree.parse(verify_file(build["focused_tests"])).getroot()
    cases = report.findall("testcase")
    require(len(cases) == len(expected_cases)
            and {case.attrib["name"] for case in cases if case.get("status") == "run"} == expected_cases
            and all(int(report.get(key, 0)) == 0 for key in ("errors", "failures", "disabled", "skipped"))
            and all(case.find(tag) is None for case in cases for tag in ("error", "failure", "skipped")),
            "focused Windows reproduction report is missing a passing combat or dialogue check")

    markers = {
        "npc_string": b"NPC string Windows capture complete",
        "pvp_chase": b"Diagonal chase Windows capture complete",
    }
    for name, marker in markers.items():
        case = build["isolated_cases"][name]
        require(case["client"] == build["candidate"], f"{name} used a different Windows package")
        evidence = {role: verify_file(item) for role, item in case["evidence"].items()}
        require(marker in evidence["run_log"].read_bytes(), f"{name} did not complete its isolated run")
        trace = evidence["client_trace"].read_bytes()
        require(0 <= trace.find(b"OnInit world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
                f"{name} lacks Windows world entry or clean exit")


def verify_staged_windows_reproduction(record):
    build = verify_windows_reproduction_files(record)
    for artifacts in build["independent_build_output"].values():
        arguments = (ROOT / artifacts["configure_arguments"]["path"]).read_text(encoding="utf-8-sig")
        require("-DRO_ENABLE_DEV_DEPLOY=OFF" in arguments.splitlines(),
                "staged Windows reproduction had development deployment enabled")

    client_dir = (ROOT / build["candidate"]["path"]).parent
    inventory = verify_file(build["package_inputs"])
    inputs = json.loads(inventory.read_text(encoding="utf-8"))
    for item in inputs:
        verify_file(item, client_dir)
    return build, inputs


def verify_isolated_pickup_reproduction(record):
    build, _ = verify_staged_windows_reproduction(record)
    run = build["isolated_pickup"]
    require(run["client"]["sha256"] == build["candidate"]["sha256"],
            "isolated pickup used a different client executable")
    evidence = {name: verify_file(item).read_bytes() for name, item in run.items()
                if name != "client"}
    verify_file(run["client"])
    trace = evidence["client_trace"]
    require(b"[PacketProfile] active map gameplay send profile=packetver23" in trace
            and 0 <= trace.find(b"OnInit world='prontera.rsw'") < trace.find(b"WinMain returning 0")
            and b"unknown recv packet; disconnecting" not in trace,
            "isolated pickup lacks selected-profile world entry and normal exit")
    require(evidence["wire_send"].count(struct.pack("<HHI", 0x00F5, 0, 34)) == 1
            and evidence["wire_send"].count(struct.pack("<HHI", 0x00F5, 0, 35)) == 1
            and evidence["wire_receive"].count(bytes.fromhex("b802488c1e00a20f0100000000000000000000020006")) == 1
            and b"Packaged Windows party loot passed" in evidence["run_log"],
            "isolated pickup is missing the two clicks or the member's loot notice")
    notice = b"Fixture Loot Member has acquired Fabre Card."
    require(evidence["battle_chat"].count(notice) == 1 and notice not in evidence["normal_chat"]
            and evidence["normal_chat"].count(b"You got Pupa Card (1).") == 1,
            "isolated pickup chat exports have the wrong recipients")


def verify_isolated_companion_reproduction(record):
    build, inputs = verify_staged_windows_reproduction(record)
    fixture = verify_file(build["fixture_client"])
    verify_file(build["fixture_settings"])
    require(build["fixture_client"]["sha256"] == build["candidate"]["sha256"],
            "isolated companion test ran a different client executable")
    candidate = {
        "executables": [build["candidate"]],
        "asset_archives": [item for item in inputs if Path(item["path"]).suffix == ".grf"],
    }
    verify_archive_companion_skill(
        {"candidate": candidate, "archive_mercenary_skill": build["archive_mercenary_skill"]},
        fixture, "archive_mercenary_skill", 8207, {8207}, b"\x9b\x02", sp_cost=12)
    result = json.loads(verify_file(build["archive_mercenary_skill"]["result"]).read_text(encoding="utf-8"))
    require(result["cancelled_before_cast"] and result["server_samples"]["0"] == result["server_samples"]["1"],
            "isolated companion cancellation changed the sampled server state")
    run_log = verify_file(build["run_log"])
    require(b"Packaged mercenary cast used learned rank 2" in run_log.read_bytes(),
            "isolated companion fixture did not finish")
    if "regression_reports" in build:
        verify_staged_regression_reports(build)


def verify_staged_regression_reports(build):
    reports = build["regression_reports"]
    application = reports["application"]
    standalone = reports["standalone"]
    require(application["suite"] == "application" and standalone["suite"] == "standalone",
            "staged regression reports have the wrong suite identities")
    executable = reports["application_executable"]
    verify_file(executable)
    require(executable["sha256"] == build["candidate"]["sha256"],
            "application regression executable differs from the staged candidate")

    counts = {}
    for run in (application, standalone):
        suite = run["suite"]
        commit = run["commit"]
        tree = subprocess.check_output(
            ["git", "rev-parse", "--verify", f"{commit}^{{tree}}"], cwd=ROOT, text=True,
        ).strip()
        changes = subprocess.check_output(
            ["git", "diff", "--name-only", build["source_commit"], commit, "--"], cwd=ROOT, text=True,
        ).splitlines()
        require(all(path.startswith(("docs/", "tools/tests/")) or path == "tools/check_packet_release_inputs.py"
                    for path in changes),
                f"{suite} regression source differs from the release candidate outside tests and evidence")
        counts[suite] = verify_report(run, {"commit": commit, "tree": tree})
        for inventory in run["reference_inputs"]:
            references = verify_file(inventory["inventory"])
            source = ROOT / inventory["source"]
            for record in json.loads(references.read_text(encoding="utf-8-sig")):
                verify_file(record, source)

    application_count = counts["application"]
    standalone_count = counts["standalone"]
    print(f"Verified the updated candidate's regression reports. Application {application_count} passed, "
          f"standalone {standalone_count} passed.")


def verify_isolated_combo_reproduction(record, selected_services):
    build, package_inputs = verify_staged_windows_reproduction(record)
    inventory = verify_file(build["reference_inputs"])
    references = json.loads(inventory.read_text(encoding="utf-8-sig"))
    for variant in ("a", "b"):
        for item in references:
            verify_file(item, inventory.parent / f"source-{variant}" / "Ref")

    run = build["isolated_combo"]
    evidence = {name: verify_file(item) for name, item in run.items()}
    require(run["client"]["sha256"] == build["candidate"]["sha256"],
            "isolated combo capture belongs to a different executable")
    for item in package_inputs:
        if item["path"] != "open-midgard.ini":
            verify_file(item, evidence["client"].parent)
    settings = evidence["settings"].read_bytes()
    require(b"MapSendProfile=packetver23" in settings and b"ClientDateOverride=20080910" in settings,
            "isolated combo fixture had the wrong packet profile or client date")
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    expected_services = {Path(item["path"]).name: item["sha256"] for item in selected_services["executables"]}
    require(result["client_sha256"] == run["client"]["sha256"] and result["services"] == expected_services,
            "combo evidence belongs to different release inputs")
    trace = evidence["client_trace"].read_bytes()
    require(b"active map gameplay send profile=packetver23" in trace
            and 0 <= trace.find(b"map loading finished world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
            "combo capture lacks selected-profile world entry and clean exit")

    events = (json.loads(line) for line in evidence["wire"].read_text(encoding="ascii").splitlines())
    ordered_frames = ((event["direction"], event["bytes"]) for event in events)
    sequence = (("server", "triple_delay"), ("server", "triple_attack"), ("fixture", "chain_request"),
                ("server", "chain_delay"), ("server", "chain_hit"), ("fixture", "finish_request"),
                ("server", "finish_hit"))
    for direction, name in sequence:
        require((direction, result[name]) in ordered_frames, f"combo capture is missing the ordered {name} frame")
    actor = result["actor"]
    target = result["target"]
    for skill, name in ((263, "triple_attack"), (272, "chain_hit"), (273, "finish_hit")):
        hit = bytes.fromhex(result[name])
        require(len(hit) == 33 and struct.unpack_from("<HHII", hit) == (0x01DE, skill, actor, target)
                and struct.unpack_from("<i", hit, 24)[0] > 0, f"invalid selected combo damage for skill {skill}")
    delay = bytes.fromhex(result["chain_delay"])
    require(struct.unpack("<HII", delay) == (0x01D2, actor, result["chain_delay_ms"])
            and abs(result["chain_rendered_hold_ms"] - result["chain_delay_ms"]) <= 45
            and abs(result["rendered_hold_ms"] - 100) <= 45,
            "combo poses did not match their separate server and client timers")
    frame = result["frames"]["during"]
    require(frame["sha256"] == run["native_frame"]["sha256"]
            and result["entry_tick_ms_action_motion"][0] <= frame["tick_ms"] < result["exit_tick_ms_action_motion"][0],
            "combo native capture differs from the measured pose frame")


def verify_isolated_guild_booking_reproduction(record, selected_services):
    build, _ = verify_staged_windows_reproduction(record)
    inventory = verify_file(build["reference_inputs"])
    references = json.loads(inventory.read_text(encoding="utf-8-sig"))
    for variant in ("a", "b"):
        for item in references:
            verify_file(item, inventory.parent / f"source-{variant}" / "Ref")

    client_sha = build["candidate"]["sha256"]
    results = {}
    for scenario in ("isolated_booking", "isolated_guild_emblem"):
        run = build[scenario]
        evidence = {name: verify_file(item) for name, item in run.items()}
        result = json.loads(evidence["result"].read_text(encoding="utf-8"))
        require(run["client"]["sha256"] == result["executable_sha256"] == client_sha
                and result["services"] == selected_services["executables"],
                f"{scenario} used different client or server binaries")
        trace = evidence["client_trace"].read_bytes()
        require(b"active map gameplay send profile=packetver23" in trace
                and 0 <= trace.find(b"map loading finished world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
                f"{scenario} did not enter the selected map and exit cleanly")
        results[scenario] = (result, evidence)

    booking, evidence = results["isolated_booking"]
    require(booking["replies"] == ["03080000", "03080200", "03080000"],
            "booking did not succeed, refuse the duplicate and then succeed")
    first, duplicate, delete, last = map(bytes.fromhex, booking["requests"])
    require(first == duplicate and first[:2] == last[:2] == b"\x02\x08"
            and len(first) == len(last) == 18 and last != first and delete == b"\x06\x08\x00\x00",
            "booking did not exercise the actual registration and deletion layouts")
    verify_wire_sequence(evidence["client_wire"], [first, duplicate, delete, last], "booking requests")
    verify_wire_sequence(evidence["server_wire"], list(map(bytes.fromhex, booking["replies"])), "booking results")

    emblem, evidence = results["isolated_guild_emblem"]
    accepted = bytes.fromhex(emblem["accepted_request"])
    rejected = bytes.fromhex(emblem["rejected_request"])
    reply = bytes.fromhex(emblem["emblem_reply"])
    require(accepted != rejected and accepted[:2] == rejected[:2] == b"\x53\x01"
            and reply[:2] == b"\x52\x01" and reply[12:] == accepted[4:]
            and struct.unpack_from("<I", reply, 8)[0] == emblem["version"]
            and emblem["persisted"] == f"{emblem['version']}\t{len(reply) - 12}",
            "emblem capture does not establish the retained approved bitmap")
    verify_wire_sequence(evidence["client_wire"], [accepted, rejected], "emblem requests")
    wire = evidence["server_wire"].read_bytes()
    require(reply in wire and b"transparency" in wire.lower(),
            "emblem capture lacks the accepted bitmap or the server refusal")


def verify_isolated_actor_whisper_reproduction(record, selected_services):
    build, _ = verify_staged_windows_reproduction(record)
    inventory = verify_file(build["reference_inputs"])
    references = json.loads(inventory.read_text(encoding="utf-8-sig"))
    for variant in ("a", "b"):
        for item in references:
            verify_file(item, inventory.parent / f"source-{variant}" / "Ref")

    evidence = {name: verify_file(item) for name, item in build["isolated_actor_whisper"].items()}
    result = json.loads(evidence["result"].read_text(encoding="utf-8"))
    require(result["executable_sha256"] == build["candidate"]["sha256"]
            and result["services"] == selected_services["executables"],
            "actor and whisper capture used different client or server binaries")
    trace = evidence["client_trace"].read_bytes()
    require(b"active map gameplay send profile=packetver23" in trace
            and 0 <= trace.find(b"map loading finished world='prontera.rsw'") < trace.find(b"WinMain returning 0"),
            "actor and whisper capture lacks selected world entry or clean exit")

    name = b"Whisp\xe9r".ljust(24, b"\0")
    actor_id = (2001998).to_bytes(4, "little")
    name_request = bytes.fromhex(result["actor_request"])
    name_reply = bytes.fromhex(result["actor_reply"])
    require(len(name_request) == 11 and name_request[:2] == b"\x8c\x00"
            and name_request[7:] == actor_id
            and len(name_reply) == 102 and name_reply[:30] == b"\x95\x01" + actor_id + name,
            "actor lookup did not preserve the selected profile and raw recipient")

    bodies = (b"Recipient typed message\0", b"Recipient context message\0")
    sent = [bytes.fromhex(frame) for frame in result["requests"]]
    delivered = [bytes.fromhex(frame) for frame in result["peer_deliveries"]]
    expected = [b"\x96\x00" + (28 + len(body)).to_bytes(2, "little") + name + body for body in bodies]
    require(sent == expected and result["replies"] == ["980000", "980000"]
            and len(delivered) == len(bodies)
            and all(frame[:2] == b"\x97\x00" and frame[28:] == body for frame, body in zip(delivered, bodies)),
            "both accented whispers must reach the peer and receive success replies")
    verify_wire_sequence(evidence["client_wire"], [name_request, *sent], "actor and whisper requests")
    acknowledgements = [bytes.fromhex(frame) for frame in result["replies"]]
    verify_wire_sequence(evidence["server_wire"], [name_reply, *acknowledgements], "actor and whisper replies")


def verify_isolated_load_end_reproduction(record, selected_services):
    build, _ = verify_staged_windows_reproduction(record)
    verify_isolated_load_end_runs(build, selected_services)


def verify_isolated_load_end_runs(build, selected_services):
    inventory = verify_file(build["reference_inputs"])
    references = json.loads(inventory.read_text(encoding="utf-8-sig"))
    for variant in ("a", "b"):
        for item in references:
            verify_file(item, inventory.parent / f"source-{variant}" / "Ref")

    runs = build["isolated_load_end"]
    require(set(runs) == {"normal", "resend"}, "expected load-end control and resend runs")
    accept = ("map accepted", "02EB", 13)
    send = ("client load end", "007D", 2)
    actor = ("server actor bootstrap", "0078", 55)
    handoff = {
        "normal": [accept, send, ("forward initial load end", "007D", 2)],
        "resend": [accept, send, send, ("forward client resend", "007D", 2)],
    }
    for name, run in runs.items():
        client_hash = verify_file(run["executable_sha256"]).read_text(encoding="ascii").strip()
        services = json.loads(verify_file(run["observed_services"]).read_text(encoding="utf-8"))
        require(client_hash == build["candidate"]["sha256"] and services == selected_services["executables"],
                f"load-end {name} capture used different client or server binaries")
        events = json.loads(verify_file(run["wire_events"]).read_text(encoding="utf-8"))
        frames = [(row["event"], row["opcode"], row["length"]) for row in events]
        boundary = len(handoff[name])
        require(frames[:boundary] == handoff[name] and len(frames) > boundary
                and all(frame == actor for frame in frames[boundary:]),
                f"load-end {name} wire sequence differs")
        ticks = [row["ms"] for row in events]
        require(ticks == sorted(ticks), f"load-end {name} wire timestamps are out of sequence")
        if name == "resend":
            require(900 <= ticks[2] - ticks[1] < 1650, "load-end resend missed its observed retry window")
        trace = verify_file(run["client_trace"]).read_bytes()
        require(trace.count(b"load end ack opcode=0x007D sent=1") == (2 if name == "resend" else 1)
                and (b"retry load end ack sent=1" in trace) == (name == "resend")
                and b"active map gameplay send profile=packetver23" in trace
                and 0 <= trace.find(b"decoded actor pkt=0x0078")
                < trace.find(b"map loading finished world='prontera.rsw'")
                < trace.find(b"WinMain returning 0"),
                f"load-end {name} trace lacks the expected acknowledgments, actor, or clean exit")


def verify_staged_scenario(name, run, build, selected_services):
    verify_file(run["executable"])
    require(run["executable"]["sha256"] == build["candidate"]["sha256"],
            f"{name} capture used a different client")
    expected_services = {Path(item["path"]).name: item["sha256"] for item in selected_services["executables"]}
    observed_services = {verify_file(item).name: item["sha256"] for item in run["services"]}
    require(observed_services == expected_services, f"{name} capture used different services")
    trace = verify_file(run["client_trace"]).read_bytes()
    config = verify_file(run["configuration"]).read_bytes()
    require(b"unknown recv packet; disconnecting" not in trace
            and b"active map gameplay send profile=packetver23" in trace
            and b"WinMain returning 0" in trace
            and b"ClientDateOverride=20080910" in config and b"MapSendProfile=packetver23" in config,
            f"{name} capture lacks the selected profile or clean exit")
    return trace


def verify_isolated_roster_and_cast_reproduction(record, selected_services):
    build, _ = verify_staged_windows_reproduction(record)
    verify_isolated_load_end_runs(build, selected_services)
    runs = build["isolated_roster_and_cast"]
    require(set(runs) == {"roster", "cast"}, "expected both roster and disguise cast captures")
    traces = {name: verify_staged_scenario(name, run, build, selected_services) for name, run in runs.items()}

    service_log = verify_file(runs["roster"]["map_service_log"]).read_bytes()
    logins = [line.split(b"'")[1] for line in service_log.splitlines() if b"' logged in. (AID/CID:" in line]
    require(logins == [b"Probe Alpha", b"Probe Beta", b"Probe Alpha"], "unexpected character entry order")
    maps = traces["roster"].split(b"map loading finished world='prontera.rsw'")
    require(len(maps) == 4 and all(b"load end ack opcode=0x007D sent=1" in part for part in maps[:3]),
            "expected three world entries with successful load-end sends")
    for index, chunk in enumerate(maps[:3]):
        has_companions = index != 1
        for opcode in (b"022E", b"029B", b"029D", b"02A2"):
            require((b"trace recv id=0x" + opcode in chunk) == has_companions,
                    f"roster entry {index + 1} has unexpected companion startup for {opcode!r}")
    require(all(b"trace recv id=0x0087 len=12" in chunk for chunk in maps[1:3]),
            "Alpha or Beta lacked an acknowledged walk")

    run = runs["cast"]
    wire = [json.loads(line) for line in verify_file(run["map_wire"]).read_text(encoding="utf-8").splitlines()]
    frames = [bytes.fromhex(row["bytes"]) for row in wire if row["origin"] == "server"]
    peer_ack, peer_result = map(bytes.fromhex, json.loads(verify_file(run["observer"]).read_text(encoding="utf-8")))
    real_actor = peer_ack[2:6]
    alias_actor = struct.pack("<i", -int.from_bytes(real_actor, "little"))
    require(peer_ack[:2] == b"\x3e\x01" and peer_result[:2] == b"\xde\x01"
            and peer_result[4:8] == real_actor, "missing the public cast and skill result")
    acknowledgments = [frame for frame in frames if frame.startswith(b"\x3e\x01" + alias_actor)]
    masked_result = peer_result[:4] + alias_actor + peer_result[8:24] + b"\xff" * 4 + peer_result[28:]
    require(len(acknowledgments) == 2 and acknowledgments[0] == peer_ack[:2] + alias_actor + peer_ack[6:]
            and frames.count(peer_result) == frames.count(masked_result) == 1,
            "expected two disguise casts and paired public and masked results")
    require(frames.index(acknowledgments[0]) < frames.index(peer_result) < frames.index(masked_result)
            < frames.index(acknowledgments[1]) < frames.index(b"\xb9\x01" + real_actor)
            < frames.index(b"\x80\x00" + real_actor + b"\x01"),
            "disguise cast, result, cancellation or death arrived out of order")
    cast = traces["cast"]
    actor = str(int.from_bytes(real_actor, "little")).encode()
    alias = str(int.from_bytes(alias_actor, "little")).encode()
    damage, hits = struct.unpack_from("<iH", peer_result, 24)
    canceled = cast.rsplit(b"skill cast ack src=" + alias, 1)[-1]
    require(damage > 0 and hits == 3 and f"damage={damage} div={hits} type=8".encode() in cast
            and cast.count(b"skill cast ack src=" + alias) == 2
            and cast.count(b"skill damage opcode=0x01DE src=" + actor) == 1
            and 0 <= canceled.find(b"SetState state=0 actor=" + alias)
            < canceled.find(b"SetState state=3 actor=" + alias),
            "client did not normalize the cast result or settle the visible disguise before death")
    for screenshot in run["screenshots"]:
        verify_file(screenshot)


def verify_isolated_cutin_and_pickup_reproduction(record, selected_services):
    build, _ = verify_staged_windows_reproduction(record)
    runs = build["isolated_cutin_and_pickup"]
    require(set(runs) == {"cutin", "pickup"}, "expected both cutin and disguise pickup captures")
    traces = {name: verify_staged_scenario(name, run, build, selected_services) for name, run in runs.items()}

    def frames(item):
        rows = (json.loads(line) for line in verify_file(item).read_text(encoding="utf-8").splitlines())
        return [bytes.fromhex(row["bytes"]) for row in rows if row.get("origin", "server") == "server"]

    cutin = runs["cutin"]
    receives = [(frame[2:66].split(b"\0", 1)[0], frame[66]) for frame in frames(cutin["map_wire"])
                if frame.startswith(b"\xb3\x01") and len(frame) == 67]
    require(receives == [(b"kafra_01", 2), (b"kafra_07", 3), (b"kafra_07", 3),
                         (b"fixture_missing_image", 3), (b"kafra_07", 3), (b"", 255),
                         (b"kafra_04", 4), (b"kafra_07", 3), (b"", 255)],
            "cutin shows, replacements and clears differ")
    require(not any(frame.startswith(b"\xa7\x00") for frame in frames(cutin["client_wire"]))
            and verify_file(cutin["observer_count"]).read_text(encoding="ascii").strip() == "0",
            "cutin input moved the player or leaked a SELF packet")
    for image in cutin["screenshots"]:
        verify_file(image)

    pickup = runs["pickup"]
    take = [frame for frame in frames(pickup["client_wire"]) if frame.startswith(b"\xf5\x00")]
    require(len(take) == 1 and len(take[0]) == 8, "expected one item pickup request")
    floor_id = take[0][4:8]
    observed = bytes.fromhex(json.loads(verify_file(pickup["observer"]).read_text(encoding="utf-8")))
    require(len(observed) == 33 and observed[:2] == b"\xe1\x02"
            and observed[6:10] == floor_id and observed[28] == 1,
            "observer did not receive the pickup motion for the requested item")
    receives = frames(pickup["map_wire"])
    awards = [index for index, frame in enumerate(receives)
              if frame.startswith(b"\xd4\x02") and frame[4:8] == struct.pack("<HH", 1, 4003)]
    remove = b"\xa1\x00" + floor_id
    require(receives.count(observed) == receives.count(remove) == len(awards) == 1
            and awards[0] < receives.index(observed) < receives.index(remove),
            "pickup award, motion and removal differ")
    actor = struct.unpack_from("<I", observed, 2)[0]
    alias = (-actor) & 0xFFFFFFFF
    poses = [line.split(b" gid=", 1)[1] for line in traces["pickup"].splitlines()
             if b"pickup after ProcessMotion" in line]
    require(len(poses) == 2 and all(line.startswith(f"{gid} state=5 ".encode())
                                    for line, gid in zip(poses, (actor, alias))),
            "pickup did not animate both canonical and visible actors once")


def verify_isolated_tip_reproduction(record, selected_services, scenario):
    build, inputs = verify_staged_windows_reproduction(record)
    tip_name = "tipOfTheDay_e.txt"
    tip_asset = next((item for item in inputs if item["path"] == tip_name), None)
    require(tip_asset is not None, "command and Tip candidate is missing the installed tip text")
    run = build[scenario]
    trace = verify_staged_scenario(scenario, run, build, selected_services)
    runtime_tip = verify_file(run["tip_text"])
    require(runtime_tip.name == tip_name and run["tip_text"]["sha256"] == tip_asset["sha256"],
            "Tip capture used different tip text")
    wire = (json.loads(line) for line in verify_file(run["client_wire"]).read_text(encoding="utf-8").splitlines())
    frames = [bytes.fromhex(row["bytes"]) for row in wire]
    require(b"map loading finished world='prontera.rsw'" in trace
            and not any(frame.startswith(b"\xa7\x00") for frame in frames),
            "Tip scenario failed world entry or sent a walk request")
    chats = [frame[4:] for frame in frames if frame.startswith(b"\xf3\x00")]
    if scenario == "isolated_where_and_tip":
        require(frames.count(b"\x7d\x00") == 2
                and chats == [b"Fixture Gear Owner : @warp izlude 130 112\x00"]
                and b"map loading finished world='izlude.rsw'" in trace,
                "Where missed the Izlude handoff or sent public chat in addition to the warp")
        server_wire = verify_file(run["server_wire"]).read_text(encoding="utf-8").splitlines()
        transfers = [bytes.fromhex(row["bytes"]) for row in map(json.loads, server_wire)
                     if row["origin"] == "server" and row["bytes"].startswith("9100")]
        require([(frame[2:18].split(b"\x00", 1)[0], struct.unpack_from("<HH", frame, 18))
                 for frame in transfers] == [(b"prontera.gat", (154, 150)), (b"izlude.gat", (130, 112))],
                "Where transfer used different maps or coordinates")
    else:
        require(frames.count(b"\x7d\x00") == 1 and not chats,
                "command and Tip scenario used an unexpected load acknowledgement or public chat packet")
        if "server_wire" in run:
            verify_file(run["server_wire"])
    for image in run["screenshots"]:
        verify_file(image)
    return build


def verify_deployed_identities(paths, client, selected_services):
    services = {Path(record["path"]).name: record for record in selected_services["executables"]}
    expected = (("client", client), ("login", services["login-server.exe"]),
                ("character", services["char-server.exe"]), ("map", services["map-server.exe"]))
    mismatches = []
    for path, (role, record) in zip(paths, expected):
        if not path.is_file():
            mismatches.append(role)
            print(f"{role} unavailable at {path}")
            continue
        actual = sha256(path)
        if actual != record["sha256"]:
            mismatches.append(role)
            print(f"{role} mismatch {actual} (expected {record['sha256']})")
        else:
            print(f"{role} match {actual}")
    require(not mismatches, f"deployed executable identity did not match for {', '.join(mismatches)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deployed", nargs=4, type=Path, metavar=("CLIENT", "LOGIN", "CHAR", "MAP"),
                        help="also compare the supplied deployed executables to the current stage")
    args = parser.parse_args()
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    require(manifest["schema"] == 1, "unsupported release input schema")
    candidate = manifest["candidate"]
    client = verify_candidate(candidate)
    verify_selected_services(manifest)
    verify_world_smoke(manifest, client)
    if "archive_companion_skill" in manifest:
        verify_archive_companion_skill(manifest, client, "archive_companion_skill",
                                       8013, (14, 19, 20, 90), bytes.fromhex("30020000"))
    if "archive_mercenary_skill" in manifest:
        verify_archive_companion_skill(manifest, client, "archive_mercenary_skill",
                                       8207, (8207,), bytes.fromhex("9b02"), sp_cost=12)
    if "archive_mercenary_ground_skill" in manifest:
        verify_archive_companion_skill(manifest, client, "archive_mercenary_ground_skill",
                                       8208, (8208,), bytes.fromhex("9b02"), sp_cost=15)
    if "isolated_who_count" in manifest:
        verify_who_count(manifest["isolated_who_count"])
    if "isolated_rankings" in manifest:
        verify_rankings(manifest["isolated_rankings"])
    if "isolated_fame_updates" in manifest:
        verify_fame_updates(manifest["isolated_fame_updates"])
    if "isolated_pvp" in manifest:
        verify_pvp(manifest["isolated_pvp"])
    if "isolated_mvp" in manifest:
        verify_mvp(manifest["isolated_mvp"])
    if "isolated_chat_map_handoff" in manifest:
        verify_chat_map_handoff(manifest["isolated_chat_map_handoff"], candidate)
    if "isolated_public_chat_charset" in manifest:
        verify_public_chat_charset(manifest["isolated_public_chat_charset"], candidate)
    if "isolated_whisper_charset" in manifest:
        verify_isolated_whisper_charset(manifest["isolated_whisper_charset"], candidate)
    if "isolated_npc_number_boundary" in manifest:
        verify_isolated_npc_number_boundary(manifest["isolated_npc_number_boundary"], candidate)
    if "isolated_group_chat_charset" in manifest:
        verify_isolated_group_chat_charset(manifest["isolated_group_chat_charset"], candidate)
    if "isolated_battle_chat_charset" in manifest:
        verify_isolated_battle_chat_charset(manifest["isolated_battle_chat_charset"], candidate)
    if "isolated_auction_late_page" in manifest:
        verify_isolated_auction_late_page(manifest["isolated_auction_late_page"], candidate)
    if "isolated_teleport_interval" in manifest:
        verify_isolated_teleport_interval(manifest["isolated_teleport_interval"], candidate)
    if "isolated_teleport_silent" in manifest:
        verify_isolated_teleport_interval(manifest["isolated_teleport_silent"], candidate, silent=True)
    if "isolated_warp_portal" in manifest:
        verify_isolated_warp_portal(manifest["isolated_warp_portal"], candidate)
    if "isolated_warp_portal_effects" in manifest:
        verify_isolated_warp_portal(manifest["isolated_warp_portal_effects"], candidate, effects_enabled=True)
    if "isolated_magnifier_appraisal" in manifest:
        verify_isolated_magnifier_appraisal(manifest["isolated_magnifier_appraisal"], candidate)
    if "isolated_card_composition" in manifest:
        verify_isolated_card_composition(manifest["isolated_card_composition"], candidate)
    if "isolated_cursed_circle" in manifest:
        verify_cursed_circle(manifest["isolated_cursed_circle"])
    if "isolated_npc_progress" in manifest:
        verify_npc_progress_stage(manifest["isolated_npc_progress"])
    if "focused_windows_reproduction" in manifest:
        verify_focused_windows_reproduction(manifest["focused_windows_reproduction"])
    if "isolated_pickup_reproduction" in manifest:
        verify_isolated_pickup_reproduction(manifest["isolated_pickup_reproduction"])
    if "isolated_companion_reproduction" in manifest:
        verify_isolated_companion_reproduction(manifest["isolated_companion_reproduction"])
    if "isolated_combo_reproduction" in manifest:
        verify_isolated_combo_reproduction(manifest["isolated_combo_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_guild_booking_reproduction" in manifest:
        verify_isolated_guild_booking_reproduction(
            manifest["isolated_guild_booking_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_actor_whisper_reproduction" in manifest:
        verify_isolated_actor_whisper_reproduction(
            manifest["isolated_actor_whisper_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_load_end_reproduction" in manifest:
        verify_isolated_load_end_reproduction(
            manifest["isolated_load_end_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_roster_and_cast_reproduction" in manifest:
        verify_isolated_roster_and_cast_reproduction(
            manifest["isolated_roster_and_cast_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_cutin_and_pickup_reproduction" in manifest:
        verify_isolated_cutin_and_pickup_reproduction(
            manifest["isolated_cutin_and_pickup_reproduction"], manifest["isolated_selected_reference"])
    if "isolated_command_and_tip_reproduction" in manifest:
        verify_isolated_tip_reproduction(manifest["isolated_command_and_tip_reproduction"],
            manifest["isolated_selected_reference"], "isolated_command_and_tip")
    if "isolated_tip_encoding_reproduction" in manifest:
        verify_isolated_tip_reproduction(manifest["isolated_tip_encoding_reproduction"],
            manifest["isolated_selected_reference"], "isolated_tip_encoding")
    current_stage = None
    if "isolated_where_and_tip_reproduction" in manifest:
        current_stage = verify_isolated_tip_reproduction(manifest["isolated_where_and_tip_reproduction"],
            manifest["isolated_selected_reference"], "isolated_where_and_tip")
        verify_isolated_card_composition(current_stage["isolated_desktop_card_composition"],
            {"executables": [current_stage["candidate"]]})
    for record in manifest["tracked_inputs"]:
        verify_file(record)
    tracker = json.loads((ROOT / "docs/packets/state.json").read_text(encoding="utf-8"))
    open_steps = {name for name, step in tracker["steps"].items() if step["status"] != "COMPLETED"}
    require(open_steps == set(manifest["baseline_open_steps"]), "manifest gate list differs from the packet tracker")
    with (ROOT / "docs/packets/coverage.csv").open(encoding="utf-8", newline="") as stream:
        unresolved = {row["discovery_id"] for row in csv.DictReader(stream) if row["classification"] == "UNREVIEWED"}
    require(unresolved == set(manifest["unreviewed_selected_discovery_ids"]),
            "manifest discovery gates differ from the packet coverage ledger")
    runs = manifest["test_runs"]
    require(len(runs) == 2 and {run["suite"] for run in runs} == {"application", "standalone"},
            "expected one application and one standalone test report")
    counts = [f'{run["suite"]} {verify_report(run, candidate)} passed' for run in runs]
    print(f"Verified the local staged Windows executable {client.relative_to(ROOT)}")
    print(f"Source {candidate['commit']} and selected 20080910 services")
    print(", ".join(counts))
    print("Verified packaged world-entry evidence and replay source provenance.")
    if "isolated_cursed_circle" in manifest:
        print("Verified the separately staged Cursed Circle package and paired expiry captures.")
    if "isolated_npc_progress" in manifest:
        print("Verified the separately staged NPC progress package, Windows session and two focused checks.")
    if "focused_windows_reproduction" in manifest:
        print("Verified the newer reproducible Windows candidate and its focused dialogue and combat evidence.")
    if "isolated_pickup_reproduction" in manifest:
        print("Verified the reproducible Windows candidate for isolated world entry and shared pickup.")
    if "isolated_companion_reproduction" in manifest:
        print("Verified the newer reproducible Windows candidate and its isolated mercenary cast.")
    if "isolated_combo_reproduction" in manifest:
        print("Verified the reproducible Windows candidate and its isolated Chain Combo and Combo Finish poses.")
    if "isolated_guild_booking_reproduction" in manifest:
        print("Verified the reproducible Windows candidate and its isolated guild emblem and party booking cases.")
    if "isolated_actor_whisper_reproduction" in manifest:
        print("Verified the reproducible Windows candidate and its isolated actor lookup and whisper cases.")
    if "isolated_load_end_reproduction" in manifest:
        print("Verified the reproducible Windows candidate and its isolated load-end resend and control runs.")
    if "isolated_roster_and_cast_reproduction" in manifest:
        print("Verified the Windows candidate's load-end, companion roster and disguise cast captures.")
    if "isolated_cutin_and_pickup_reproduction" in manifest:
        print("Verified the Windows candidate's cutin input and disguise pickup captures.")
    if "isolated_command_and_tip_reproduction" in manifest:
        print("Verified the Windows candidate's command-list and Tip captures.")
    if "isolated_tip_encoding_reproduction" in manifest:
        print("Verified the refreshed Windows candidate and its Tip encoding captures.")
    if "isolated_where_and_tip_reproduction" in manifest:
        print("Verified the Windows candidate's Tip, Where and inventory double-click captures.")
    if "independent_windows_reproduction" in manifest:
        counts = verify_independent_windows_build(manifest["independent_windows_reproduction"], candidate)
        print(f"Verified the independent Windows builds and their regression reports. {counts}")
    if args.deployed:
        require(current_stage is not None, "the current Windows stage is missing from the release manifest")
        verify_deployed_identities(args.deployed, current_stage["candidate"], manifest["isolated_selected_reference"])
    print("Deployed acceptance requires its own observations.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, ElementTree.ParseError) as exc:
        sys.exit(f"Release input check failed: {exc}")
