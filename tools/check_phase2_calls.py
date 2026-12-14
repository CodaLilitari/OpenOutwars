"""Check private Mik01 call counters and the batch 154 through 170 controls.

Python 3, standard library. Pass the software run, Direct3D run and
saved build directory. Hook membership comes from that build and its
startup logs. Function and import names come from the selected source
tree. --details lists observed targets, with before/during/after counts.
This only measures the instrumented adapters up to the loading return.
"""

import argparse
import json
from pathlib import Path
import re
import struct

from check_mik01 import fields, one, require, verify
from phase2_inventory import (
    PROXY, ROOT, SYMBOLS, TEXT_END, TEXT_START, hook_records, imports, inventory,
    supplemental_inventory,
)


CD = 0x4CE89C
RATE = 0x4CC5DC
CLOCK = 0x4CC38C
CLIP = 0x4D5BD4
TRANSFORMS = (0x4C5500, 0x4C5554, 0x4C55E8, 0x4C5624, 0x4C57DC, 0x4E1AE4)
NEW = (RATE, CLOCK, CLIP, *TRANSFORMS, 0x4D94B0, 0x4D99A0, 0x4E74A4, 0x4E7B1C)


BOUNDS = 0x4DE950
RESET = 0x4CD1D4
DEVICE = 0x4D03CC
CHANNEL = 0x4D1BD0


CORNER = 0x4D7270
GRADIENTS = 0x4D5E70
SOFTWARE = 0x4D638C
D3D = 0x4D7950
PACKET_ENTRIES = {
    0x4CC834: "current_node", CORNER: "project_corner",
    GRADIENTS: "polygon_gradients", SOFTWARE: "packet_software",
    D3D: "packet_d3d", 0x4E8000: "rgb_to_pixel16",
}


def check_packets(lines, counts, installed, direct3d):
    """Compare every monitored mesh call or check actual entry coverage."""
    def total(addr):
        return sum(counts.get(addr, ()))

    active, inactive = (D3D, SOFTWARE) if direct3d else (SOFTWARE, D3D)
    require(total(active) > 0 and total(inactive) == 0 and total(CORNER) > 0
            and (total(GRADIENTS) == 0) == direct3d, "Unexpected polygon route")
    if not installed.isdisjoint(PACKET_ENTRIES):
        require(installed.issuperset(PACKET_ENTRIES)
                and not any(s.startswith(("PACKETS ", "CHECK", "CHANNELS ")) for s in lines),
                "Partial packet installs or comparison mixed into replacement run")
        hits = {}
        for addr, name in PACKET_ENTRIES.items():
            hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
            require(hits[addr] >= total(addr), f"Missing entry hits for {name}")
        return ", ".join(f"{name} {hits[a]}" for a, name in PACKET_ENTRIES.items())

    raw = fields(one(lines, "PACKETS "))
    c = {key: int(raw[key]) for key in
         ("pass", "reject", "grad", "line", "affine", "persp", "solid", "d3d", "skipped")}
    attrs = fields(one(lines, "CHANNELS "))
    uv = sum(int(attrs[k]) for k in ("raw", "inset", "wrap"))
    require(min(c.values()) >= 0 and c["skipped"] == 0
            and all(fields(one(lines, f"CHECK{i} "))["bad"] == "0" for i in range(4)),
            "Polygon comparison failed or skipped")
    require(c["pass"] + c["reject"] == total(CORNER) and c["pass"] > 0
            and c["grad"] == total(GRADIENTS), "Corner or gradient count mismatch")
    sw = c["affine"] + c["persp"] + c["solid"]
    require(sw + (0 if direct3d else c["line"]) == total(SOFTWARE)
            and c["d3d"] + (c["line"] if direct3d else 0) == total(D3D)
            and 0 <= uv <= c["d3d"] and (uv > 0) == direct3d
            and all(0 <= int(attrs[k]) <= c["grad"] for k in ("light", "reproj")),
            "Packet count mismatch")
    return (f"{total(CORNER)} corners, {c['grad']} gradients, "
            f"{total(active)} packets, {uv} textured Direct3D polygons")


POINT, SEGMENT, UV_PAIR, UV_WAVES = 0x4D6E10, 0x4D6F40, 0x4D7504, 0x4D77AC
SPRITE_ENTRIES = {
    POINT: "sprite_point", SEGMENT: "sprite_segment", UV_PAIR: "uv_pair", UV_WAVES: "uv_waves",
}


def check_sprites(lines, counts, installed):
    def total(addr):
        return sum(counts.get(addr, ()))

    require(total(POINT) > 0 and total(SEGMENT) > 0, "Missing sprite path")
    if not installed.isdisjoint(SPRITE_ENTRIES):
        require(installed.issuperset(SPRITE_ENTRIES)
                and not any(s.startswith("SPRITE") for s in lines),
                "Partial sprite installs or mixed control")
        hits = {}
        for addr, name in SPRITE_ENTRIES.items():
            hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
            require(hits[addr] >= total(addr), f"Missing entry hits for {name}")
        return ", ".join(f"{name} {hits[a]}" for a, name in SPRITE_ENTRIES.items())

    rec = fields(one(lines, "SPRITE "))
    require(rec["skipped"] == "0"
            and all(fields(one(lines, f"SPRITE{i} "))["bad"] == "0" for i in range(4)),
            "Sprite comparison failed or skipped")
    require(int(rec["point"]) == total(POINT) and int(rec["segment"]) == total(SEGMENT)
            and 0 <= int(rec["near"]) <= total(POINT)
            and 0 <= int(rec["rejected"]) <= total(SEGMENT), "Sprite totals disagree")
    # These calls come from the synthetic input loop inside the test process.
    # Do not credit them as naturally occurring UV calls on this mission.
    require(int(rec["pairs"]) == int(rec["waves"]) == 4096
            and total(UV_PAIR) >= 4096 and total(UV_WAVES) >= 4096,
            "Missing synthetic UV cases")
    return (f"{total(POINT)} points, {total(SEGMENT)} segments, "
            "4096 synthetic comparisons per UV function")


QUEUE_UPDATE, QUEUE_SUBMIT = 0x4CCCD8, 0x4CCDE0
QUEUE_ENTRIES = {
    0x4CCC00: "sound_queue_init", 0x4CCC7C: "sound_first_empty",
    0x4CCCAC: "sound_count_id", QUEUE_UPDATE: "sound_update",
    QUEUE_SUBMIT: "sound_submit", 0x4CD044: "sound_stop_request",
    0x4CD1B8: "sound_clear_slot", 0x4CD22C: "sound_sweep",
    0x4CD280: "sound_flush_slots", 0x4D1DD4: "sound_refresh",
}


def check_queue(lines, counts, installed):
    """Distinguish muted fixtures, live queue comparisons and mixer calls."""
    def total(addr):
        return sum(counts.get(addr, ()))

    require(total(QUEUE_UPDATE) > 0 and total(QUEUE_SUBMIT) > 0, "Missing sound requests")
    if installed.isdisjoint(QUEUE_ENTRIES):
        require(not any(s.startswith(("MIX ", "QFIX ", "QDIFF ")) for s in lines),
                "Unexpected mixer results or queue differences")
        rec = fields(one(lines, "QUEUE "))
        require(int(rec["update"]) == total(QUEUE_UPDATE)
                and int(rec["submit"]) == total(QUEUE_SUBMIT)
                and rec["bad"] == rec["errors"] == "0"
                and int(rec["fixtures"]) == 256 * len(QUEUE_ENTRIES),
                "Missing or differing queue comparisons")
        require(0 <= int(rec["taken"]) <= int(rec["alloc"]) <= total(QUEUE_SUBMIT)
                and 0 <= int(rec["hits"]) <= total(QUEUE_UPDATE) + total(QUEUE_SUBMIT),
                "Invalid queue outcomes")
        return (f'Queue comparisons {rec["update"]} updates, {rec["submit"]} submissions, '
                f'{rec["fixtures"]} muted fixtures')

    require(installed.issuperset(QUEUE_ENTRIES)
            and not any(s.startswith("QUEUE ") for s in lines),
            "Partial queue installs or mixed control")
    hits = {}
    for addr, name in QUEUE_ENTRIES.items():
        hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
        require(hits[addr] >= total(addr), f"Missing entries for {name}")
    rec = fields(one(lines, "MIX "))
    for key, addr in [("update", 0x4D1448), ("alloc", 0x4D0BAC), ("stop", 0x4D1870)]:
        require(int(rec[key]) == total(addr) > 0, f"Inconsistent mixer {key} calls")
    require(rec["unknown"] == "0" and 0 <= int(rec["accepted"]) <= int(rec["alloc"])
            and 0 < int(rec["active"]) <= hits[0x4D1DD4]
            and 20 * int(rec["active"]) <= int(rec["queries"])
            and hits[0x4CD22C] <= total(0x4D1DD4)
            and hits[0x4CD280] == total(0x4D1AA8) > 0,
            "Inconsistent mixer state or refresh counts")
    return (f'Mixer calls {rec["update"]} updates, {rec["accepted"]}/{rec["alloc"]} '
            f'allocations accepted, {rec["stop"]} stops, {rec["active"]} active refreshes')


OBJECT, PLAYER, ACTOR, VIEW, NODE = 0x452100, 0x474640, 0x49E128, 0x4CCAA8, 0x4CCB00
DISPATCH = {
    OBJECT: "dispatch_object", PLAYER: "dispatch_player", ACTOR: "dispatch_actor",
    VIEW: "view_transform", NODE: "dispatch_node", 0x4CCB20: "selector_reset",
    0x4CCB58: "selector_parent", 0x4CCB6C: "selector_bind", 0x4CCB88: "selector_attach",
    0x4CCBA8: "selector_child", 0x4CCBC4: "selector_set", 0x4E1D00: "view_offset",
    0x4E1D20: "view_basis",
}
CALLBACK = 0x44425C
VIRTUALS = (0x432704, 0x448730)


def indirect_calls(lines):
    """The pointer counters have no phase breakdown. Keep them separate."""
    result = {}
    for line in lines:
        if not line.startswith("INDIRECT "):
            continue
        _, address, count = line.split()
        addr = int(address, 16)
        require(addr not in result and TEXT_START <= addr < TEXT_END and int(count) > 0,
                "Duplicate or invalid callback target")
        result[addr] = int(count)
    return result


TRACK_ENTRIES = {
    0x4169B8: "track_step", 0x416BBC: "track_update",
    0x432704: "dispatch_object_frame", 0x448730: "dispatch_object_track",
    0x453540: "object_frame_flag",
}


def check_tracks(lines, counts, installed):
    """Compare only virtual calls routed through the monitored dispatcher."""
    calls = indirect_calls(lines)
    require(set(VIRTUALS) <= calls.keys() and not any(s.startswith("TRACKDIFF ") for s in lines),
            "Missing or differing virtual method results")
    if installed.isdisjoint(TRACK_ENTRIES):
        r = {k: int(v) for k, v in fields(one(lines, "TRACK ")).items()}
        require(r["bad"] == 0 and r["fixtures"] == 480
                and r["object"] == calls[0x432704] and r["track"] == calls[0x448730]
                and 0 < r["pending"] <= r["active"] <= r["track"]
                and 0 < r["sound"] <= r["frame"] <= r["object"]
                and 0 < r["children"] <= 2 * (r["active"] + r["frame"])
                and 0 < r["modes"] <= 255, "Incomplete virtual method comparisons")
        require(not any(s.startswith(f"ENTRY {name} ") for name in TRACK_ENTRIES.values()
                        for s in lines), "Unexpected entry in original track control")
        return (f'Track checks {r["track"]} tracks, {r["object"]} frame objects, '
                f'{r["sound"]} sound requests, active state mask {r["modes"]:#04x}')

    require(installed.issuperset(TRACK_ENTRIES) and not any(s.startswith("TRACK ") for s in lines),
            "Partial track hooks or mixed control")
    extra = []
    for addr, name in TRACK_ENTRIES.items():
        hits = int(one(lines, f"ENTRY {name} ").split()[2])
        seen = sum(counts.get(addr, ())) + calls.get(addr, 0)
        require(hits >= seen, f"Missing track entries for {name}")
        if addr in VIRTUALS:
            extra.append(f"{addr:06X} {hits} ({hits - seen} outside counted calls)")
    return "Track entries " + ", ".join(extra)


