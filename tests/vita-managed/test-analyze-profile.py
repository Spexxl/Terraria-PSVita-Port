#!/usr/bin/env python3
"""Unit tests for tools/analyze-vita-profile.py."""

from __future__ import annotations

import importlib.util
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_PATH = REPO_ROOT / "tools" / "analyze-vita-profile.py"

_SPEC = importlib.util.spec_from_file_location("analyze_vita_profile", SCRIPT_PATH)
assert _SPEC is not None and _SPEC.loader is not None
profile = importlib.util.module_from_spec(_SPEC)
sys.modules[_SPEC.name] = profile
_SPEC.loader.exec_module(profile)

SUMMARY = (
    "Vita: frames={frames} mean={mean}ms max={max}ms over50ms={over} managed={managed}KiB\n"
)

JIT_MANAGED = (
    SUMMARY.format(frames=300, mean="16.7", max="33.3", over=0, managed=120000)
    + "Vita: asset Images/UI/Acc_5 120.0ms\n"
    + "Vita: asset Images/UI/Acc_5 80.0ms\n"
    + "Vita: asset Images/Item_1 60.5ms\n"
    + SUMMARY.format(frames=300, mean="20.0", max="66.6", over=2, managed=125000)
    + "Vita: drew gameplay frame, 131000 KiB managed\n"
)

JIT_LAUNCHER = (
    "Terraria Vita: native launcher start\n"
    + "MEM frame=300 gc_heap=180000 KB gc_used=131000 KB free_user=42000 KB "
    "free_cdram=15000 KB free_phycont=9000 KB\n"
    + "MEM frame=600 gc_heap=190000 KB gc_used=135000 KB free_user=39000 KB "
    "free_cdram=14000 KB free_phycont=8000 KB\n"
)

MIXED_MANAGED = (
    "Vita: PHASE frame=1 update=8.0ms draw=9.0ms swap=1.0ms gc_gen0=0 gc_gen1=0\r\n"
    "Vita: PHASE frame=2 update=10.0ms draw=12.0ms swap=2.0ms gc_gen0=1 gc_gen1=0\r\n"
    "Vita: PHASE frame=3 update=12.0ms draw=45.0ms swap=3.0ms gc_gen0=2 gc_gen1=1\r\n"
    "Vita: asset Images/Misc/Ripples 200.5ms\n"
    "Vita: drew main menu\n"
)

BATCH_PROFILE_MANAGED = (
    "Vita: profile frames=300 updates=300 draws=300 enddraws=300 "
    "cycle_mean=42.50ms cycle_max=110.25ms update_sum=2100.0ms update_max=18.50ms "
    "draw_mean=25.00ms draw_max=70.00ms enddraw_mean=10.50ms enddraw_max=22.00ms "
    "gap_sum=0.0ms over50=12 gc0=4 gc1=1 gc2=0 managed=165000KiB\n"
)

BATCH_PROFILE_LAUNCHER = (
    JIT_LAUNCHER
    + "SWAP frames=300 mean=9.20ms max=21.50ms blit_calls=600 blit_skipped=0 blit_ms=4.50\n"
)


def write_run(base: Path, name: str, managed: str | None, launcher: str | None) -> Path:
    directory = base / name
    directory.mkdir(parents=True)
    if managed is not None:
        (directory / "managed.log").write_text(managed, encoding="utf-8", newline="")
    if launcher is not None:
        (directory / "launcher.log").write_text(launcher, encoding="utf-8", newline="")
    return directory


class Fixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls._tmp = tempfile.TemporaryDirectory(prefix="vita-profile-tests-")
        cls.base = Path(cls._tmp.name)
        cls.jit = write_run(cls.base, "jit", JIT_MANAGED, JIT_LAUNCHER)
        cls.mixed = write_run(cls.base, "mixed", MIXED_MANAGED, JIT_LAUNCHER)
        cls.batch_profile = write_run(
            cls.base, "batch", BATCH_PROFILE_MANAGED, BATCH_PROFILE_LAUNCHER
        )
        cls.opt = write_run(
            cls.base,
            "opt",
            SUMMARY.format(frames=10, mean="12.0", max="20.0", over=0, managed=90000),
            None,
        )
        cls.empty = cls.base / "empty"
        cls.empty.mkdir()

    @classmethod
    def tearDownClass(cls) -> None:
        cls._tmp.cleanup()

    def run_of(self, path: Path, name: str = "run") -> profile.ProfileRun:
        return profile.load_run(f"{name}={path}")


