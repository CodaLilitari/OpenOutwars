"""Offline regression checks for the source-only Phase 2 inventory."""

import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from phase2_inventory import (
    ROOT, call_sites, check_hook_log, functions, hook_sites, imports, inventory, report,
    supplemental_inventory, supplemental_sites,
)


PROXY = """#define OW_CD_FIND_VA 0x00411110u
#define OW_ANGLES_VA 0x00411120u
uint8_t *site = va(base, OW_CD_FIND_VA);
uint8_t *angle_site = va(base, OW_ANGLES_VA);
apply_jmp(site, cd);
apply_jmp(angle_site, angles);
} ff_hooks[] = {
    /* {0x00411140u, {0x90}, 5, old, NULL, "removed"}, */
    {0x00411130u, {0x12, 0x34}, 7, -1,
     (const void *)adapter, NULL, "sample"},
};
"""


class InventoryTests(unittest.TestCase):
    def test_functions_are_distinct_from_data_and_folded_code(self):
        rows = functions(
            '# GOG\naddress,name,kind,confidence,comment\n'
            '00411110,first,func,confirmed,"see, reimplemented src/hook/world.c"\n'
            '00411120,second,func,likely,"reimplemented in C inside another routine"\n'
            '00411130,third,data,confirmed,"reimplemented src/hook/world.c"\n'
        )
        self.assertEqual(rows, {0x411110: ("first", True, 3), 0x411120: ("second", False, 4)})

    def test_unquoted_comma_cannot_hide_replacement_marker(self):
        header = "# GOG\naddress,name,kind,confidence,comment\n"
        with self.assertRaisesRegex(ValueError, "field count at line 3"):
            functions(header + "00411110,test,func,confirmed,code, reimplemented src/hook/a.c\n")

    def test_special_installs_and_table_coordinates(self):
        self.assertEqual(hook_sites(PROXY), {0x411110: 5, 0x411120: 6, 0x411130: 9})
        with self.assertRaisesRegex(ValueError, "special install"):
            hook_sites(PROXY.replace("apply_jmp(site, cd);", ""))
        with self.assertRaisesRegex(ValueError, "duplicate hook"):
            hook_sites(PROXY.replace("0x00411130", "0x00411110"))
        with self.assertRaisesRegex(ValueError, "unrecognized entry"):
            hook_sites(PROXY.replace("0x00411130u", "UNKNOWN"))

    def test_literal_calls_only(self):
        source = r'''/* line 1
            ops->call_regs(0x411111, &args); */
            ops->call_regs(0x411112, &args); // call1(ops, 0x411113)
            (void)lt_call(
                ops, 0X00411114UL, 0);
            log("quoted \"call0(0x411115)\""); call0(0x411112u);
            va(base, 0x411116); va(base, 0x411117);
            call0(computed); call0(0x411118 + offset);
            data(0x411119); call0(0x51DA00); call0(0x40FFFF);
            ops->call_regs(0x411120, &args);
            ops->call_regs(computed, 0x411121); lt_call(0x411122, computed);
        '''
        self.assertEqual(list(call_sites(source)), [
            (0x411112, 3), (0x411114, 5), (0x411112, 6), (0x411120, 10)
        ])

    def test_sound_packet_addresses(self):
        source = "q->send_packet(0x4D0BAC, dev, p); q->send_packet(addr, 0x4D1448, p);"
        self.assertEqual(list(call_sites(source)), [(0x4D0BAC, 1)])

    def test_input_poll_register_bridge(self):
        source = "snd_call(ops, 0x4DD090, 0x29, 0, 0); snd_call(ops, addr, 0, 0, 0);"
        self.assertEqual(list(call_sites(source)), [(0x4DD090, 1)])

    def test_movie_bridge_does_not_treat_arguments_as_targets(self):
        source = ("movie_call(ops, 0x500340, 0x500341, 0, 0, 0, 0);\n"
                  "movie_call(ops, addr, 0x500342, 0, 0, 0, 0);")
        self.assertEqual(list(call_sites(source)), [(0x500340, 1)])

    def test_immediate_typed_calls_and_text_boundaries(self):
        source = '''((ow_seed_fn)va(ow_exe_base, 0x004C65CFu))();
            g.startup_ptr = va(ow_exe_base, 0x0044425Cu);
            sort_key = (compare_fn)va(ow_exe_base, 0x004D46B0u);
            sort_key(a, b);
            return ((ow_ld_imm_fn)va(
                ow_exe_base, 0x0051D89Au))(hwnd, 0);
            (*(ow_qmix_i4_fn *)va(ow_exe_base, 0x01410918u))(1);
            call0(0x410000); call0(0x51D9FF);
            ((foo_fn)va(base, 0x520000))();
        '''
        self.assertEqual(list(call_sites(source)), [
            (0x4C65CF, 1), (0x51D89A, 6), (0x410000, 8), (0x51D9FF, 8)
        ])

    def test_call_through_macro_with_optional_install(self):
        src = PROXY + """
            ((ow_cd_find_entry_fn)va(ow_exe_base,
                                    OW_CD_FIND_VA))(label);
            (ow_cd_find_entry_fn)va(base, OW_ANGLES_VA);
            ((ow_cd_find_entry_fn)va(base, OW_ANGLES_VA + 4))(label);
            ((ow_cd_find_entry_fn)va(base, UNKNOWN))(label);
            ((ow_cd_find_entry_fn)va(base, REDEFINED))(label);
#define REDEFINED 0x00411130u
#define REDEFINED 0x00411140u
            ((ow_cd_find_entry_fn)va(base, REDEFINED))(label);
        """
        line = next(i for i, s in enumerate(src.splitlines(), 1) if "OW_CD_FIND_VA))" in s)
        self.assertEqual(list(supplemental_sites(src)), [(0x411110, line)])
        self.assertFalse(list(call_sites(src)))
        extra = supplemental_inventory(ROOT)
        self.assertEqual(len(extra[0x4CE89C]), 1)

    def test_supplemental_operand_positions(self):
        src = '''lt_call(c->ops, 0x471C2Cu, 0x410001);
            lt_call(ctx.inner->ops, 0x44AB94, 0x410002);
            ow_net_new_ctor(ops, 0x410003, 0x4F7AC8, 0x410004);
            ow_net_delete_sub(ops, p, 0x4F5058);
            part_chain(ops, node, 1, 0x410005, 1,
                       0x4E1AD8);
            part_chain(ops, node, 0, 0, 0, 0);
            lt_call(c->ops, computed, 0x410006);
            lt_call(c->ops, 0x410007 + offset, 0);
            unrelated(ops, node, 1, 0, 1, 0x410008);
            /* lt_call(c->ops, 0x410009, 0); */
            log("ow_net_delete_sub(ops, p, 0x41000A)");
            lt_call(ops, 0x41000B, 0);
        '''
        self.assertEqual(list(call_sites(src)), [(0x41000B, 13)])
        self.assertEqual(list(supplemental_sites(src)), [
            (0x471C2C, 1), (0x44AB94, 2), (0x4F7AC8, 3), (0x4F5058, 4), (0x4E1AD8, 6)
        ])

    def test_hud_and_timed_switch_bindings(self):
        src = """ow_local_hud_pass(eax, (void *)va(base, 0x0072365Cu), 0x442030, ops);
            ow_local_hud_pass(eax, players, 0x442024, ops);
            ow_local_hud_pass(eax, players, 0x471B9C, ops);
            ow_local_hud_pass(eax, players, 0x4424E0 + delta, ops);
            static const uint32_t modes[2] = {0x4DEF30, 0x4DEFB0};
            ren_call(ops, modes[obj[0xA]], eax, 0, 0, i);
            static const uint32_t unused[1] = {0x442011};
            ren_call(ops, unknown, unused[obj[0xA]], 0, 0, i);
        """
        self.assertEqual(list(supplemental_sites(src)),
                         [(0x442030, 1), (0x4DEF30, 5), (0x4DEFB0, 5)])

    def test_supplemental_branch_results_only(self):
        src = '''ops->call(arm == 0x421498 ? 0x4AF238 : 0x4AF26C, &a);
            pl_va(vops, eax != 0 ? 0x46E008u : 0x46E010u, eax, 0, 0, 0);
            uint32_t va = sel == 0 ? 0x4DEF30
                : sel == 1 ? 0x4DEFB0
                : sel == 2 ? 0x4DF040
                : sel == 3 ? 0x4DF0B4 : 0;
            if (va != 0) ren_call(ops, va, 0, 0, 0, 0);
            switch (arm) { case 0x420C44: break; }
            ops->call(computed, flags ? 0x410001 : 0x410002);
            pl_va(vops, addr, sel ? 0x410003 : 0x410004);
            ops->call(flag ? 0x410005 + off : 0x410006 + off, &a);
            uint32_t va = sel ? 0x410007 : 0x410008;
            va = computed;
            ren_call(ops, va, 0, 0, 0, 0);
        '''
        self.assertEqual(list(supplemental_sites(src)), [
            (0x4AF238, 1), (0x4AF26C, 1), (0x46E008, 2), (0x46E010, 2),
            (0x4DEF30, 3), (0x4DEFB0, 4), (0x4DF040, 5), (0x4DF0B4, 6)
        ])

    def test_supplemental_local_binding_requires_call(self):
        src = '''#define OW_FGETC_VA 0x004CDFECu
            ow_fgetc_fn f = (ow_fgetc_fn)va(base, OW_FGETC_VA);
            return f(stream);
            ow_dd_enum_fn fn =
                (ow_dd_enum_fn)va(ow_exe_base, 0x0051D870u);
            if (a) return fn(a);
            return fn(a, b);
            ow_unused_fn cb = (ow_unused_fn)va(base, 0x410001);
            schedule(cb);
            ow_func_fn fn = (ow_func_fn)va(base, 0x410002);
            fn = other; fn();
            ow_func_fn q = (ow_func_fn)va(base, 0x410003);
            ops->q();
            ow_func_fn a = (ow_func_fn)va(base, 0x51DA00);
            a();
            ow_func_fn b = (ow_other_fn)va(base, 0x410004);
            b();
            #define REUSED 0x410006
            #undef REUSED
            ow_func_fn stale = (ow_func_fn)va(base, REUSED);
            stale();
            ow_func_fn c = (ow_func_fn)va(base, 0x410005);
            } void another(void) { c(); }
        '''
        self.assertEqual(list(supplemental_sites(src)), [(0x4CDFEC, 2), (0x51D870, 5)])

    def test_supplemental_tables_follow_the_target_field(self):
        src = '''static const uint32_t cascade[3] = {
                0x4CCB20, 0x46E3C8, 0x411740 };
            r = ops->call_regs(cascade[i], &a);
            static const uint32_t labels[] = {0x420C44, 0x420C5F};
            switch (labels[i]) { case 0x420C44: break; }
            typedef struct { size_t flag; uint32_t setup_va; int stamp; } refresh_offs;
            static void refresh_run(void *r, const refresh_offs *o, int ops) {
                ops->call_regs(o->setup_va, &a);
            }
            static const refresh_offs o = {0x410001, 0x44A708, 0x410002};
            refresh_run(record, &o, ops);
            static const refresh_offs unused = {0, 0x410003, 0};
        '''
        self.assertEqual(list(supplemental_sites(src)), [
            (0x4CCB20, 2), (0x46E3C8, 2), (0x411740, 2), (0x44A708, 10)
        ])
        self.assertEqual(list(supplemental_sites(src.replace('call_regs', 'data'))), [])
        fixed = src.replace('cascade[i]', 'cascade[0]').replace('o->setup_va', 'flag->setup_va')
        self.assertEqual(list(supplemental_sites(fixed)), [])

    def test_supplemental_union_preserves_original_report(self):
        hooks = {0x411130: 9}
        calls = {0x411130: ["a.c:1"], 0x411131: ["a.c:2"]}
        extra = {0x411130: ["a.c:3"], 0x411132: ["b.c:1", "b.c:4"]}
        thunks = {0x411132: ("LIB!service", 7)}
        legacy = list(report({}, hooks, calls, True, thunks))
        self.assertFalse(any("supplemental" in line.lower() for line in legacy))
        lines = list(report({}, hooks, calls, True, thunks, extra))
        self.assertEqual(lines[:8], legacy[:8])
        self.assertIn("Supplemental references 3, distinct targets 2, new targets 1", lines)
        self.assertIn("Combined references 5, distinct targets 3, without function row 3, "
                      "without separate hook 2", lines)
        self.assertIn("  import thunk: 1 targets, 2 references", lines)
        self.assertIn("  potential hook: 1 targets, 2 references", lines)
        self.assertIn("  unresolved: 1 targets, 1 references", lines)
        self.assertEqual(len([s for s in lines if s.startswith("0x")]), 3)
        self.assertTrue(any("calls a.c:1 | supplemental a.c:3" in s for s in lines))
        self.assertTrue(any("LIB!service" in s and "supplemental b.c:1 b.c:4" in s for s in lines))

    def test_cli_includes_supplemental_details(self):
        cmd = [sys.executable, "-B", str(ROOT / "tools/phase2_inventory.py"), "--details"]
        output = subprocess.run(cmd, text=True, capture_output=True, check=True, timeout=10).stdout
        self.assertIn("Literal bridge calls ", output)
        self.assertIn("Supplemental references ", output)
        self.assertIn("Combined references ", output)
        self.assertRegex(output, r"0x004CCB20[^\n]*supplemental src/hook/mission\.c:\d+")

    def test_target_counts_and_details_use_addresses(self):
        symbols = {0x411130: ("sample", True, 5), 0x411132: ("helper", True, 6)}
        calls = {0x411131: ["a.c:5", "a.c:7"], 0x411130: ["a.c:8"]}
        lines = list(report(symbols, hook_sites(PROXY), calls, details=True))
        self.assertIn("Marked without separate hook 1, hooks without function row 2", lines)
        self.assertIn("Literal bridge calls 3, distinct targets 2, without function row 1, "
                      "without separate hook 1", lines)
        self.assertIn("0x00411131 | no function row | calls a.c:5 a.c:7", lines)
        entries = [line for line in lines if line.startswith("0x")]
        self.assertEqual(entries, sorted(entries))
        self.assertEqual(len(entries), 5)

    def test_call_classes_are_disjoint_and_count_sites(self):
        table = imports(
            '# GOG\naddress,name,kind,confidence,comment\n'
            '00411200,service,thunk,confirmed,LIB!service\n'
            '00411201,unknown,thunk,guess,LIB!maybe\n'
        )
        symbols = {0x411202: ("folded", True, 5)}
        calls = {0x411200: ["a", "b"], 0x411201: ["c"], 0x411202: ["d"],
                 0x411130: ["e", "f", "g"]}
        lines = list(report(symbols, hook_sites(PROXY), calls, True, table))
        self.assertIn("  potential hook: 1 targets, 3 literal calls", lines)
        self.assertIn("  unhooked function: 1 targets, 1 literal calls", lines)
        self.assertIn("  import thunk: 1 targets, 2 literal calls", lines)
        self.assertIn("  unresolved: 1 targets, 1 literal calls", lines)
        self.assertTrue(any("0x00411200 | import thunk | LIB!service |" in s for s in lines))
        self.assertIn("0x00411201 | no function row | calls c", lines)
        with self.assertRaisesRegex(ValueError, "overlaps"):
            list(report(symbols, hook_sites(PROXY), calls, thunks={0x411202: ("bad", 1)}))

    def test_one_run_with_or_without_original_comparisons(self):
        log = """owhook: GOG 1.0 exe recognised, installing hooks
owhook: OW_CD_FINDER=gog, leaving GOG's stub in place
owhook: angles_to_matrix hooked (shadow-checking the original)
owhook: sample hooked
owhook: unrelated diagnostic"""
        self.assertEqual(check_hook_log(PROXY, log), (2, 1))
        disabled = log.replace(
            'owhook: OW_CD_FINDER=gog, leaving GOG\'s stub in place',
            'owhook: OW_SHADOW=0, original comparisons disabled\n'
            'owhook: cd_find_drive_by_label hooked (original CD walk restored)'
        ).replace(' (shadow-checking the original)', '')
        self.assertEqual(check_hook_log(PROXY, disabled), (3, 0))
        for bad in (log + '\n' + log,
                    log.replace('sample hooked', 'other hooked'),
                    log.replace(' (shadow-checking the original)', ''),
                    log.replace('owhook: sample hooked', ''),
                    log + '\nowhook: sample hooked'):
            with self.subTest(log=bad), self.assertRaises(ValueError):
                check_hook_log(PROXY, bad)

    def test_saved_source_log_does_not_report_current_inventory(self):
        cmd = [sys.executable, "-B", str(ROOT / "tools/phase2_inventory.py")]
        with TemporaryDirectory() as folder:
            log = Path(folder) / "owhook.log"
            saved = Path(folder) / "dinput_proxy.c"
            saved.write_text(PROXY, encoding="utf-8")
            log.write_text(
                "owhook: GOG 1.0 exe recognised, installing hooks\n"
                "owhook: OW_SHADOW=0, original comparisons disabled\n"
                "owhook: cd_find_drive_by_label hooked (original CD walk restored)\n"
                "owhook: angles_to_matrix hooked\n"
                "owhook: sample hooked\n", encoding="utf-8")
            cmd.extend(["--hook-source", str(saved), "--hook-log", str(log)])
            result = subprocess.run(cmd, text=True, capture_output=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("Matched 3 logged installs", result.stdout)
            self.assertNotIn("CSV functions", result.stdout)
            saved.write_text(PROXY.replace('"sample"', '"later"'), encoding="utf-8")
            result = subprocess.run(cmd, text=True, capture_output=True, timeout=10)
            self.assertNotEqual(result.returncode, 0)

    def test_project_inputs_are_recognized(self):
        symbols, hooks, calls = inventory(ROOT)
        self.assertTrue(symbols.keys() & hooks.keys() & calls.keys())
        extra = supplemental_inventory(ROOT)
        self.assertTrue({0x4CCB20, 0x4E1AD8, 0x4F5058, 0x4F7AC8, 0x46E008, 0x4DEF30,
                         0x44A708, 0x44DF2C, 0x4CDFEC, 0x4CE02C, 0x51D870, 0x51D86A,
                         0x471C2C} <= extra.keys())
        self.assertFalse({0x421498, 0x420C44, 0x44425C} & extra.keys())
        self.assertFalse(any("/test_" in site for sites in extra.values() for site in sites))
        self.assertFalse(any("/test_" in site for sites in calls.values() for site in sites))


if __name__ == "__main__":
    unittest.main()