LOOP_ENTRIES = {
    0x433F1C: "mission_overlay_enabled",
    0x44A870: "overlay_set_104",
    0x46CFEC: "mission_menu_active",
    0x46E008: "player_setup_enable",
    0x46E010: "player_setup_disable",
    0x46E4C0: "player_body",
    0x484E8C: "triggers_pause",
    0x484E94: "triggers_resume",
    0x4CC55C: "frame_count_get",
    0x4DB2D8: "session_exchange",
    0x4DF30C: "render_latch_frame",
    0x4DF840: "render_set_range_pair",
    0x4DF88C: "render_force_visible_enable",
    0x4DF9B4: "render_switch_updates_disable",
    0x4DF9C0: "render_switch_updates_enable",
    0x4E07F8: "view_rect",
    0x4E1C5C: "fog_rgb",
    0x4E751C: "display_fill_view",
    0x4EB5DC: "render_shift_a",
    0x4EF5CC: "display_fill_rect",
    0x4F3858: "input_pause_key",
    0x505608: "render_shift_b",
    0x50EDBC: "render_shift_c",
}


COLLECT_ENTRIES = {
    0x4415A0: "hud_set_triple",
    0x442024: "hud_clear_field",
    0x471B9C: "local_hud_refresh",
    0x472594: "hud_prepare",
    0x4725CC: "hud_finish",
    0x472600: "hud_clear",
    0x4726A0: "hud_draw",
    0x4ADDCC: "hud_view_packets",
    0x4ADFEC: "hud_update",
    0x4AE960: "sound_frame",
    0x4AEB88: "sound_frame_38",
    0x4AF038: "sound_frame_positions",
    0x4CC630: "render_part_transform",
    0x4CC7A8: "render_part_visible",
    0x4CC82C: "render_part_head",
    0x4D48A8: "render_scale_entry",
    0x4D4DC4: "render_scale",
    0x4D4E00: "render_clip_integer",
    0x4D4E18: "sprite_bounds",
    0x4D4E58: "mesh_bounds",
    0x4D7E70: "sprite_submit",
    0x4DCFAC: "render_option",
    0x4DF338: "render_collect",
    0x4E0704: "view_words",
    0x4E1444: "view_setup",
    0x4E409C: "part_effects",
    0x4E6E88: "prepare_lights",
    0x4EFA68: "surface_get_dc",
    0x4EFA7C: "surface_release_dc",
    0x4F0DEC: "d3d_set_blend",
}
COLLECT_OBSERVERS = {0x4CC630: "qa_watch_part", 0x4D7E70: "qa_watch_sprite",
                     0x4E6E88: "qa_watch_lights"}


SUBMIT_ENTRIES = {0x4F15B4: "packet_submit_d3d", 0x4FB868: "edge_ratio",
                  0x4FB8B4: "edge_prepare", 0x510790: "edge_scan"}
EDGE_OBSERVERS = {0x4FB8B4: "qa_watch_edge", 0x510790: "qa_watch_scan"}


def check_submit(lines, counts, direct3d, control):
    """Check the production counters separately from the original observers."""
    def record(prefix, keys):
        row = one(lines, prefix + " ")
        expected = prefix + " " + " ".join(k + r"=([0-9]+)" for k in keys.split())
        match = re.fullmatch(expected, row)
        require(match, f"Invalid {prefix} counters")
        return tuple(map(int, match.groups()))

    require(not any(s.startswith("DIFF164") for s in lines), "Packet comparison failed")
    packets = sum(counts.get(0x4F15B4, ()))
    require((packets > 0) == direct3d, "Unexpected Direct3D packet count")
    if control:
        require(not any(s.startswith("SUBMIT164") for s in lines), "Mixed packet control")
        bad, edges, scans, samples, calls = record("COMPARE164", "bad preps scans samples packets")
        fixtures, blends, states, draws, tl, vertices = record(
            "D3CMP", "fixtures blend states draws tl vertices")
        octants = [int(one(lines, f"EDGE164 {i} ").split()[2]) for i in range(8)]
        require(bad == 0 and calls == draws == packets and scans == edges
                and (edges == 0) == direct3d and samples == (scans + 127) // 128
                and sum(octants) == edges and (min(octants) > 0 or not any(octants))
                and sum(s.startswith("EDGE164") for s in lines) == 8,
                "Unaccounted edges or original packet calls")
        if direct3d:
            require(fixtures == 80 and blends == 72 and states > 0
                    and 0 < tl < draws and 2 * (draws - tl) <= vertices <= 4 * (draws - tl),
                    "Missing device or synthetic comparisons")
        else:
            require(not any((fixtures, blends, states, draws, tl, vertices)),
                    "Unexpected device comparisons in software")
        return f"Compared {edges} edges, {samples} scans, {draws} draws, {fixtures} fixtures"

    require(not any(s.startswith(("COMPARE164", "D3CMP", "EDGE164")) for s in lines),
            "Original observer counters in replacement run")
    ratio, edges, scans, calls, blends, entries = record(
        "SUBMIT164", "ratio prepare scan d3 blend entry")
    require(ratio == edges == scans and (edges == 0) == direct3d
            and entries == calls == blends == packets,
            "Missing edge, blend or submission calls")
    return f"Replaced {edges} edge scans, {calls} Direct3D submissions"


def check_collect(lines, counts, installed, polls, direct3d):
    """Separate the original call observers from the 30 replacement entries."""
    def total(addr):
        return sum(counts.get(addr, ()))

    for addr in (0x472594, 0x4725CC, 0x4726A0, 0x4ADDCC, 0x4ADFEC, 0x4AE960,
                 0x4DF338, 0x4E409C, 0x4E6E88):
        require(counts.get(addr) == (0, polls, 0), f"Missing mission pass at {addr:06X}")
    kinds = [int(one(lines, f"KIND {n} ").split()[2]) for n in range(8)]
    require(len([s for s in lines if s.startswith("KIND ")]) == 8
            and min(kinds) >= 0 and min(kinds[:2]) > 0 and polls > 0
            and not any(s.startswith("DIFF163") for s in lines),
            "Incomplete or differing compact packet checks")
    sprites = sum(kinds)
    if installed.isdisjoint(COLLECT_ENTRIES):
        ref = {k: int(v) for k, v in fields(one(lines, "COLLECT ")).items()}
        require(ref["bad"] == 0 and ref["mat"] == 4 and ref["sprites"] == ref["bounds"] == sprites
                and 0 < ref["emitted"] <= sprites and 0 <= ref["grad"] <= ref["emitted"]
                and (ref["grad"] == 0) == direct3d and ref["mesh"] == ref["lights"] == polls
                and 0 < ref["visible"] <= ref["parts"] and total(0x4D7E70) == 0,
                "Missing or failed sprite, matrix, mesh or light comparison")
        return f'Collect comparisons {sprites} sprites, {ref["parts"]} transforms, {polls} frames'

    require(installed.issuperset(COLLECT_ENTRIES)
            and not any(s.startswith("COLLECT ") for s in lines),
            "Partial collection hooks or mixed control")
    hits = {}
    for addr, name in COLLECT_ENTRIES.items():
        hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
        require(hits[addr] >= total(addr), f"Missing collection entries for {name}")
    for addr in (0x4D4E00, 0x4D4E58, 0x4D4EA4):
        require(counts.get(addr) == (0, polls, 0), f"Missing nested call at {addr:06X}")
    head_calls = counts.get(0x4CC82C, (0, 0, 0))
    if 0x4EAFF0 in installed:
        require(head_calls[0] == 0 and head_calls[1] >= polls and head_calls[2] == 0,
                "Missing nested call at 4CC82C")
    else:
        require(head_calls == (0, polls, 0), "Missing nested call at 4CC82C")
    view_calls = counts.get(0x4E0704, (0, 0, 0))
    if 0x4ADB58 in installed or 0x4740E4 in installed:
        min_views = polls + (2 * polls if 0x4ADB58 in installed else 0)
        require(view_calls[0] == 0 and view_calls[1] >= min_views and view_calls[2] == 0,
                "Missing nested call at 4E0704")
    else:
        require(view_calls == (0, polls, 0), "Missing nested call at 4E0704")
    mesh = int(one(lines, "ENTRY render_mesh ").split()[2])
    require(mesh == hits[0x4D4E58] == polls and total(0x4CC630) > 0
            and hits[0x4D4E18] == total(0x4D7E70) == hits[0x4D7E70] == sprites,
            "Missing mesh, transform or sprite calls")
    # The C consumer calls the blend core directly. Its separate counter
    # is checked in check_submit. Only the original enters via the adapter.
    expected = 0 if 0x4F15B4 in installed else total(0x4F15B4)
    require(hits[0x4EFA68] == hits[0x4EFA7C] > 0 and hits[0x4F0DEC] == expected
            and (total(0x4F15B4) > 0) == direct3d, "Device context or blend calls disagree")
    return (f'Collect entries {sprites} sprites, {hits[0x4CC630]} transforms, '
            f'{hits[0x4EFA68]} DC pairs, {hits[0x4F0DEC]} blend calls')


WALK_ENTRIES = {
    0x433B18: "impact_reset",
    0x433B30: "impact_first_free",
    0x433B54: "impact_spawn",
    0x433BE8: "impact_step",
    0x433CA0: "impact_draw",
    0x4DEF30: "node_cycle",
    0x4DEFB0: "node_bounce",
    0x4DF040: "node_random",
    0x4DF0B4: "node_weighted",
    0x4DF154: "node_delay",
    0x4DF204: "node_command",
    0x4E06B0: "view_parameters",
    0x4E7258: "view_slot_free",
    0x4E7B5C: "backbuffer_lock",
    0x4E7B78: "backbuffer_unlock",
    0x4E7D20: "buckets_device",
    0x4E7D54: "packet_device",
    0x4F1564: "buckets_d3d",
    0x4F31A8: "buckets_begin",
    0x4F31C8: "buckets_begin_alt",
    0x4F31E8: "buckets_reverse",
    0x4F3244: "buckets_forward",
    0x4F32C4: "packet_draw",
    0x4F32EC: "buckets_draw",
}
WALK_OBSERVERS = {0x4F9FC4: "qa_watch_sw", 0x4F15B4: "qa_watch_d3"}


def check_walk(lines, counts, installed, polls, direct3d):
    """Check the grouped packet comparison separately from single submissions."""
    def total(addr):
        return sum(counts.get(addr, ()))

    origins = {k: int(v) for k, v in fields(one(lines, "FRAMEFROM ")).items()}
    dispatch = indirect_calls(lines).get(0x432704)
    extra = [s for s in lines if s.startswith("FRAMEAT")]
    require(dispatch and origins == dict(dispatch=dispatch, extra=len(extra), lost=0)
            and all(s == "FRAMEAT 453F1F" for s in extra)
            and int(one(lines, "ENTRY dispatch_object_frame ").split()[2]) == dispatch + len(extra)
            and not any(s.startswith("WALKDIFF") for s in lines),
            "Unaccounted object frame call or failed replay")
    for a in (0x4F31A8, 0x4F32EC, 0x433BE8, 0x433CA0, 0x4E06B0):
        require(counts.get(a) == (0, polls, 0), f"Missing per-frame calls at {a:06X}")
    nodes = sum(total(a) for a in (0x4DEF30, 0x4DEFB0, 0x4DF040, 0x4DF0B4))
    require(nodes > 0 and polls > 0, "Missing animation or frame data")
    consumer, other = (0x4F15B4, 0x4F9FC4) if direct3d else (0x4F9FC4, 0x4F15B4)
    if installed.isdisjoint(WALK_ENTRIES):
        walk = {k: int(v) for k, v in fields(one(lines, "WALK ")).items()}
        replay = {k: int(v) for k, v in fields(one(lines, "REPLAY ")).items()}
        packets = walk["d3" if direct3d else "sw"]
        require(walk["setup"] == walk["frames"] == polls and walk["bad"] == 0
                and walk["sw" if direct3d else "d3"] == 0
                and 0 < walk["max"] <= min(65536, packets) and packets <= polls * walk["max"]
                and total(consumer) == total(other) == 0
                and not any(s.startswith("BACKBUFFER ") for s in lines),
                "Missing or differing packet walk")
        require(replay["steps"] == polls and replay["nodes"] == nodes
                and 0 < replay["active"] <= 20 * polls and 0 < replay["linked"] <= nodes
                and 0 <= replay["random"] <= 128 * nodes, "Missing impact or node replay")
        return f'Walk checks {polls} frames, {packets} grouped packets, {nodes} switches'

    require(installed.issuperset(WALK_ENTRIES)
            and not any(s.startswith(("WALK ", "REPLAY ")) for s in lines),
            "Partial walk hooks or mixed control")
    hits = {}
    for addr, name in WALK_ENTRIES.items():
        hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
        require(hits[addr] >= total(addr), f"Missing walk entries for {name}")
    singles = hits[0x4F32C4]
    locks = 0 if direct3d else singles + polls
    surface = {k: int(v) for k, v in fields(one(lines, "BACKBUFFER ")).items()}
    require(hits[0x4F31A8] == hits[0x4F32EC] == polls and singles > 0
            and total(consumer) > singles and total(other) == 0, "Wrong packet consumer")
    require(surface == dict(locks=locks, unlocks=locks, bad=0)
            and hits[0x4E7B5C] == hits[0x4E7B78] == locks, "Backbuffer lock mismatch")
    return f'Walk submissions {total(consumer)}, single {singles}, lock pairs {locks}'