class SummaryTests(Fixture):
    def test_runs_are_loaded_from_both_logs(self) -> None:
        run = self.run_of(self.jit)
        self.assertEqual([p.name for p in run.sources], ["managed.log", "launcher.log"])

    def test_weighted_summary_aggregation(self) -> None:
        run = self.run_of(self.jit)
        self.assertEqual(run.timing_source, "summary")
        self.assertEqual(run.frame_count, 600)
        self.assertAlmostEqual(run.mean_ms, (16.7 * 300 + 20.0 * 300) / 600)
        self.assertAlmostEqual(run.max_ms, 66.6)
        self.assertEqual(run.over50, 2)

    def test_gameplay_marker_and_managed_sample(self) -> None:
        run = self.run_of(self.jit)
        self.assertIn("first gameplay frame, 131000 KiB managed", run.markers)
        self.assertEqual(run.peak_used_kb, 135000)

    def test_partial_summary_is_still_used(self) -> None:
        run = self.run_of(self.opt)
        self.assertEqual((run.frame_count, run.over50), (10, 0))
        self.assertAlmostEqual(run.mean_ms, 12.0)


class BatchProfileTests(Fixture):
    def test_batch_profile_and_swap_are_parsed(self) -> None:
        run = self.run_of(self.batch_profile, "Batch")
        self.assertEqual(run.timing_source, "profile")
        self.assertEqual(run.frame_count, 300)
        self.assertAlmostEqual(run.mean_ms, 42.5)
        self.assertAlmostEqual(run.max_ms, 110.25)
        self.assertEqual(run.over50, 12)
        self.assertAlmostEqual(run.swap_mean_ms(), 9.2)
        markdown = profile.render_markdown([run])
        self.assertIn("Batch phase breakdown", markdown)
        self.assertIn("600 (4.5ms)", markdown)
        self.assertIn("4/1/0", markdown)


class PhaseTests(Fixture):
    def test_phase_lines_are_parsed_with_crlf_and_prefix(self) -> None:
        run = self.run_of(self.mixed)
        self.assertEqual(run.timing_source, "phase")
        self.assertEqual(run.frame_count, 3)
        self.assertEqual([sample.frame for sample in run.phases], [1, 2, 3])

    def test_phase_timing_is_update_plus_draw_plus_swap(self) -> None:
        run = self.run_of(self.mixed)
        self.assertAlmostEqual(run.mean_ms, (18 + 24 + 60) / 3)
        self.assertAlmostEqual(run.max_ms, 60.0)
        self.assertEqual(run.over50, 1)

    def test_phase_breakdown_and_gc_totals(self) -> None:
        run = self.run_of(self.mixed)
        self.assertEqual(run.phase_means(), (10.0, 22.0, 2.0))
        self.assertEqual(run.gc_collections(), (3, 1))

    def test_phase_takes_precedence_over_summary(self) -> None:
        directory = self.base / "both"
        directory.mkdir()
        (directory / "managed.log").write_text(
            SUMMARY.format(frames=300, mean="30.0", max="90.0", over=5, managed=100000)
            + MIXED_MANAGED,
            encoding="utf-8",
        )
        run = self.run_of(directory)
        self.assertEqual(run.timing_source, "phase")
        self.assertEqual(run.frame_count, 3)
        self.assertEqual(run.over50, 1)

    def test_phase_mean_boundary_is_strictly_greater_than_50(self) -> None:
        directory = self.base / "boundary"
        directory.mkdir()
        (directory / "managed.log").write_text(
            "Vita: PHASE frame=1 update=20.0ms draw=20.0ms swap=10.0ms gc_gen0=0 gc_gen1=0\n",
            encoding="utf-8",
        )
        run = self.run_of(directory)
        self.assertAlmostEqual(run.max_ms, 50.0)
        self.assertEqual(run.over50, 0)


class MemoryTests(Fixture):
    def test_peaks_and_minimum_free_memory(self) -> None:
        run = self.run_of(self.jit)
        self.assertEqual(run.peak_heap_kb, 190000)
        self.assertEqual(run.min_free_user_kb, 39000)
        self.assertEqual(run.min_free_cdram_kb, 14000)

    def test_fatal_memory_line_without_frame(self) -> None:
        directory = self.base / "fatal"
        directory.mkdir()
        (directory / "launcher.log").write_text(
            "MEM: gc_heap=200000 KB gc_used=150000 KB free_user=1000 KB free_cdram=500 KB\n",
            encoding="utf-8",
        )
        run = self.run_of(directory)
        self.assertEqual(run.memory[0].frame, None)
        self.assertEqual(run.peak_heap_kb, 200000)
        self.assertEqual(run.min_free_cdram_kb, 500)
        self.assertEqual(run.timing_source, "none")

    def test_run_without_launcher_has_no_memory_columns(self) -> None:
        run = self.run_of(self.opt)
        self.assertIsNone(run.peak_heap_kb)
        self.assertIsNone(run.min_free_user_kb)