def check_loop(lines, counts, installed, polls):
    """Reconcile actual method entries with the two observed calling paths."""
    origin = {k: int(v) for k, v in fields(one(lines, "ORIGIN ")).items()}
    extra = [int(s.split()[1], 16) for s in lines if s.startswith("EXTRA ")]
    method = int(one(lines, "ENTRY dispatch_object_track ").split()[2])
    require(origin["lost"] == 0 and origin["extra"] == len(extra)
            and origin["dispatch"] == indirect_calls(lines).get(0x448730)
            and method == origin["dispatch"] + len(extra)
            and all(site == 0x453F1F for site in extra), "Unaccounted track call")
    expected = {"latch": 0x4DF30C, "view": 0x4E751C, "menu": 0x46CFEC,
                "key": 0x4F3858, "overlay": 0x433F1C, "resume": 0x484E94}
    observed = {k: sum(counts.get(a, ())) for k, a in expected.items()}
    require(observed["latch"] == observed["view"] == polls and min(observed.values()) > 0,
            "Missing mission loop calls")
    if installed.isdisjoint(LOOP_ENTRIES):
        r = {k: int(v) for k, v in fields(one(lines, "LOOP ")).items()}
        require(r == dict(observed, bad=0) and not any(s.startswith("FILL ") for s in lines),
                "Missing or differing original frame comparisons")
        return f'Loop checks {polls} frames, extra calls from 453F1C {len(extra)}'

    require(installed.issuperset(LOOP_ENTRIES) and not any(s.startswith("LOOP ") for s in lines),
            "Partial loop hooks or mixed control")
    hits = {}
    for addr, name in LOOP_ENTRIES.items():
        hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
        require(hits[addr] >= sum(counts.get(addr, ())), f"Missing loop entries for {name}")
    fills = {k: int(v) for k, v in fields(one(lines, "FILL ")).items()}
    require(fills["bad"] == 0 and fills["rect"] == fills["calls"] == hits[0x4E751C]
            and hits[0x4DF30C] == polls, "Viewport fill or latch mismatch")
    return f'Loop fills {fills["calls"]}, extra calls from 453F1C {len(extra)}'


def check_dispatch(lines, counts, installed):
    def total(addr):
        return sum(counts.get(addr, ()))

    callbacks = indirect_calls(lines)
    require(min(total(a) for a in (OBJECT, PLAYER, VIEW)) > 0, "Missing dispatch path")
    if installed.isdisjoint(DISPATCH):
        require(not callbacks and not any(s.startswith(("NODEDIFF ", "ROUTE ")) for s in lines),
                "Unexpected dispatch results in original control")
        r = {k: int(v) for k, v in fields(one(lines, "NODE ")).items()}
        require(r["bad"] == r["skipped"] == 0 and r["fixtures"] == 6000 and r["routes"] == 40,
                "Missing or differing selector comparisons")
        require(r["player"] == total(PLAYER) and r["view"] == total(VIEW)
                and r["no"] + r["actor"] + r["virtual"] == total(OBJECT)
                and min(r["no"], r["actor"], r["virtual"]) > 0
                and r["bodies"] == r["player"] + r["actor"]
                and r["player"] <= r["motions"] <= r["bodies"]
                and 0 < r["selected"] <= 10 * r["bodies"], "Inconsistent dispatch controls")
        return (f'Dispatch checks {r["bodies"]} records, {r["selected"]} selector bytes, '
                f'{r["view"]} view updates, {r["virtual"]} virtual calls counted only')

    require(installed.issuperset(DISPATCH) and not any(s.startswith("NODE ") for s in lines),
            "Partial dispatch hooks or mixed control")
    hits = {}
    for addr, name in DISPATCH.items():
        hits[addr] = int(one(lines, f"ENTRY {name} ").split()[2])
        require(hits[addr] >= total(addr), f"Missing dispatch entries for {name}")
    r = {k: int(v) for k, v in fields(one(lines, "ROUTE ")).items()}
    require(r["lost"] == r["invalid"] == 0 and r["selector"] >= 0
            and min(r["skip"], r["actor"], r["virtual"]) > 0
            and hits[OBJECT] == r["skip"] + r["actor"] + r["selector"] + r["virtual"]
            and hits[ACTOR] == total(ACTOR) == r["actor"], "Inconsistent object routes")
    require(set(callbacks) == {CALLBACK, *VIRTUALS}
            and callbacks[CALLBACK] == hits[NODE] == hits[PLAYER] + hits[OBJECT]
            and r["virtual"] == sum(callbacks[a] for a in VIRTUALS),
            "Unexpected live callback target or total")
    return "Pointer calls " + ", ".join(
        f'{a:06X} {callbacks[a]} ({"installed" if a in installed else "original"})'
        for a in sorted(callbacks))


def check_bounds(lines, counts, installed):
    """Check the batch 155 control or its replacement entry counters."""
    def total(addr):
        return sum(counts[addr])

    if BOUNDS in installed:
        names = {BOUNDS: "hierarchy_visible", RESET: "sound_request_reset",
                 DEVICE: "sound_device_state", CHANNEL: "sound_channel_state"}
        require(not any(s.startswith("BOUNDS ") for s in lines),
                "Original comparison in replacement run")
        calls = {}
        for addr, name in names.items():
            calls[name] = int(one(lines, f"ENTRY {name} ").split()[2])
            require(addr in installed and calls[name] >= sum(counts.get(addr, ())),
                    f"Inconsistent entry count for {name}")
        require(all(total(addr) > 0 for addr in (BOUNDS, RESET, DEVICE)),
                "No visibility or sound calls")
        return ", ".join(f"{name} {n}" for name, n in calls.items())
    c = fields(one(lines, "BOUNDS "))
    require(installed.isdisjoint({BOUNDS, RESET, DEVICE, CHANNEL}),
            "Control already replaces a batch 155 entry")
    passed, rejected, bypass = map(int, (c["accepted"], c["rejected"], c["bypass"]))
    require(c["bad"] == c["sound_bad"] == "0" and 0 <= bypass < passed
            and rejected > 0 and passed + rejected == total(BOUNDS)
            and int(c["resets"]) == total(RESET) > 0
            and int(c["queries"]) == total(DEVICE) > 0,
            "Incomplete visibility or sound comparison")
    return (f"{passed} accepted ({bypass} bypasses), {rejected} rejected, "
            f"{total(RESET)} resets and {total(DEVICE)} device reads")


def read(path):
    return path.read_text(encoding="utf-8-sig")


def targets(lines):
    """Nonzero, unique entries and a footer with three independent totals."""
    events = [s for s in lines if s.startswith("TARGET")]
    require(events, "Missing adapter counters")
    totals = [0, 0, 0]
    result = {}
    for line in events[:-1]:
        match = re.fullmatch(r"TARGET ([0-9A-F]{6}) (\d+) (\d+) (\d+)", line)
        require(match, f"Malformed target record {line}")
        addr = int(match[1], 16)
        counts = tuple(map(int, match.groups()[1:]))
        require(TEXT_START <= addr < TEXT_END and addr not in result and any(counts),
                f"Unexpected, duplicate or empty target {match[1]}")
        result[addr] = counts
        totals = [a + b for a, b in zip(totals, counts)]
    footer = f"TARGETS {len(result)} " + " ".join(str(n) for n in totals)
    require(result and events[-1] == footer + " outside=0,0,0",
            "Missing records, inconsistent totals or calls outside the code range")
    return result


def control(lines, polls):
    c = fields(one(lines, "CLIPCOMPARE "))
    f = fields(one(lines, "FRAMECOMPARE "))
    groups = list(map(int, c["groups"].split(",")))
    require(len(groups) == 6 and min(groups) > 0 and sum(groups) == int(c["calls"]),
            "Missing clip group or wrong total")
    require(c["bad"] == c["skipped"] == "0"
            and 0 < int(c["cross"]) <= int(c["calls"])
            and int(c["cross"]) <= int(c["new"])
            and 0 <= int(c["lines"]) <= int(c["calls"]), "Clip comparison incomplete")
    require(f["frame_bad"] == f["rate_bad"] == f["transform_bad"] == "0"
            and int(f["rate"]) == 1000000 and int(f["frames"]) == polls
            and int(f["transform"]) > 0, "Clock or transform comparison incomplete")
    return (f"{c['calls']} clips ({c['lines']} lines, {c['new']} new vertices), "
            f"{f['transform']} transform/slot calls, {f['frames']} frames, "
            f"{f['rate']} rate samples")


def bucket(addr, installed, symbols, thunks):
    if addr in installed:
        return "installed"
    if addr == CD:
        return "GOG CD stub"
    if addr in thunks:
        return "import"
    if addr in symbols:
        return "mapped original"
    return "unresolved"


def count_report(label, observed, installed, symbols, thunks):
    groups = {}
    for addr in observed:
        kind = bucket(addr, installed, symbols, thunks)
        groups[kind] = groups.get(kind, 0) + 1
    return (f"{label} observed {len(observed)} distinct targets, "
            f"{len(observed - installed)} without an install. " +
            ", ".join(f"{k} {v}" for k, v in sorted(groups.items())))


TILE_QUEUES = {
    0x4FBDE4: "solid_queue", 0x4FBF38: "textured_queue",
    0x4FC22C: "sw_perspective_lit", 0x4FC9EC: "sw_perspective_simple",
    0x4FCF3C: "sw_perspective_mask", 0x4FDF0C: "sw_line", 0x4FE084: "sw_line_alt",
}
TILE_ENTRIES = {**TILE_QUEUES, 0x510A10: "solid_fill_mmx", 0x510B90: "solid_fill_scalar"}
TILE_DRAWS = (0x4FD404, 0x4FD83C, 0x4FDCA4, 0x510D20, 0x511980, 0x512400, 0x512FB0)
TILE_OBSERVERS = {
    **{a: "qa165_" + name for a, name in TILE_QUEUES.items()},
    **{a: f"qa165_draw_{a:06x}" for a in TILE_DRAWS},
}


def tile_mode(hooks):
    """Resolve the treatment from the build independently of the counters."""
    observed = {a: name for a, (_, name, _) in hooks.items() if name.startswith("qa165_")}
    if observed:
        require(observed == TILE_OBSERVERS and hooks.keys().isdisjoint({0x510A10, 0x510B90}),
                "Missing or mixed tile observers")
        return True
    if not hooks.keys().isdisjoint(TILE_ENTRIES):
        require(all(a in hooks and hooks[a][1] == name for a, name in TILE_ENTRIES.items()),
                "Partial software tile replacement")
        return False
    return None


DRAW_TAGS = ("DRAW166", "DRAWTEST", "DRAWERR", "DIFF166")


def check_draw_bounds(queues, calls):
    """Bound the seven draws from the queue callers in both batches."""
    # 0x4FC1E5 always selects one of the four regular draws. Lit, simple
    # and mask can skip it (0x4FC995, 0x4FCEF2, 0x4FD3A5). 0x4FC9A7
    # replaces that draw, 0x4FD390 bypasses both draws, and only
    # 0x4FC990/0x4FD3A0 can add the overlap pass at 0x4FD83C.
    lit, overlap, mask = calls[:3]
    regular = sum(calls[3:])
    require(lit <= queues[2] and mask <= queues[4]
            and overlap <= queues[2] + queues[4] - mask
            and queues[1] <= regular <= sum(queues[1:5]) - lit - mask,
            "Unexpected software draw counts")