class AssetAndAlertTests(Fixture):
    def test_assets_aggregate_by_name(self) -> None:
        run = self.run_of(self.jit)
        acc = run.assets["Images/UI/Acc_5"]
        self.assertEqual(acc.count, 2)
        self.assertAlmostEqual(acc.total_ms, 200.0)
        self.assertAlmostEqual(acc.max_ms, 120.0)
        self.assertAlmostEqual(acc.mean_ms, 100.0)

    def test_top_assets_ordered_by_total_then_max(self) -> None:
        run = self.run_of(self.jit)
        names = [asset.name for asset in run.slow_assets(2)]
        self.assertEqual(names, ["Images/UI/Acc_5", "Images/Item_1"])
        self.assertEqual(len(run.slow_assets(0)), 0)

    def test_alerts_are_collected(self) -> None:
        directory = self.base / "alert"
        directory.mkdir()
        (directory / "managed.log").write_text(
            "ALLOC FAILED chunk type=1 size=4096 err=80000002 user=1 cdram=2 phycont=3\n"
            "UNHANDLED: System.OutOfMemoryException\n"
            "Vita: drew main menu\n",
            encoding="utf-8",
        )
        run = self.run_of(directory)
        self.assertEqual(len(run.alerts), 2)
        self.assertIn("Vita: drew main menu", run.markers)

    def test_unknown_and_blank_lines_are_ignored(self) -> None:
        directory = self.base / "noise"
        directory.mkdir()
        (directory / "managed.log").write_text(
            "\n   \nSDL window 960x544 flags=20\nBackbuffer 960x544, drawable 960x544, samples 0\n",
            encoding="utf-8",
        )
        run = self.run_of(directory)
        self.assertEqual(run.lines, 2)
        self.assertEqual(run.timing_source, "none")
        self.assertEqual(run.assets, {})


class RenderingTests(Fixture):
    def test_markdown_table_contains_one_row_per_run_in_order(self) -> None:
        runs = [self.run_of(self.jit, "JIT"), self.run_of(self.mixed, "Mixed-AOT")]
        markdown = profile.render_markdown(runs, top=1)
        self.assertIn("| Run | Frames | Mean (ms) |", markdown)
        comparison = markdown.split("###", 1)[0]
        body = [line for line in comparison.splitlines() if line.startswith("| JIT ") or line.startswith("| Mixed-AOT ")]
        self.assertEqual(len(body), 2)
        self.assertTrue(body[0].startswith("| JIT |"))
        self.assertIn("600", body[0])
        self.assertIn("18.4", body[0])
        self.assertIn("Phase breakdown", markdown)
        self.assertIn("`Images/Misc/Ripples`", markdown)

    def test_missing_values_render_as_em_dash(self) -> None:
        run = self.run_of(self.opt, "Optimized")
        markdown = profile.render_markdown([run])
        row = next(line for line in markdown.splitlines() if line.startswith("| Optimized |"))
        self.assertIn("—", row)

    def test_assets_section_handles_no_assets(self) -> None:
        markdown = profile.render_markdown([self.run_of(self.opt)])
        self.assertIn("| _none_ |", markdown)


class CommandLineTests(Fixture):
    def run_cli(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(SCRIPT_PATH), *args],
            capture_output=True,
            text=True,
            timeout=60,
        )

    def test_end_to_end_markdown_file(self) -> None:
        output = self.base / "out" / "report.md"
        result = self.run_cli(
            f"JIT={self.jit}",
            f"Mixed-AOT={self.mixed}",
            "--top", "1",
            "--title", "Port matrix",
            "--output", str(output),
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        text = output.read_text(encoding="utf-8")
        self.assertIn("## Port matrix", text)
        self.assertIn("| JIT | 600 |", text)
        self.assertIn("| Mixed-AOT | 3 |", text)
        self.assertIn("Images/UI/Acc_5", text)
        self.assertNotIn("Images/Item_1", text)

    def test_bare_path_uses_directory_name(self) -> None:
        result = self.run_cli(str(self.jit))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("| jit |", result.stdout)

    def test_missing_path_is_usage_error(self) -> None:
        result = self.run_cli(f"missing={self.base / 'nope'}")
        self.assertEqual(result.returncode, 2)
        self.assertIn("No log file", result.stderr)

    def test_empty_directory_is_usage_error(self) -> None:
        result = self.run_cli(str(self.empty))
        self.assertEqual(result.returncode, 2)
        self.assertIn("neither managed.log nor launcher.log", result.stderr)

    def test_duplicate_run_names_rejected(self) -> None:
        result = self.run_cli(f"JIT={self.jit}", f"JIT={self.mixed}")
        self.assertEqual(result.returncode, 2)
        self.assertIn("duplicate run name", result.stderr)

    def test_run_without_frame_data_exits_one_with_warning(self) -> None:
        no_frames = write_run(self.base, "noframes", "Vita: drew main menu\n", None)
        result = self.run_cli(str(no_frames))
        self.assertEqual(result.returncode, 1)
        self.assertIn("no frame summary or PHASE lines", result.stderr)

    def test_negative_top_is_usage_error(self) -> None:
        result = self.run_cli(str(self.jit), "--top", "-1")
        self.assertEqual(result.returncode, 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