def check_draws(lines, counts, installed, direct3d, control):
    """Check batch 166 after check_tiles. Resolve control from the build."""
    records = [s for s in lines if s.lstrip().startswith(DRAW_TAGS)]
    hooks = set(TILE_DRAWS).intersection(installed)
    if control is None:
        require(not records and not hooks, "Unexpected software draw hooks or counters")
        return None
    require(set(TILE_ENTRIES).issubset(installed)
            and len(hooks) == (0 if control else len(TILE_DRAWS)),
            "Missing or mixed software draw replacements")
    require(len(records) == (15 if control else 7), "Missing or mixed draw counters")

    def record(rows, prefix, pattern):
        match = re.fullmatch(prefix + pattern, one(rows, prefix))
        require(match, f"Invalid {prefix.strip()} counters")
        return tuple(map(int, match.groups()))

    queues = [record(lines, f"TILE165 {i} ", r"([0-9]+)")[0] for i in range(7)]
    calls, tiles = [], []
    for i, addr in enumerate(TILE_DRAWS):
        n, length = record(records, f"DRAW166 {i} ", r"([0-9]+) ([0-9]+)")
        require(n == sum(counts.get(addr, ())), f"Draw and TARGET differ at {addr:06X}")
        require(length <= 5376 * n, f"Too many tiles for {addr:06X}")
        calls.append(n)
        tiles.append(length)
    require(not direct3d or not any(queues + calls + tiles), "Software draws in Direct3D")
    check_draw_bounds(queues, calls)
    # The perspective caller checks each list for nonzero length. Only
    # the textured queue can send an empty list to one of draws 3..6.
    require(all(tiles[i] >= calls[i] for i in range(3))
            and sum(max(n - t, 0) for n, t in zip(calls[3:], tiles[3:])) <= queues[1],
            "Too few tiles for the perspective draws")

    total = sum(calls)
    if control:
        require(one(records, "DRAWERR") == "DRAWERR bad=0 lost=0",
                "Failed or lost software draw comparisons")
        fixtures = 0 if direct3d else 128
        samples = [(n + 63) // 64 for n in calls]
        for i, n in enumerate(samples):
            require(one(records, f"DRAWTEST {i} ") == f"DRAWTEST {i} {n} {fixtures} 0",
                    f"Missing or failed draw comparisons at {TILE_DRAWS[i]:06X}")
        return (f"Compared {sum(samples)}/{total} live software draws, "
                f"{len(samples) * fixtures} synthetic fixtures, {sum(tiles)} live input tiles")
    return f"Replaced {total} software draws, {sum(tiles)} input tiles"


TILE_TAGS = ("TILE165", "TILETEST", "TILEERR", "FILL165", "DIFF165", "SINK165")
TILE_NAMES = ("solid", "textured", "lit", "simple", "mask", "line", "alt")


def check_tiles(lines, direct3d, control, skips=None):
    """Reconcile one Mik01 walk. Supply the mode from the saved build.

    True checks sampled original calls, False checks replacements, and
    None permits only traces predating these counters. Earlier traces
    require one destination per software submission. Batch 167 also
    counts zero-coverage exits independently of the destination totals.
    """
    records = [s for s in lines if s.lstrip().startswith(TILE_TAGS)]
    if control is None:
        require(not records, "Unexpected software tile counters")
        return None
    require(len(records) == (22 if control else 8), "Missing or mixed tile counters")

    # Import locally because check_packet_kinds also consumes check_pair.
    from check_packet_kinds import submissions
    data = submissions(lines, direct3d)

    def record(prefix, pattern):
        match = re.fullmatch(prefix + pattern, one(records, prefix))
        require(match, f"Invalid {prefix.strip()} counters")
        return tuple(map(int, match.groups()))

    calls = [record(f"TILE165 {i} ", r"([0-9]+)")[0] for i in range(7)]
    # PKTYPE cannot distinguish the three A0 branches within 0x4F9FC4.
    # submissions already folds bit 0x02 and checks routes and phases.
    groups = (
        ((0,), (0x20, 0x28, 0xB0)),
        ((1,), (0x24, 0x2C, 0x74, 0x7C, 0x90)),
        ((2, 3, 4), (0xA0,)),
        ((5,), (0x40, 0x50)),
        ((6,), (0xC0,)),
    )
    for indices, kinds in groups:
        expected = 0 if direct3d else sum(n for (kind, _, _), n in data.items()
                                          if kind in kinds)
        if skips:
            expected -= sum(skips.get(k, (0, 0))[0] for k in kinds)
        observed = sum(calls[i] for i in indices)
        require(observed == expected,
                f"TILE165 {indices} saw {observed} calls, expected {expected} from PKTYPE")
    total = sum(calls)
    skipped = sum(n for n, _ in (skips or {}).values())
    require(total + skipped == (0 if direct3d else sum(data.values())), "Unaccounted tile packets")
    if control:
        require(one(records, "TILEERR") == "TILEERR bad=0 lost=0",
                "Failed or lost tile comparisons")
        samples = [(n + 127) // 128 for n in calls]
        for i, n in enumerate(samples):
            require(one(records, f"TILETEST {i} ") == f"TILETEST {i} {n} 0",
                    f"Missing or failed comparisons for {TILE_NAMES[i]}")
        sinks = [record(f"SINK165 {i} ", r"([0-9]+)")[0] for i in range(7)]
        check_draw_bounds(calls, sinks)
        details = " ".join(f"{name}={s}/{n}" for name, s, n in zip(TILE_NAMES, samples, calls))
        return (f"Compared {sum(samples)}/{total} software calls, {details}, "
                f"original draws {','.join(map(str, sinks))}")

    wide, scalar, tiles = record("FILL165 ", r"wide=([0-9]+) scalar=([0-9]+) tiles=([0-9]+)")
    require(wide + scalar == calls[0] and tiles <= calls[0] * 5376,
            "Solid fill totals or tile lengths disagree")
    details = " ".join(f"{name}={n}" for name, n in zip(TILE_NAMES, calls))
    return (f"Replaced {total} software calls, {details}, "
            f"wide={wide} scalar={scalar} tiles={tiles}")


SW_SUBMIT = 0x4F9FC4
SW_RECORDS = ("DISPATCH167", "CONTROL167", "CASE167", "RETURN167", "DIFF167")


def software_mode(source, hooks):
    """Select the dispatcher check from the build, never from the trace."""
    if "CONTROL167 " in source or "compare167(" in source:
        require(SW_SUBMIT not in hooks and "DISPATCH167 " not in source,
                "Mixed software dispatcher and control")
        return True
    if SW_SUBMIT in hooks or "DISPATCH167 " in source:
        require(SW_SUBMIT in hooks and hooks[SW_SUBMIT][1] == "packet_submit_software",
                "Missing or mislabeled software dispatcher")
        return False
    return None


def software_skips(lines, direct3d, control):
    """Accept a missing destination only with an independent coverage record."""
    records = [s for s in lines if s.lstrip().startswith(("EMPTY167", "SKIP167"))]
    if control is None:
        require(not records, "Unexpected dispatcher coverage counters")
        return {}, 0
    require(one(records, "EMPTY167") == "EMPTY167 invalid=0", "Invalid edge list or coverage")
    skips = {}
    compared = 0
    for line in records:
        if line == "EMPTY167 invalid=0":
            continue
        m = re.fullmatch(r"SKIP167 ([0-9A-F]{2}) ([1-9][0-9]*) ([0-9]+)", line)
        require(m and not direct3d, "Invalid coverage record")
        k, count, sampled = int(m[1], 16), int(m[2]), int(m[3])
        require(k in (0x20, 0x28, 0x24, 0x2C, 0x74, 0x7C, 0x90, 0xA0, 0xB0)
                and k not in skips and sampled <= count and (control or not sampled),
                "Impossible empty polygon count")
        skips[k] = (count, sampled)
        compared += sampled
    return skips, compared


def check_software_dispatch(lines, counts, direct3d, control):
    """Verify packet kinds, edge calls and all outgoing destinations."""
    records = [s for s in lines if s.lstrip().startswith(SW_RECORDS)]
    skips, compared = software_skips(lines, direct3d, control)
    if control is None:
        require(not records, "Unexpected software dispatcher records")
        return None

    from check_packet_kinds import KINDS, submissions

    data = submissions(lines, direct3d)
    cases = sorted(KINDS[SW_SUBMIT] | {0xFC})  # Unknown type, scratch fixtures only.
    calls = {k: 0 for k in cases}
    if not direct3d:
        for (kind, _, _), n in data.items():
            calls[kind] += n
    for k, (n, sampled) in skips.items():
        limit = (calls[k] + 63) // 64 if control else 0
        require(sampled <= limit and n - sampled <= calls[k] - limit,
                "More skipped packets than available")
    skipped = sum(n for n, _ in skips.values())
    total = sum(calls.values())
    require(total == sum(counts.get(SW_SUBMIT, ())), "Software entry count differs")
    stages = fields(one(lines, "SUBMIT164 "))
    preps = int(stages["prepare"])
    require(preps == int(stages["scan"]), "Unpaired software scans")

    def check_bounds(frequencies, edges, packs=None):
        fixed = 3 * sum(frequencies[k] for k in (0x20, 0x24, 0x2C))
        fixed += 4 * sum(frequencies[k] for k in (0x28, 0x74, 0x7C))
        lists = sum(frequencies[k] for k in (0x90, 0xA0, 0xB0))
        # 0x13A1FC0 up to the first viewport at 0x13A21C0.
        # Bounds on the sum cannot establish each list's length.
        require(fixed + lists <= edges <= fixed + 8 * lists,
                "Edge count outside software packet bounds")
        if packs is not None:
            require(packs == sum(frequencies[k] for k in (0x20, 0x28, 0x40, 0xC0)),
                    "Wrong number of packed colours")

    def observed(va):
        return sum(counts.get(va, ()))

    if control:
        require(len(records) == 2 + len(cases), "Missing or mixed dispatcher comparisons")
        samples = {k: (n + 63) // 64 for k, n in calls.items()}
        # Vary A0 flags, the two independent switches, coverage and bit 1.
        fixtures = {k: 0 if direct3d else 512 if k == 0xA0 else 64 for k in cases}
        for k in cases:
            prefix = f"CASE167 {k:02X} "
            require(one(records, prefix) == f"{prefix}{calls[k]} {samples[k]} {fixtures[k]}",
                    f"Incorrect dispatcher samples for {k:02X}")
        m = re.fullmatch(r"CONTROL167 live=(\d+) prep=(\d+) scan=(\d+) pack=(\d+) "
                         r"done=(\d+) early=(\d+) bad=0 lost=0", one(records, "CONTROL167 "))
        require(m, "Failed, lost or incomplete software comparisons")
        live, edges, scans, pack, done, early = map(int, m.groups())
        require(live == total and early == compared and done + early == sum(samples.values())
                and edges == scans <= preps,
                "Missing dispatches or mismatched edge comparisons")
        check_bounds(samples, edges, pack)
        check_bounds({k: calls[k] - samples[k] for k in cases}, preps - edges)
        # 192 line calls, 8 * 32 covered polygons and 256 covered A0.
        ends, forced = (0, 0) if direct3d else (704, 8)
        require(one(records, "RETURN167 ") ==
                f"RETURN167 live={done} fixture={ends} forced={forced}",
                "Missing terminal results or mode-only lit fixtures")
        require(not any(observed(a) for a in (*TILE_QUEUES, 0x4FB8B4, 0x510790, 0x4E8000)),
                "Replacement calls in original software control")
        return (f"Compared {done + early}/{live} software packets, {edges} edge pairs, {skipped} empty, "
                f"{sum(fixtures.values())} fixtures")

    require(len(records) == 1, "Missing or mixed software dispatcher records")
    m = re.fullmatch(r"DISPATCH167 entry=(\d+) edges=(\d+) pack=(\d+)", records[0])
    require(m, "Invalid software dispatcher record")
    entries, edges, pack = map(int, m.groups())
    require(entries == total and edges == preps == observed(0x4FB8B4) == observed(0x510790)
            and pack == observed(0x4E8000), "Dispatcher and target counters disagree")
    check_bounds(calls, edges, pack)
    for i, va in enumerate(TILE_QUEUES):
        require(one(lines, f"TILE165 {i} ") == f"TILE165 {i} {observed(va)}",
                f"Software destination and TARGET differ at {va:06X}")
    return (f"Dispatched {entries} software packets, {edges} edge pairs, "
            f"{pack} colour packs, {skipped} empty")


def check_ground(frame, line, predicted, speed, rate, final, final_speed):
    """Check the saved contact result and replay the 26-rate vertical approach.

    Contact resolution is still original code. Its change to Z is measured.
    """
    match = re.fullmatch(
        rf"GROUND170 {frame} saved=(-?\d+),(-?\d+) clearance=(-?\d+) floor=(-?\d+) "
        r"smooth=([01]),(-?\d+),(-?\d+),(-?\d+)", line)
    require(match, f"Invalid ground sample at {frame}")
    saved, saved_speed, clearance, floor, calls, cur, target, result = map(int, match.groups())
    require(saved_speed == speed and clearance == predicted - floor - 96,
            f"Ground input mismatch at {frame}")
    if not calls:
        require((cur, target, result) == (0, 0, 0) and saved == predicted == final
                and final_speed == speed, f"Unexpected airborne correction at {frame}")
        return None
    require(cur == saved and target == floor + 96 and final_speed == 0 and rate > 0,
            f"Ground approach input mismatch at {frame}")
    diff = target - cur
    # The opening differences are small. Divide the magnitude so that
    # negative steps truncate toward zero like approach_step in C.
    require(abs(diff) * 26 * 20 < 2**31, f"Unexpected approach range at {frame}")
    delta = min(abs(diff), max(1, abs(diff) * 26 * 20 // rate // 100))
    expected = cur + (delta if diff > 0 else -delta)
    require(expected == result == final, f"Incorrect ground approach at {frame}")
    return saved - predicted, result - saved


def check_opening_motion(lines, *, ground=False):
    """Replay the ordinary vertical displacement at 42BBCC through 42BD75.

    The matrix call precedes contact resolution. Its transformed Z need
    not be the whole change in position after the player update.
    """
    def single(value):
        return struct.unpack("<f", struct.pack("<f", value))[0]

    rows = [s for s in lines if s.lstrip().startswith(("STEP169", "MOVE169"))]
    require(len(rows) == 102, "Expected 51 opening steps and transforms")
    samples_ground = [s for s in lines if s.lstrip().startswith("GROUND170")]
    if ground:
        require(len(samples_ground) == 51, "Expected 51 ground samples")
    smoothed = {}
    tick_sum = 0
    samples = {}
    corrections = []
    for frame in range(1, 52):
        step = re.fullmatch(
            rf"STEP169 {frame} us=(\d+) ticks=(\d+) rate=(\d+) f60=([0-9A-F]{{8}}) "
            r"sec=([0-9A-F]{8}) qpc=[01] z=(-?\d+),(-?\d+) pos=(-?\d+),(-?\d+) "
            r"vz=-?\d+,(-?\d+) flags=0000 count=1", rows[2 * frame - 2])
        move = re.fullmatch(
            rf"MOVE169 {frame} pos=(-?\d+) vz=(-?\d+) local=(-?\d+) world=(-?\d+)",
            rows[2 * frame - 1])
        require(step and move, f"Invalid step or transform at frame {frame}")
        us, ticks, rate = map(int, step.groups()[:3])
        z0, z1, start, end, final_speed = map(int, step.groups()[5:])
        pos, vz, local, world = map(int, move.groups())
        if frame == 1:
            require((us, ticks, rate, start) == (0, 2, 20, 3712), "Unexpected initial step")
        else:
            require(us > 0 and rate > 0 and ticks == max(1, 70 // rate),
                    f"Inconsistent time step at {frame}")
            require(z0 == start == samples[frame - 1][1], f"Discontinuous player Z at {frame}")
        for value, bits in [(us * 0.00006, step[4]), (us * 0.000001, step[5])]:
            require(struct.pack(">f", value).hex().upper() == bits, f"Wrong clock float at {frame}")
        delta = single(min(10.0, single(us * 0.00006)) / 3.0)
        require(local == int(vz * delta / 16) and world == local,
                f"Unexpected opening displacement at {frame}")
        require(pos == start and end == z1, f"Unexpected player position at {frame}")
        if ground:
            adjustment = check_ground(frame, samples_ground[frame - 1], pos + world, vz, rate,
                                      end, final_speed)
            if adjustment is not None:
                smoothed[frame] = adjustment
        if pos + world != end:
            corrections.append(frame)
        tick_sum += ticks
        samples[frame] = (tick_sum, end)
        if frame == 2:
            second = f"{us} us, speed {vz}, displacement {world}, Z {end}"

    seen = set()
    for record in (fields(s) for s in lines if s.startswith("SIM ")):
        frame = int(record["f"])
        if frame in samples:
            require(frame not in seen and samples[frame] ==
                    (int(record["ticks"]), int(record["xy"].split(",")[2])),
                    f"Step and simulation sample disagree at {frame}")
            seen.add(frame)
    require({1, 2, 3, 51} <= seen, "Incomplete opening motion samples")
    first = corrections[0] if corrections else "none"
    detail = ""
    if ground:
        require(smoothed, "Missing ground approaches")
        contact = next(iter(smoothed))
        before, after = smoothed[contact]
        detail = (f". Replayed {len(smoothed)} ground approaches, first at {contact} "
                  f"(before smoothing {before:+d}, smoothing {after:+d})")
    return (f"51 vertical steps matched. Frame 2 {second}. "
            f"First additional Z change at {first}{detail}")


UI_ENTRIES = {
    0x4493E0: "listbox_layout",
    0x44B654: "listbox_reset",
    0x44B70C: "listbox_select",
    0x44B844: "listbox_previous",
    0x44B920: "listbox_deselect",
    0x44B964: "listbox_scroll_to",
    0x4828A8: "environment_name",
    0x48D85C: "font_slot",
    0x490DB0: "control_rect",
    0x4CDC04: "input_set_keyboard_flag",
}


def check_ui(source, hooks, lines, counts):
    """Separate direct entry comparisons from calls outside the fixtures."""
    rows = [line for line in lines if line.lstrip().startswith(("UI170", "UITEST170"))]
    if (not rows and UI_ENTRIES.keys().isdisjoint(hooks)
            and "run170(" not in source and "UI170" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in UI_ENTRIES.items()), "Missing or mislabeled UI hook")
    require(all(token in source for token in ("run170(0);", "run170(1);", "UI170 ", "UITEST170 ",
                                             "GROUND170 ")), "Missing UI or motion driver")
    require(len(rows) == len(UI_ENTRIES) + 1 and rows[-1] == "UITEST170 bad=0 diff=0",
            "Missing or different UI comparison")
    active = 0
    for addr in UI_ENTRIES:
        record = one(rows, f"UI170 {addr:06X} ")
        match = re.fullmatch(r"UI170 [0-9A-F]{6} original=16 installed=16 calls=16 "
                             r"live=(\d+) errors=0000", record)
        require(match, f"Invalid UI comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())), f"UI hook missed adapter calls at {addr:06X}")
        if addr not in (0x44B844, 0x44B964):
            require(live > 0, f"Missing in-game UI calls at {addr:06X}")
        active += live > 0
    return f"UI matched {16 * len(UI_ENTRIES)} cases, {active} entries reached outside fixtures"


CLEANUP171_ENTRIES = {
    0x44A708: "listbox_scrollbar_setup",
    0x44DF2C: "listview_scrollbar_setup",
    0x453408: "live_object_release",
    0x46BE14: "mission_menu_init",
    0x490A90: "control_pictures_dtor",
    0x4A31D8: "textbox_dtor",
    0x4B59D0: "music_stop",
    0x4B629C: "cd_music_available",
    0x4D03D4: "sound_activate",
    0x4D0488: "sound_deactivate",
    0x4ED7C0: "font_text_height",
    0x4EED00: "display_mode_count",
    0x4F84A8: "cd_has_audio_tracks",
    0x4F86C4: "cd_audio_command",
    0x4F96A0: "cd_music_stop",
}
CLEANUP171_FIXTURE_ONLY = frozenset((0x44DF2C, 0x490A90, 0x4D0488))


def check_cleanup171(source, hooks, lines, counts):
    """Separate batch 171 pre/post fixtures from live mission setup/cleanup calls."""
    rows = [line for line in lines if line.lstrip().startswith(("CLEANUP171", "CLEANUPTEST171"))]
    if (not rows and CLEANUP171_ENTRIES.keys().isdisjoint(hooks)
            and "run171(" not in source and "CLEANUP171" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in CLEANUP171_ENTRIES.items()),
            "Missing or mislabeled batch 171 hook")
    require(all(token in source for token in ("run171(0);", "run171(1);",
                                              "CLEANUP171 ", "CLEANUPTEST171 ")),
            "Missing batch 171 comparison driver")
    require(len(rows) == len(CLEANUP171_ENTRIES) + 1
            and rows[-1] == "CLEANUPTEST171 bad=0 diff=0",
            "Missing or different batch 171 comparison")
    active = 0
    for addr in CLEANUP171_ENTRIES:
        record = one(rows, f"CLEANUP171 {addr:06X} ")
        match = re.fullmatch(
            r"CLEANUP171 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 171 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 171 hook missed adapter calls at {addr:06X}")
        if addr not in CLEANUP171_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 171 calls at {addr:06X}")
        active += live > 0
    return (f"Cleanup171 matched {8 * len(CLEANUP171_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


MISSION172_ENTRIES = {
    0x431F88: "particles_step",
    0x437238: "countdown_draw",
    0x43DABC: "hud_panel_bg_draw",
    0x441614: "hud_msg_set",
    0x442644: "hud_overlay_draw",
    0x46E184: "pickups_draw",
    0x46E714: "mission_hotkeys_poll",
    0x4740E4: "player_hud_message_push",
    0x474354: "player_hud_message_tick",
    0x474CC0: "player_camera_update",
    0x4ADB58: "hud_reticle",
    0x4ADFF4: "hud_view_project_offset",
    0x4CE674: "file_size",
    0x4D363C: "qmix_open_wave_search",
    0x4E0610: "view_scale_x",
    0x4E0630: "view_scale_y",
    0x4E06D4: "view_dimensions",
    0x4E1C8C: "view_center",
    0x4E71CC: "nuke_clear",
    0x4ECE34: "text_draw",
    0x4F36FC: "binding_key_code",
}
MISSION172_FIXTURE_ONLY = frozenset((0x4F36FC,))


def check_mission172(source, hooks, lines, counts):
    """Separate batch 172 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("MISSION172", "MISSIONTEST172"))]
    if (not rows and MISSION172_ENTRIES.keys().isdisjoint(hooks)
            and "run172(" not in source and "MISSION172" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in MISSION172_ENTRIES.items()),
            "Missing or mislabeled batch 172 hook")
    require(all(token in source for token in ("run172(0);", "run172(1);",
                                              "MISSION172 ", "MISSIONTEST172 ")),
            "Missing batch 172 comparison driver")
    require(len(rows) == len(MISSION172_ENTRIES) + 1
            and rows[-1] == "MISSIONTEST172 bad=0 diff=0",
            "Missing or different batch 172 comparison")
    active = 0
    for addr in MISSION172_ENTRIES:
        record = one(rows, f"MISSION172 {addr:06X} ")
        match = re.fullmatch(
            r"MISSION172 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 172 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 172 hook missed adapter calls at {addr:06X}")
        if addr not in MISSION172_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 172 calls at {addr:06X}")
        active += live > 0
    return (f"Mission172 matched {8 * len(MISSION172_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


VIEWMENU173_ENTRIES = {
    0x4320C0: "particles_draw",
    0x46C698: "mission_menu_update",
    0x46CC74: "mission_menu_draw",
    0x46CFF4: "mission_menu_input",
    0x4C56B0: "view_center_set_4c56b0",
    0x4C576C: "view_scale_set_4c576c",
    0x4DD0DC: "input_consume_key",
    0x4E0D04: "view_frustum_init_4e0d04",
    0x4E11B0: "view_zoom_4e11b0",
    0x4E1498: "view_setup_4e1498",
    0x4E1750: "view_transform_4e1750",
}
VIEWMENU173_FIXTURE_ONLY = frozenset()


def check_viewmenu173(source, hooks, lines, counts):
    """Separate batch 173 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("VIEWMENU173", "VIEWMENUTEST173"))]
    if (not rows and VIEWMENU173_ENTRIES.keys().isdisjoint(hooks)
            and "run173(" not in source and "VIEWMENU173" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in VIEWMENU173_ENTRIES.items()),
            "Missing or mislabeled batch 173 hook")
    require(all(token in source for token in ("run173(0);", "run173(1);",
                                              "VIEWMENU173 ", "VIEWMENUTEST173 ")),
            "Missing batch 173 comparison driver")
    require(len(rows) == len(VIEWMENU173_ENTRIES) + 1
            and rows[-1] == "VIEWMENUTEST173 bad=0 diff=0",
            "Missing or different batch 173 comparison")
    active = 0
    for addr in VIEWMENU173_ENTRIES:
        record = one(rows, f"VIEWMENU173 {addr:06X} ")
        match = re.fullmatch(
            r"VIEWMENU173 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 173 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 173 hook missed adapter calls at {addr:06X}")
        if addr not in VIEWMENU173_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 173 calls at {addr:06X}")
        active += live > 0
    return (f"ViewMenu173 matched {8 * len(VIEWMENU173_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


WORLDFX174_ENTRIES = {
    0x417028: "fx_ribbons_draw",
    0x41D750: "fx_flares_draw",
    0x437C10: "fx_debris_sync",
    0x438324: "fx_lightning_draw",
    0x438D54: "health_bars_draw",
    0x4391C4: "clip_point_to_rect",
    0x4392F8: "beacon_reticle_draw",
    0x448C10: "fx_beams_draw",
    0x4879E4: "fx_trigger_lightning_draw",
    0x490160: "fx_stream_spawn",
    0x4A9F34: "fx_draw_dispatch",
    0x4AD9E0: "line_packet_draw_clipped",
    0x4ADA44: "clip_rect_set",
    0x4D85C0: "poly_backface_cull",
    0x4E427C: "sky_geometry_draw",
}
WORLDFX174_FIXTURE_ONLY = frozenset()


def check_worldfx174(source, hooks, lines, counts):
    """Separate batch 174 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("WORLDFX174", "WORLDFXTEST174"))]
    if (not rows and WORLDFX174_ENTRIES.keys().isdisjoint(hooks)
            and "run174(" not in source and "WORLDFX174" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in WORLDFX174_ENTRIES.items()),
            "Missing or mislabeled batch 174 hook")
    require(all(token in source for token in ("run174(0);", "run174(1);",
                                              "WORLDFX174 ", "WORLDFXTEST174 ")),
            "Missing batch 174 comparison driver")
    require(len(rows) == len(WORLDFX174_ENTRIES) + 1
            and rows[-1] == "WORLDFXTEST174 bad=0 diff=0",
            "Missing or different batch 174 comparison")
    active = 0
    for addr in WORLDFX174_ENTRIES:
        record = one(rows, f"WORLDFX174 {addr:06X} ")
        match = re.fullmatch(
            r"WORLDFX174 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 174 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 174 hook missed adapter calls at {addr:06X}")
        if addr not in WORLDFX174_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 174 calls at {addr:06X}")
        active += live > 0
    return (f"WorldFX174 matched {8 * len(WORLDFX174_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


HUD175_ENTRIES = {
    0x4375AC: "hud_help_close",
    0x43B270: "clip_line_2d",
    0x43B944: "hud_overlay_screen_draw",
    0x43D874: "hud_bitmap_draw",
    0x43D9D8: "hud_label_draw",
    0x43DC14: "hud_centered_label_draw",
    0x43DF34: "hud_icon_set_frames",
    0x43DFE8: "hud_weapon_icon_draw",
    0x43E0EC: "hud_damage_level_set",
    0x43E1F4: "hud_damage_icon_draw",
    0x43E30C: "hud_bar_draw",
    0x43E644: "hud_line_draw_clipped",
    0x43E6D0: "hud_blip_shape_draw",
    0x43EE14: "hud_target_brackets_draw",
    0x43F438: "hud_unit_names_draw",
    0x43F878: "hud_radar_draw",
    0x441754: "hud_stat_update",
    0x441E48: "hud_draw_inner",
    0x442030: "hud_prepare_inner",
    0x4424E0: "hud_finish_inner",
    0x47AC64: "hud_set_redraw_5299d0",
    0x4C5230: "cos_4c5230",
    0x4CC524: "fps_get_4cc524",
    0x4ECB40: "text_style_ctor",
    0x4ECBD8: "text_style_dtor",
    0x4ED820: "text_measure_4ed820",
    0x4ED8B4: "text_set_fg_rgb",
    0x4ED8C0: "text_set_bg_rgb",
}
HUD175_FIXTURE_ONLY = frozenset({
    0x4375AC,  # hud_help_close: only when closing help/overlay or pressing hotkey
    0x4CC524,  # fps_get_4cc524: only when FPS cheat flag 0xC is enabled
})


def check_hud175(source, hooks, lines, counts):
    """Separate batch 175 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("HUD175", "HUDTEST175"))]
    if (not rows and HUD175_ENTRIES.keys().isdisjoint(hooks)
            and "run175(" not in source and "HUD175" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in HUD175_ENTRIES.items()),
            "Missing or mislabeled batch 175 hook")
    require(all(token in source for token in ("run175(0);", "run175(1);",
                                              "HUD175 ", "HUDTEST175 ")),
            "Missing batch 175 comparison driver")
    require(len(rows) == len(HUD175_ENTRIES) + 1
            and rows[-1] == "HUDTEST175 bad=0 diff=0",
            "Missing or different batch 175 comparison")
    active = 0
    for addr in HUD175_ENTRIES:
        record = one(rows, f"HUD175 {addr:06X} ")
        match = re.fullmatch(
            r"HUD175 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 175 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 175 hook missed adapter calls at {addr:06X}")
        if addr not in HUD175_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 175 calls at {addr:06X}")
        active += live > 0
    return (f"Hud175 matched {8 * len(HUD175_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


AUDIO176_ENTRIES = {
    0x426958: "entity_slot_426958",
    0x4AF288: "sound_event_loop",
    0x4B24D0: "sound_closest2_vec3",
    0x4B2740: "sound_mission7_emitter",
    0x4B29F8: "music_cue_set",
    0x4B380C: "music_track_switch",
    0x4B3BA0: "ambient_sound_tick",
    0x4B4A24: "music_state_transition",
    0x4B4DFC: "music_combat_check",
    0x4B5008: "music_mission_tick",
    0x4B5C9C: "cd_track_play_segment",
    0x4CC564: "time_mark_us",
    0x4D24E0: "qmix_music_play",
    0x4D2694: "qmix_music_get_pos",
    0x4D2770: "qmix_music_set_vol",
    0x4D288C: "qmix_music_stop",
    0x4D2B3C: "qmix_ambient_play",
    0x4D2CAC: "qmix_ambient_set_vol",
    0x4D2D78: "qmix_ambient_stop",
    0x4F8478: "cd_set_play_range",
    0x4F84F8: "cd_status_pos",
    0x4F8654: "cd_status_mode",
    0x4F966C: "cd_music_play",
    0x4F968C: "cd_music_pause",
    0x4F96B4: "cd_music_pos",
    0x4FF408: "mixer_set_cd_volume",
    0x4FF604: "mixer_apply_preset",
    0x4FFC50: "mixer_set_line_volume",
    0x513A7C: "crt_strstr",
}
AUDIO176_FIXTURE_ONLY = frozenset({
    0x426958,  # entity_slot_426958: 0x83/0x84/0x85 emitters absent on Mik01
    0x4B24D0,  # sound_closest2_vec3: only called by mission 7 emitter
    0x4B2740,  # sound_mission7_emitter: mission 7 only
    0x4B4DFC,  # music_combat_check: missions 5 and 11 only
    0x4B5C9C,  # cd_track_play_segment: CD segment restart (0 on Software, 1 on D3D)
    0x4D24E0,  # qmix_music_play: no QMixer music streams started in GOG Mik01
    0x4D2694,  # qmix_music_get_pos: only queried when QMixer music stream active
    0x4D2770,  # qmix_music_set_vol: only when QMixer music volume dirty
    0x4D2B3C,  # qmix_ambient_play: no QMixer ambient stream started on Mik01
    0x4D2CAC,  # qmix_ambient_set_vol: only when QMixer ambient stream active
    0x4F968C,  # cd_music_pause: pause menu only
    0x513A7C,  # crt_strstr: only on CD mixer aux fallback
})


def check_audio176(source, hooks, lines, counts):
    """Separate batch 176 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("AUDIO176", "AUDIOTEST176"))]
    if (not rows and AUDIO176_ENTRIES.keys().isdisjoint(hooks)
            and "run176(" not in source and "AUDIO176" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in AUDIO176_ENTRIES.items()),
            "Missing or mislabeled batch 176 hook")
    require(all(token in source for token in ("run176(0);", "run176(1);",
                                              "AUDIO176 ", "AUDIOTEST176 ")),
            "Missing batch 176 comparison driver")
    require(len(rows) == len(AUDIO176_ENTRIES) + 1
            and rows[-1] == "AUDIOTEST176 bad=0 diff=0",
            "Missing or different batch 176 comparison")
    active = 0
    for addr in AUDIO176_ENTRIES:
        record = one(rows, f"AUDIO176 {addr:06X} ")
        match = re.fullmatch(
            r"AUDIO176 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 176 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 176 hook missed adapter calls at {addr:06X}")
        if addr not in AUDIO176_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 176 calls at {addr:06X}")
        active += live > 0
    return (f"Audio176 matched {8 * len(AUDIO176_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


SIM177_ENTRIES = {
    0x4235A0: "door_anim_tick",
    0x426C94: "blow_tower_tick",
    0x4270C4: "structure_collapse_reset",
    0x427324: "structure_collapse_tick",
    0x427C28: "vec3_jitter_rand",
    0x427D84: "patrol_mover_tick",
    0x431E0C: "particle_spawn_vel",
    0x433E68: "collapse_marker_trigger",
    0x436740: "unit_slot_436740",
    0x438B88: "target_overlay_tick",
    0x466F28: "net_queue_event4",
    0x46E01C: "powerup_respawn_tick",
    0x473B50: "player_health_pct",
    0x49DE00: "world_switch_set_state",
    0x49DF20: "vec3_look_angles",
    0x4A2AEC: "mission_voice_timer_tick",
    0x4A690C: "camera_tick",
    0x4A8458: "camera_wall_clip",
    0x4AE940: "sound_stop_current",
    0x4AF21C: "sound_door_pos_get",
    0x4AF264: "sound_special_door_pos",
    0x4B5F08: "sound_set_player_pos",
    0x4B5F18: "sound_set_player_hp",
    0x4B5F20: "sound_set_underwater",
    0x4B5F28: "sound_set_splash_state",
    0x4B6A94: "sound_emitter_set_pos",
    0x4C6404: "angle_approach_i16",
    0x4C8F38: "world_raycast",
    0x4CC52C: "frame_dt_sec",
    0x4CC534: "frame_dt_scaled_sec",
    0x4DF1CC: "anim_node_set_frame",
    0x4DF6CC: "shatter_collect_tris",
    0x4E1AF8: "camera_set_look_target",
    0x4E1B78: "view_set_angles",
    0x4E1BD0: "view_set_pos",
    0x4E4B08: "shatter_spawn",
    0x4E5960: "shatter_record_parts",
}
SIM177_FIXTURE_ONLY = frozenset({
    0x4270C4,  # structure_collapse_reset: demolition mission only
    0x427C28,  # vec3_jitter_rand: demolition explosions only
    0x431E0C,  # particle_spawn_vel: demolition/explosion FX only
    0x433E68,  # collapse_marker_trigger: blow_tower_tick only
    0x466F28,  # net_queue_event4: multiplayer respawn broadcast only
    0x4AF21C,  # sound_door_pos_get: active door close only
    0x4AF264,  # sound_special_door_pos: special door close only
    0x4B6A94,  # sound_emitter_set_pos: active patrol mover emitter only
})


def check_sim177(source, hooks, lines, counts):
    """Separate batch 177 pre/post fixtures from live mission calls."""
    rows = [line for line in lines if line.lstrip().startswith(("SIM177", "SIMTEST177"))]
    if (not rows and SIM177_ENTRIES.keys().isdisjoint(hooks)
            and "run177(" not in source and "SIM177" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in SIM177_ENTRIES.items()),
            "Missing or mislabeled batch 177 hook")
    require(all(token in source for token in ("run177(0);", "run177(1);",
                                              "SIM177 ", "SIMTEST177 ")),
            "Missing batch 177 comparison driver")
    require(len(rows) == len(SIM177_ENTRIES) + 1
            and rows[-1] == "SIMTEST177 bad=0 diff=0",
            "Missing or different batch 177 comparison")
    active = 0
    for addr in SIM177_ENTRIES:
        record = one(rows, f"SIM177 {addr:06X} ")
        match = re.fullmatch(
            r"SIM177 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 177 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 177 hook missed adapter calls at {addr:06X}")
        if addr not in SIM177_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 177 calls at {addr:06X}")
        active += live > 0
    return (f"Sim177 matched {8 * len(SIM177_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


UNITS178_ENTRIES = {
    0x4117E8: "unit_count_get",
    0x411808: "squad_waypoint_tick",
    0x4119C4: "squad_abstract_combat",
    0x411B7C: "squad_unmaterialized_order_tick",
    0x411E78: "units_update_tick",
    0x41230C: "squad_materialize",
    0x4124DC: "squad_abstract_move",
    0x412760: "units_lod_materialize",
    0x413FE0: "squad_acquire_target",
    0x4334B0: "formation_offset_local",
    0x4335E4: "formation_offset_world",
    0x436738: "actor_list_count",
    0x436754: "actor_list_base",
    0x453464: "live_unit_attach_visual",
    0x454A34: "live_unit_arrived",
    0x4824B0: "actor_bind_node",
    0x4824F8: "actor_set_pos",
    0x48250C: "actor_set_angles",
    0x4843A8: "nav_point_get",
    0x485E2C: "trigger_event_fire",
    0x4860C4: "mission_unit_find",
}

UNITS178_FIXTURE_ONLY = frozenset()


def check_units178(source, hooks, lines, counts):
    """Compare batch 178 units/AI fixtures separately from live Mik01 walk calls."""
    rows = [line for line in lines
            if line.lstrip().startswith(("UNITS178 ", "UNITSTEST178 "))]
    if (not rows and UNITS178_ENTRIES.keys().isdisjoint(hooks)
            and "run178(" not in source and "UNITS178 " not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in UNITS178_ENTRIES.items()),
            "Missing or mislabeled batch 178 hook")
    require(all(token in source for token in ("run178(0);", "run178(1);",
                                              "UNITS178 ", "UNITSTEST178 ")),
            "Missing batch 178 comparison driver")
    require(len(rows) == len(UNITS178_ENTRIES) + 1
            and rows[-1] == "UNITSTEST178 bad=0 diff=0",
            "Missing or different batch 178 comparison")
    active = 0
    for addr in UNITS178_ENTRIES:
        record = one(rows, f"UNITS178 {addr:06X} ")
        match = re.fullmatch(
            r"UNITS178 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 178 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 178 hook missed adapter calls at {addr:06X}")
        if addr not in UNITS178_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 178 calls at {addr:06X}")
        active += live > 0
    return (f"Units178 matched {8 * len(UNITS178_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


PROJ179_ENTRIES = {
    0x416F0C: "trail_ribbon_tick",
    0x41E59C: "proj_linear_step",
    0x426AFC: "destructible_splash_loop",
    0x431734: "collide_push_vec",
    0x431E54: "explosion_particle_spawn",
    0x433698: "burn_slot_step",
    0x433874: "burn_pool_tick",
    0x437F04: "ballistic_ground_test",
    0x438070: "ground_height_query",
    0x45161C: "ballistic_slot_free",
    0x451624: "ballistic_mover_tick",
    0x451760: "homing_slot_free",
    0x451770: "homing_steer_angles",
    0x451A80: "homing_mover_tick",
    0x477AA0: "actor_segment_hit",
    0x48FEE0: "swarm_slot_free",
    0x48FF48: "swarm_mover_tick",
    0x4A8B58: "proj_free",
    0x4A8C4C: "proj_world_ray_hit",
    0x4A8D28: "proj_collide_step",
    0x4A9888: "proj_env_pool_tick",
    0x4AB374: "proj_detonate",
    0x4B2920: "proj_loop_sound_id",
    0x4C5140: "vec3_normalize_q12",
    0x4DFB18: "voxel_grid_cell_empty",
    0x4EAFF0: "part_collide_world",
    0x4EB8EC: "world_cell_ray",
    0x4EBA08: "world_ray_segment",
    0x4EBFB4: "terrain_height_at",
}

PROJ179_FIXTURE_ONLY = frozenset({
    0x45161C,  # ballistic_slot_free: ballistic projectile expiry only
    0x451760,  # homing_slot_free: homing missile expiry only
    0x451770,  # homing_steer_angles: active homing missile only
    0x48FEE0,  # swarm_slot_free: swarm missile expiry only
    0x4C5140,  # vec3_normalize_q12: sphere world boundary collision only
})


def check_proj179(source, hooks, lines, counts):
    """Compare batch 179 projectile/env fixtures separately from live Mik01 calls."""
    rows = [line for line in lines
            if line.lstrip().startswith(("PROJ179 ", "PROJTEST179 "))]
    if (not rows and PROJ179_ENTRIES.keys().isdisjoint(hooks)
            and "run179(" not in source and "PROJ179 " not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in PROJ179_ENTRIES.items()),
            "Missing or mislabeled batch 179 hook")
    require(all(token in source for token in ("run179(0);", "run179(1);",
                                              "PROJ179 ", "PROJTEST179 ")),
            "Missing batch 179 comparison driver")
    require(len(rows) == len(PROJ179_ENTRIES) + 1
            and rows[-1] == "PROJTEST179 bad=0 diff=0",
            "Missing or different batch 179 comparison")
    active = 0
    for addr in PROJ179_ENTRIES:
        record = one(rows, f"PROJ179 {addr:06X} ")
        match = re.fullmatch(
            r"PROJ179 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 179 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 179 hook missed adapter calls at {addr:06X}")
        if addr not in PROJ179_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 179 calls at {addr:06X}")
        active += live > 0
    return (f"Proj179 matched {8 * len(PROJ179_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


PLAYER180_ENTRIES = {
    0x416434: "player_anim_posture_step",
    0x42B9D4: "player_angles_integrate",
    0x42BBCC: "player_pos_integrate",
    0x42C314: "kbd_turn_read",
    0x42CAE4: "kbd_walk_read",
    0x42D094: "kbd_pitch_read",
    0x42DD84: "kbd_airborne_read",
    0x42F8E0: "player_physics_collide",
    0x4315CC: "player_slide_response",
    0x433A14: "burn_zone_check",
    0x436554: "auto_target_scan",
    0x4371EC: "hud_flag_set",
    0x4371F4: "hud_flag_get",
    0x4373B0: "target_box_update",
    0x4373F4: "target_box_clear",
    0x4392D0: "player_aim_origin_set",
    0x43E598: "hud_marker_init",
    0x43EBE4: "hud_compass_marker_push",
    0x4412D0: "player_hud_trail_push",
    0x441340: "hud_marker_add",
    0x441520: "hud_player_pos_update",
    0x441664: "hud_ammo_format",
    0x44F1E0: "target_slot_clear",
    0x44F21C: "target_validate",
    0x46E2B0: "pickup_find_near",
    0x46E4D0: "player_hud_nav_markers",
    0x470EA4: "player_world_bounds_check",
    0x475808: "weapon_cooldown_tick",
    0x485EB8: "trigger_player_area_tick",
    0x4ADD90: "reticle_state_set",
    0x4CDC6C: "input_any_move_pressed",
    0x4CDCF8: "input_action_read",
    0x4DF86C: "world_query_scale_get",
    0x4E32A0: "world_point_query",
    0x505A1C: "input_dev_any_pressed",
}

PLAYER180_FIXTURE_ONLY = frozenset({
    0x42C314,  # kbd_turn_read: keyboard turn inactive on Mik01 walk
    0x42CAE4,  # kbd_walk_read: keyboard walk inactive on Mik01 walk
    0x42D094,  # kbd_pitch_read: keyboard pitch inactive on Mik01 walk
    0x4371EC,  # hud_flag_set: HUD toggle unused on Mik01 walk
    0x4373B0,  # target_box_update: locked target only
    0x44F21C,  # target_validate: locked target validation only
    0x505A1C,  # input_dev_any_pressed: action 7 slot 0 only
})


def check_player180(source, hooks, lines, counts):
    """Compare batch 180 player/HUD/physics fixtures separately from live Mik01 calls."""
    rows = [line for line in lines
            if line.lstrip().startswith(("PLAYER180 ", "PLAYERTEST180 "))]
    if (not rows and PLAYER180_ENTRIES.keys().isdisjoint(hooks)
            and "run180(" not in source and "PLAYER180 " not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in PLAYER180_ENTRIES.items()),
            "Missing or mislabeled batch 180 hook")
    require(all(token in source for token in ("run180(0);", "run180(1);",
                                              "PLAYER180 ", "PLAYERTEST180 ")),
            "Missing batch 180 comparison driver")
    require(len(rows) == len(PLAYER180_ENTRIES) + 1
            and rows[-1] == "PLAYERTEST180 bad=0 diff=0",
            "Missing or different batch 180 comparison")
    active = 0
    for addr in PLAYER180_ENTRIES:
        record = one(rows, f"PLAYER180 {addr:06X} ")
        match = re.fullmatch(
            r"PLAYER180 [0-9A-F]{6} original=8 installed=8 calls=8 "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 180 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 180 hook missed adapter calls at {addr:06X}")
        if addr not in PLAYER180_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 180 calls at {addr:06X}")
        active += live > 0
    return (f"Player180 matched {8 * len(PLAYER180_ENTRIES)} cases, "
            f"{active} entries reached outside fixtures")


CLOSE181_ENTRIES = {
    0x41EFD4: "action_cheat_dispatch",
    0x428980: "player_body_control_tick",
    0x433F70: "mission_sim_tick",
    0x452244: "unit_stats_init_by_type",
    0x46E974: "player_local_actions_tick",
    0x47117C: "player_sim_tick",
}

CLOSE181_CASES = {
    0x41EFD4: 48,
    0x428980: 8,
    0x433F70: 8,
    0x452244: 40,
    0x46E974: 8,
    0x47117C: 8,
}

CLOSE181_FIXTURE_ONLY = frozenset({
    0x41EFD4,  # action_cheat_dispatch: cheat key sequences unused on Mik01 walk
})


def check_close181(source, hooks, lines, counts):
    """Compare batch 181 closing mission/player/cheat fixtures separately from live Mik01 calls."""
    rows = [line for line in lines
            if line.lstrip().startswith(("CLOSE181 ", "CLOSETEST181 "))]
    if (not rows and CLOSE181_ENTRIES.keys().isdisjoint(hooks)
            and "run181(" not in source and "CLOSE181 " not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in CLOSE181_ENTRIES.items()),
            "Missing or mislabeled batch 181 hook")
    require(all(token in source for token in ("run181(0);", "run181(1);",
                                              "CLOSE181 ", "CLOSETEST181 ")),
            "Missing batch 181 comparison driver")
    require(len(rows) == len(CLOSE181_ENTRIES) + 1
            and rows[-1] == "CLOSETEST181 bad=0 diff=0",
            "Missing or different batch 181 comparison")
    active = 0
    total_cases = 0
    for addr in CLOSE181_ENTRIES:
        ncases = CLOSE181_CASES[addr]
        total_cases += ncases
        record = one(rows, f"CLOSE181 {addr:06X} ")
        match = re.fullmatch(
            rf"CLOSE181 [0-9A-F]{{6}} original={ncases} installed={ncases} calls={ncases} "
            r"live=(\d+) errors=0000", record)
        require(match, f"Invalid batch 181 comparison at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())),
                f"Batch 181 hook missed adapter calls at {addr:06X}")
        if addr not in CLOSE181_FIXTURE_ONLY:
            require(live > 0, f"Missing in-game batch 181 calls at {addr:06X}")
        active += live > 0
    return (f"Close181 matched {total_cases} cases, "
            f"{active} entries reached outside fixtures")


RULE_ENTRIES = {
    0x4556F8: "net_mode",
    0x455730: "net_slot_status",
    0x45576C: "net_rule_byte0",
    0x45577C: "net_rule_minutes",
    0x455790: "net_rule_score",
    0x4557B0: "net_rule_bit27",
    0x4557C4: "net_rule_bit28",
    0x4557D8: "net_rule_bit29",
    0x4557EC: "net_rule_bit30",
    0x4557FC: "net_rule_bit31",
    0x45580C: "net_write_byte0",
    0x455838: "net_write_minutes",
    0x455864: "net_write_score",
    0x4558A4: "net_write_bit27",
    0x4558D4: "net_write_bit28",
    0x455904: "net_write_bit29",
    0x455934: "net_write_bit30",
    0x455964: "net_write_bit31",
}


def check_rules(source, hooks, lines, counts):
    """Compare local fixtures separately from actual calls during a walk."""
    rows = [line for line in lines if line.lstrip().startswith(("RULE169", "RULES169"))]
    if (not rows and RULE_ENTRIES.keys().isdisjoint(hooks)
            and "run169(" not in source and "RULE169" not in source):
        return None
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in RULE_ENTRIES.items()), "Missing or mislabeled settings hook")
    require(all(token in source for token in ("run169(0);", "run169(1);", "RULE169 ", "RULES169 ")),
            "Missing settings comparison driver")
    require(len(rows) == len(RULE_ENTRIES) + 1 and rows[-1] == "RULES169 bad=0 diff=0",
            "Missing or different settings comparison")
    total = 0
    for addr in RULE_ENTRIES:
        record = one(rows, f"RULE169 {addr:06X} ")
        match = re.fullmatch(r"RULE169 [0-9A-F]{6} original=64 installed=64 calls=64 live=([0-9]+)",
                             record)
        require(match, f"Incomplete settings fixtures at {addr:06X}")
        live = int(match[1])
        require(live >= sum(counts.get(addr, ())), "Settings entry missed measured calls")
        if addr == 0x4556F8:
            require(live > 0, "Missing in-game mode reader activity")
        total += live
    return f"Settings matched {64 * len(RULE_ENTRIES)} cases, calls outside fixtures {total}"


SURFACE_ENTRIES = {0x4EEBCC: "surface_lock", 0x4EEC98: "surface_unlock"}


def check_surfaces(source, hooks, lines, direct3d):
    """Compare the two general entries separately from backbuffer traffic."""
    rows = [s for s in lines if s.lstrip().startswith("SURFACE168")]
    details = [s for s in lines if s.lstrip().startswith("LOCK168")]
    if (SURFACE_ENTRIES.keys().isdisjoint(hooks) and "SURFACE168" not in source
            and "LOCK168" not in source and not details
            and "run168(" not in source and not rows):
        return None  # Older capture.
    require(all(addr in hooks and hooks[addr][1] == name
                for addr, name in SURFACE_ENTRIES.items()), "Missing or mislabeled surface hooks")
    require("SURFACE168 " in source and "run168(0);" in source and "run168(1);" in source,
            "Missing before/after surface probes")
    require(len(rows) == 1, "Expected one surface comparison")
    match = re.fullmatch(r"SURFACE168 original=240,30 installed=240,30 diff=0 bad=0 "
                         r"live=([0-9]+),([0-9]+)", rows[0])
    require(match, "Incomplete or different surface results")
    locks, unlocks = map(int, match.groups())
    require("LOCK168 " in source and len(details) == 1, "Missing live surface results")
    live = re.fullmatch(r"LOCK168 errors=0,0 empty=0 uncleared=0 outputs=([0-9]+),([0-9]+),"
                        r"([0-9]+),([0-9]+) explicit=([0-9]+),([0-9]+) rect=0 addr=([0-9]+)",
                        details[0])
    require(live, "Invalid surface arguments, outputs or results")
    common, pixels, pitch, both, selected, released, addresses = map(int, live.groups())
    require(locks == unlocks == common + both and pixels == pitch == 0
            and selected == released <= locks and addresses <= unlocks,
            "Surface call counts disagree")
    require((locks > 0) == direct3d, "Unexpected general surface route")
    if direct3d:
        require(both == locks and 0 < selected < locks and addresses == 0,
                "Expected local outputs and both selector paths")
    return (f"Surface fixtures 240 locks, 30 unlocks matched. "
            f"General entries outside fixtures {locks} locks, {unlocks} unlocks, "
            f"{both} local output pairs, {selected} explicit selectors, {addresses} addresses")


def check_pair(software, direct3d, build, root=ROOT, comparison=False, details=False):
    source = read(build / PROXY)
    hooks = hook_records(source)
    observers = {a for a, name in WALK_OBSERVERS.items() if a in hooks and hooks[a][1] == name}
    collect = {a for a, name in COLLECT_OBSERVERS.items() if a in hooks and hooks[a][1] == name}
    edge = {a for a, name in EDGE_OBSERVERS.items() if a in hooks and hooks[a][1] == name}
    tile_control = tile_mode(hooks)
    sw_control = software_mode(source, hooks)
    installed = hooks.keys() - {CD} - observers - collect - edge
    if tile_control:
        installed.difference_update(TILE_OBSERVERS)
    draw_control = None
    if "fixtures166(" in source:
        draw_control = True
    elif not installed.isdisjoint(TILE_DRAWS) or "DRAW166 " in source:
        draw_control = False
        names = ("sw_draw_lit", "sw_draw_overlap", "sw_draw_mask",
                 "sw_draw_mmx_mode", "sw_draw_mmx", "sw_draw_scalar_mode", "sw_draw_scalar")
        require(all(a in installed and hooks[a][1] == n for a, n in zip(TILE_DRAWS, names)),
                "Missing or mislabeled software draws")
    if edge or "watch_scan164(" in source:
        require(edge == EDGE_OBSERVERS.keys() and installed.isdisjoint(SUBMIT_ENTRIES),
                "Missing or mixed edge observers")
    elif not installed.isdisjoint(SUBMIT_ENTRIES):
        require(all(a in installed and hooks[a][1] == name for a, name in SUBMIT_ENTRIES.items()),
                "Partial packet consumer replacement")
    if "s163_draw(" in source or collect:
        require(collect == COLLECT_OBSERVERS.keys() and installed.isdisjoint(COLLECT_ENTRIES),
                "Missing or mixed collection observers")
    if "qa_frame_note" in source or observers:
        expected = set(WALK_OBSERVERS) if installed.isdisjoint(WALK_ENTRIES) else set()
        require(observers == expected, "Missing or mixed packet observers")
    symbols, _, literal = inventory(root)
    thunks = imports(read(root / SYMBOLS))
    known = literal.keys() | supplemental_inventory(root).keys()
    data = []
    result = []
    require(CD in hooks and hooks[CD][1] == "cd_find_drive_by_label",
            "Expected the GOG 1.0 CD hook definition")
    for run, renderer, place, option in [(software, "0", "GOG", "walk"),
                                         (direct3d, "1", "DG", "walk-flip-repeat")]:
        result.append(verify(run, build))
        meta = json.loads(read(run / "end.json"))
        lines = read(run / "trace.txt").splitlines()
        require(meta["place"] == place and meta["renderer"] == renderer
                and meta["options"] == [option]
                and one(lines, "QA ") == f"QA mode=mik01 renderer={renderer} opts={option}",
                "Unexpected driver or route")
        require("owhook: OW_CD_FINDER=gog, leaving GOG's stub in place" in
                read(run / "owhook.log").splitlines(), "Unexpected CD mode")
        polls = int(fields(one(lines, "END "))["poll"])
        if comparison:
            require(installed.isdisjoint(NEW), "Control already replaces batch 154 targets")
            result.append(control(lines, polls))
            continue
        surfaces = check_surfaces(source, hooks, lines, renderer == "1")
        if surfaces is not None:
            result.append(surfaces)
        counts = targets(lines)
        rules = check_rules(source, hooks, lines, counts)
        ui = check_ui(source, hooks, lines, counts)
        if ui is not None:
            require(rules is not None, "Missing motion driver for UI build")
            result.append(ui)
        cleanup171 = check_cleanup171(source, hooks, lines, counts)
        if cleanup171 is not None:
            require(ui is not None, "Missing UI driver for batch 171 build")
            result.append(cleanup171)
        mission172 = check_mission172(source, hooks, lines, counts)
        if mission172 is not None:
            require(cleanup171 is not None, "Missing batch 171 driver for batch 172 build")
            result.append(mission172)
        viewmenu173 = check_viewmenu173(source, hooks, lines, counts)
        if viewmenu173 is not None:
            require(mission172 is not None, "Missing batch 172 driver for batch 173 build")
            result.append(viewmenu173)
        worldfx174 = check_worldfx174(source, hooks, lines, counts)
        if worldfx174 is not None:
            require(viewmenu173 is not None, "Missing batch 173 driver for batch 174 build")
            result.append(worldfx174)
        hud175 = check_hud175(source, hooks, lines, counts)
        if hud175 is not None:
            require(worldfx174 is not None, "Missing batch 174 driver for batch 175 build")
            result.append(hud175)
        audio176 = check_audio176(source, hooks, lines, counts)
        if audio176 is not None:
            require(hud175 is not None, "Missing batch 175 driver for batch 176 build")
            result.append(audio176)
        sim177 = check_sim177(source, hooks, lines, counts)
        if sim177 is not None:
            require(audio176 is not None, "Missing batch 176 driver for batch 177 build")
            result.append(sim177)
        units178 = check_units178(source, hooks, lines, counts)
        if units178 is not None:
            require(sim177 is not None, "Missing batch 177 driver for batch 178 build")
            result.append(units178)
        proj179 = check_proj179(source, hooks, lines, counts)
        if proj179 is not None:
            require(units178 is not None, "Missing batch 178 driver for batch 179 build")
            result.append(proj179)
        player180 = check_player180(source, hooks, lines, counts)
        if player180 is not None:
            require(proj179 is not None, "Missing batch 179 driver for batch 180 build")
            result.append(player180)
        close181 = check_close181(source, hooks, lines, counts)
        if close181 is not None:
            require(player180 is not None, "Missing batch 180 driver for batch 181 build")
            result.append(close181)
        if rules is not None:
            result.append(rules)
            result.append(check_opening_motion(lines, ground=ui is not None))
        require(counts.get(CLOCK) == (0, polls, 0) and counts[CLIP][1] > 0
                and counts[RATE][1] >= polls and CD in counts, "Missing clock, clip or CD calls")
        if CLIP in installed:
            for addr in NEW:
                name = hooks[addr][1]
                actual = int(one(lines, f"ENTRY {name} ").split()[2])
                observed = sum(counts.get(addr, ()))
                require(actual >= observed, f"More calls than entries for {name}")
                if addr in (CLOCK, RATE):
                    require(actual == observed, f"Unexpected extra entries for {name}")
                if addr == CLIP:
                    result.append(f"Clipper entries {actual}, adapter calls {observed}")
        if BOUNDS in installed or any(s.startswith("BOUNDS ") for s in lines):
            result.append(check_bounds(lines, counts, installed))
        if (not installed.isdisjoint(PACKET_ENTRIES) or "qa_packet_regs" in source
                or any(s.startswith("PACKETS ") for s in lines)):
            result.append(check_packets(lines, counts, installed, renderer == "1"))
        if (not installed.isdisjoint(SPRITE_ENTRIES) or "sprite_regs" in source
                or any(s.startswith("SPRITE ") for s in lines)):
            result.append(check_sprites(lines, counts, installed))
        if not installed.isdisjoint(QUEUE_ENTRIES) or any(s.startswith("QUEUE ") for s in lines):
            result.append(check_queue(lines, counts, installed))
        if not installed.isdisjoint(DISPATCH) or any(s.startswith("NODE ") for s in lines):
            result.append(check_dispatch(lines, counts, installed))
        if (not installed.isdisjoint(TRACK_ENTRIES) or "tr_check(" in source
                or any(s.startswith(("TRACK ", "TRACKDIFF ")) for s in lines)):
            result.append(check_tracks(lines, counts, installed))
        if (not installed.isdisjoint(LOOP_ENTRIES) or "qa_track_note" in source
                or any(s.startswith(("LOOP ", "FILL ", "ORIGIN ")) for s in lines)):
            result.append(check_loop(lines, counts, installed, polls))
        if (not installed.isdisjoint(WALK_ENTRIES) or "qa_frame_note" in source or observers
                or any(s.startswith(("WALK ", "BACKBUFFER ", "FRAMEFROM ")) for s in lines)):
            result.append(check_walk(lines, counts, installed, polls, renderer == "1"))
        if (not installed.isdisjoint(COLLECT_ENTRIES) or collect
                or any(s.startswith(("KIND ", "COLLECT ", "DIFF163")) for s in lines)):
            result.append(check_collect(lines, counts, installed, polls, renderer == "1"))
        if edge or not installed.isdisjoint(SUBMIT_ENTRIES):
            result.append(check_submit(lines, counts, renderer == "1", bool(edge)))
        else:
            require(not any(l.startswith(("SUBMIT164", "D3CMP", "COMPARE164", "EDGE164", "DIFF164"))
                            for l in lines), "Unexpected packet counters")
        skips, _ = software_skips(lines, renderer == "1", sw_control)
        tile_result = check_tiles(lines, renderer == "1", tile_control, skips)
        if tile_result is not None:
            result.append(tile_result)
        draw_result = check_draws(lines, counts, installed, renderer == "1", draw_control)
        if draw_result is not None:
            result.append(draw_result)
        sw_result = check_software_dispatch(lines, counts, renderer == "1", sw_control)
        if sw_result is not None:
            result.append(sw_result)
        data.append(counts)
        result.append(count_report(run.name, counts.keys(), installed, symbols, thunks))
    if comparison:
        return result
    first, second = data
    union = first.keys() | second.keys()
    result.append(count_report("Union", union, installed, symbols, thunks))
    result.append(f"Observed outside selected source inventory {len(union - known)}")
    if details:
        for addr in sorted(union):
            def fmt(records):
                return "/".join(map(str, records.get(addr, (0, 0, 0))))
            label = symbols.get(addr, thunks.get(addr, ("",)))[0]
            origin = "literal" if addr in literal else "supplemental" if addr in known else "other"
            kind = bucket(addr, installed, symbols, thunks)
            result.append(f"0x{addr:08X} {fmt(first)} {fmt(second)} {kind} {origin} {label}".rstrip())
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("software", "direct3d", "build"):
        cli.add_argument(name, type=Path)
    cli.add_argument("--root", type=Path, default=ROOT, help="source and symbol tree for names")
    cli.add_argument("--comparison", action="store_true", help="verify the batch 154 clip, frame and transform controls")
    cli.add_argument("--details", action="store_true")
    args = cli.parse_args()
    try:
        for item in check_pair(**vars(args)):
            print(item)
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        cli.error(str(exc))
