#!/usr/bin/env python3
"""Compare Terraria PS Vita frame and memory profiles from managed/launcher logs.

Reads the logs written by the Vita port:

* ``managed.log`` (``Console`` output, tee'd by ``VitaLaunch.InitializeLogging``):
  ``Vita: frames=... mean=...ms max=...ms over50ms=... managed=...KiB``,
  ``Vita: profile frames=... updates=... draws=... enddraws=... cycle_mean=...ms ...``,
  ``Vita: asset <name> <n>ms`` (VitaAssetTiming), and optional per-frame
  ``Vita: PHASE frame=... update=...ms draw=...ms swap=...ms gc_gen0=... gc_gen1=...``.
* ``launcher.log`` (native launcher): ``MEM frame=... gc_heap=... KB gc_used=...
  KB free_user=... KB free_cdram=... KB free_phycont=... KB``,
  ``SWAP frames=... mean=...ms max=...ms blit_calls=... blit_skipped=... blit_ms=...``,
  and the fatal ``MEM: gc_heap=...`` variant.

A run is a directory holding ``managed.log``/``launcher.log`` or a single log
file. The tool prints one Markdown table comparing every run, plus per-run
phase breakdown, memory high/low water marks and the slowest assets.

Exit status: 0 when at least one run had parsable frame data, 1 otherwise.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable, Sequence

# --- log grammars -----------------------------------------------------------
SUMMARY_RE = re.compile(
    r"Vita: frames=(?P<frames>\d+) mean=(?P<mean>[0-9.]+)ms "
    r"max=(?P<max>[0-9.]+)ms over50ms=(?P<over>\d+) managed=(?P<managed>\d+)KiB"
)
PROFILE_RE = re.compile(
    r"Vita: profile frames=(?P<frames>\d+) updates=(?P<updates>\d+) "
    r"draws=(?P<draws>\d+) enddraws=(?P<enddraws>\d+) "
    r"cycle_mean=(?P<cycle_mean>[0-9.]+)ms cycle_max=(?P<cycle_max>[0-9.]+)ms "
    r"update_sum=(?P<update_sum>[0-9.]+)ms update_max=(?P<update_max>[0-9.]+)ms "
    r"draw_mean=(?P<draw_mean>[0-9.]+)ms draw_max=(?P<draw_max>[0-9.]+)ms "
    r"enddraw_mean=(?P<enddraw_mean>[0-9.]+)ms enddraw_max=(?P<enddraw_max>[0-9.]+)ms "
    r"gap_sum=(?P<gap_sum>[0-9.]+)ms over50=(?P<over>\d+) "
    r"(?:over2s=(?P<over2s>\d+) )?"
    r"gc0=(?P<gc0>\d+) gc1=(?P<gc1>\d+) gc2=(?P<gc2>\d+) managed=(?P<managed>\d+)KiB"
)
PHASE_RE = re.compile(
    r"(?:Vita: )?PHASE frame=(?P<frame>\d+) update=(?P<update>[0-9.]+)ms "
    r"draw=(?P<draw>[0-9.]+)ms swap=(?P<swap>[0-9.]+)ms "
    r"gc_gen0=(?P<gen0>\d+) gc_gen1=(?P<gen1>\d+)"
)
SWAP_RE = re.compile(
    r"\bSWAP frames=(?P<frames>\d+) mean=(?P<mean>[0-9.]+)ms max=(?P<max>[0-9.]+)ms"
    r"(?: blit_calls=(?P<blit_calls>\d+) blit_skipped=(?P<blit_skipped>\d+) blit_ms=(?P<blit_ms>[0-9.]+))?"
)
MEM_RE = re.compile(
    r"\bMEM:? frame=(?P<frame>\d+) gc_heap=(?P<heap>-?\d+) KB "
    r"gc_used=(?P<used>-?\d+) KB free_user=(?P<user>\d+) KB "
    r"free_cdram=(?P<cdram>\d+) KB free_phycont=(?P<phy>\d+) KB"
)
FATAL_MEM_RE = re.compile(
    r"\bMEM: gc_heap=(?P<heap>-?\d+) KB gc_used=(?P<used>-?\d+) KB "
    r"free_user=(?P<user>\d+) KB free_cdram=(?P<cdram>\d+) KB"
)
ASSET_RE = re.compile(r"Vita: asset (?P<name>.+?) (?P<ms>[0-9.]+)ms$")
GAMEPLAY_RE = re.compile(r"Vita: drew gameplay frame, (?P<kb>\d+) KiB managed")

ALERT_MARKERS = ("ALLOC FAILED", "UNHANDLED", "Error:", "ERROR:", "boot-error")
SLOW_FRAME_MS = 50.0
LOG_NAMES = ("managed.log", "launcher.log")


@dataclass(slots=True)
class FrameBatch:
    """One aggregated ``Vita: frames=...`` line."""

    count: int
    mean_ms: float
    max_ms: float
    over50: int


@dataclass(slots=True)
class ProfileBatch:
    """One aggregated 300-frame ``Vita: profile ...`` line."""

    frames: int
    updates: int
    draws: int
    enddraws: int
    cycle_mean_ms: float
    cycle_max_ms: float
    update_sum_ms: float
    update_max_ms: float
    draw_mean_ms: float
    draw_max_ms: float
    enddraw_mean_ms: float
    enddraw_max_ms: float
    gap_sum_ms: float
    over50: int
    over2s: int
    gc0: int
    gc1: int
    gc2: int


@dataclass(slots=True)
class SwapBatch:
    frames: int
    mean_ms: float
    max_ms: float
    blit_calls: int | None = None
    blit_skipped: int | None = None
    blit_ms: float | None = None


@dataclass(slots=True)
class PhaseSample:
    frame: int
    update_ms: float
    draw_ms: float
    swap_ms: float
    gc_gen0: int
    gc_gen1: int

    @property
    def frame_ms(self) -> float:
        return self.update_ms + self.draw_ms + self.swap_ms


@dataclass(slots=True)
class MemSample:
    frame: int | None
    gc_heap_kb: int
    gc_used_kb: int
    free_user_kb: int
    free_cdram_kb: int
    free_phycont_kb: int | None


@dataclass(slots=True)
class AssetLoad:
    name: str
    count: int = 0
    total_ms: float = 0.0
    max_ms: float = 0.0

    def add(self, milliseconds: float) -> None:
        self.count += 1
        self.total_ms += milliseconds
        self.max_ms = max(self.max_ms, milliseconds)

    @property
    def mean_ms(self) -> float:
        return self.total_ms / self.count if self.count else 0.0


@dataclass(slots=True)
class ProfileRun:
    name: str
    sources: list[Path] = field(default_factory=list)
    batches: list[FrameBatch] = field(default_factory=list)
    profile_batches: list[ProfileBatch] = field(default_factory=list)
    swap_batches: list[SwapBatch] = field(default_factory=list)
    phases: list[PhaseSample] = field(default_factory=list)
    memory: list[MemSample] = field(default_factory=list)
    managed_kb: list[int] = field(default_factory=list)
    assets: dict[str, AssetLoad] = field(default_factory=dict)
    alerts: list[str] = field(default_factory=list)
    markers: list[str] = field(default_factory=list)
    lines: int = 0

    @property
    def timing_source(self) -> str:
        if self.phases:
            return "phase"
        if self.profile_batches:
            return "profile"
        if self.batches:
            return "summary"
        return "none"

    @property
    def frame_count(self) -> int:
        if self.phases:
            return len(self.phases)
        if self.profile_batches:
            return sum(batch.frames for batch in self.profile_batches)
        return sum(batch.count for batch in self.batches)

    @property
    def mean_ms(self) -> float | None:
        if self.phases:
            return sum(sample.frame_ms for sample in self.phases) / len(self.phases)
        if self.profile_batches:
            count = self.frame_count
            return sum(b.cycle_mean_ms * b.frames for b in self.profile_batches) / count
        count = self.frame_count
        if not count:
            return None
        total = sum(batch.mean_ms * batch.count for batch in self.batches)
        return total / count

    @property
    def max_ms(self) -> float | None:
        if self.phases:
            return max(sample.frame_ms for sample in self.phases)
        if self.profile_batches:
            return max(batch.cycle_max_ms for batch in self.profile_batches)
        if not self.batches:
            return None
        return max(batch.max_ms for batch in self.batches)

    @property
    def over50(self) -> int:
        if self.phases:
            return sum(1 for sample in self.phases if sample.frame_ms > SLOW_FRAME_MS)
        if self.profile_batches:
            return sum(batch.over50 for batch in self.profile_batches)
        return sum(batch.over50 for batch in self.batches)

    @property
    def peak_heap_kb(self) -> int | None:
        return max((sample.gc_heap_kb for sample in self.memory), default=None)

    @property
    def peak_used_kb(self) -> int | None:
        used = [sample.gc_used_kb for sample in self.memory]
        used.extend(self.managed_kb)
        return max(used) if used else None

    @property
    def min_free_user_kb(self) -> int | None:
        return min((sample.free_user_kb for sample in self.memory), default=None)

    @property
    def min_free_cdram_kb(self) -> int | None:
        return min((sample.free_cdram_kb for sample in self.memory), default=None)

    def slow_assets(self, limit: int) -> list[AssetLoad]:
        ranked = sorted(
            self.assets.values(),
            key=lambda asset: (-asset.total_ms, -asset.max_ms, asset.name),
        )
        return ranked[:limit]

    def phase_means(self) -> tuple[float, float, float] | None:
        if not self.phases:
            return None
        count = len(self.phases)
        return (
            sum(sample.update_ms for sample in self.phases) / count,
            sum(sample.draw_ms for sample in self.phases) / count,
            sum(sample.swap_ms for sample in self.phases) / count,
        )

    def gc_collections(self) -> tuple[int, int] | None:
        if not self.phases:
            return None
        return (
            sum(sample.gc_gen0 for sample in self.phases),
            sum(sample.gc_gen1 for sample in self.phases),
        )

    def swap_mean_ms(self) -> float | None:
        if not self.swap_batches:
            return None
        total = sum(batch.frames for batch in self.swap_batches)
        if not total:
            return None
        return sum(batch.mean_ms * batch.frames for batch in self.swap_batches) / total


def parse_line(run: ProfileRun, line: str) -> None:
    """Fold one log line into ``run``. Unknown lines are ignored."""
    text = line.rstrip("\r\n")
    if not text.strip():
        return
    run.lines += 1

    match = PROFILE_RE.search(text)
    if match:
        run.profile_batches.append(
            ProfileBatch(
                frames=int(match["frames"]),
                updates=int(match["updates"]),
                draws=int(match["draws"]),
                enddraws=int(match["enddraws"]),
                cycle_mean_ms=float(match["cycle_mean"]),
                cycle_max_ms=float(match["cycle_max"]),
                update_sum_ms=float(match["update_sum"]),
                update_max_ms=float(match["update_max"]),
                draw_mean_ms=float(match["draw_mean"]),
                draw_max_ms=float(match["draw_max"]),
                enddraw_mean_ms=float(match["enddraw_mean"]),
                enddraw_max_ms=float(match["enddraw_max"]),
                gap_sum_ms=float(match["gap_sum"]),
                over50=int(match["over"]),
                over2s=int(match["over2s"] or 0),
                gc0=int(match["gc0"]),
                gc1=int(match["gc1"]),
                gc2=int(match["gc2"]),
            )
        )
        run.managed_kb.append(int(match["managed"]))
        return

    match = SUMMARY_RE.search(text)
    if match:
        run.batches.append(
            FrameBatch(
                count=int(match["frames"]),
                mean_ms=float(match["mean"]),
                max_ms=float(match["max"]),
                over50=int(match["over"]),
            )
        )
        run.managed_kb.append(int(match["managed"]))
        return

    match = PHASE_RE.search(text)
    if match:
        run.phases.append(
            PhaseSample(
                frame=int(match["frame"]),
                update_ms=float(match["update"]),
                draw_ms=float(match["draw"]),
                swap_ms=float(match["swap"]),
                gc_gen0=int(match["gen0"]),
                gc_gen1=int(match["gen1"]),
            )
        )
        return

    match = SWAP_RE.search(text)
    if match:
        run.swap_batches.append(
            SwapBatch(
                frames=int(match["frames"]),
                mean_ms=float(match["mean"]),
                max_ms=float(match["max"]),
                blit_calls=int(match["blit_calls"]) if match["blit_calls"] is not None else None,
                blit_skipped=int(match["blit_skipped"]) if match["blit_skipped"] is not None else None,
                blit_ms=float(match["blit_ms"]) if match["blit_ms"] is not None else None,
            )
        )
        return

    match = MEM_RE.search(text)
    if match:
        run.memory.append(
            MemSample(
                frame=int(match["frame"]),
                gc_heap_kb=int(match["heap"]),
                gc_used_kb=int(match["used"]),
                free_user_kb=int(match["user"]),
                free_cdram_kb=int(match["cdram"]),
                free_phycont_kb=int(match["phy"]),
            )
        )
        return

    match = FATAL_MEM_RE.search(text)
    if match:
        run.memory.append(
            MemSample(
                frame=None,
                gc_heap_kb=int(match["heap"]),
                gc_used_kb=int(match["used"]),
                free_user_kb=int(match["user"]),
                free_cdram_kb=int(match["cdram"]),
                free_phycont_kb=None,
            )
        )
        return

    match = ASSET_RE.search(text)
    if match:
        name = match["name"].strip()
        run.assets.setdefault(name, AssetLoad(name)).add(float(match["ms"]))
        return

    match = GAMEPLAY_RE.search(text)
    if match:
        kb = int(match["kb"])
        run.managed_kb.append(kb)
        run.markers.append(f"first gameplay frame, {kb} KiB managed")
        return

    if any(marker in text for marker in ALERT_MARKERS):
        if len(run.alerts) < 20:
            run.alerts.append(text.strip())
        return

    for marker in (
        "Terraria Vita: native launcher start",
        "Vita: initialize game state",
        "Vita: world recipes ready",
        "Vita: drew main menu",
        "Terraria Vita: managed code returned",
    ):
        if marker in text:
            if marker not in run.markers:
                run.markers.append(marker)
            break


def log_files(path: Path) -> list[Path]:
    if path.is_dir():
        return [path / name for name in LOG_NAMES if (path / name).is_file()]
    if path.is_file():
        return [path]
    raise FileNotFoundError(f"No log file or directory at {path}")


def load_run(spec: str) -> ProfileRun:
    """Load ``name=path`` (or a bare path, using its stem as name)."""
    if "=" in spec:
        name, _, raw = spec.partition("=")
        name = name.strip()
        path = Path(raw.strip())
    else:
        path = Path(spec)
        name = path.name if path.is_dir() else path.stem
    if not name:
        raise ValueError(f"Empty run name in {spec!r}")
    run = ProfileRun(name=name)
    files = log_files(path)
    if not files:
        raise FileNotFoundError(f"{path} has neither managed.log nor launcher.log")
    run.sources = files
    for file in files:
        with file.open("r", encoding="utf-8", errors="replace") as handle:
            for line in handle:
                parse_line(run, line)
    return run


def cell(value: object, suffix: str = "") -> str:
    if value is None:
        return "—"
    if isinstance(value, float):
        return f"{value:.1f}{suffix}"
    if isinstance(value, int):
        return f"{value:,}{suffix}"
    return str(value)


def render_markdown(runs: Sequence[ProfileRun], top: int = 5, title: str | None = None) -> str:
    heading = title or "Terraria PS Vita profile comparison"
    out: list[str] = [f"## {heading}", ""]
    out.append(
        "_Mean/max are per frame; the slow-asset threshold is the >50 ms timer "
        "in `VitaAssetTiming`._"
    )
    out.append("")

    out.append("| Run | Frames | Mean (ms) | Max (ms) | >50 ms | Peak heap (KiB) | Peak used (KiB) | Min free_user (KiB) | Min free_cdram (KiB) | Timing source |")
    out.append("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :--- |")
    for run in runs:
        out.append(
            "| {name} | {frames} | {mean} | {max} | {over} | {heap} | {used} | {user} | {cdram} | {source} |".format(
                name=run.name,
                frames=cell(run.frame_count) if run.frame_count else "—",
                mean=cell(run.mean_ms),
                max=cell(run.max_ms),
                over=cell(run.over50) if run.frame_count else "—",
                heap=cell(run.peak_heap_kb),
                used=cell(run.peak_used_kb),
                user=cell(run.min_free_user_kb),
                cdram=cell(run.min_free_cdram_kb),
                source=run.timing_source,
            )
        )
    out.append("")

    phase_runs = [run for run in runs if run.phases]
    if phase_runs:
        out.append("### Phase breakdown")
        out.append("")
        out.append("| Run | Frames | Update mean (ms) | Draw mean (ms) | Swap mean (ms) | GC gen0 | GC gen1 |")
        out.append("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
        for run in phase_runs:
            means = run.phase_means()
            collections = run.gc_collections()
            out.append(
                "| {name} | {frames} | {update} | {draw} | {swap} | {gen0} | {gen1} |".format(
                    name=run.name,
                    frames=cell(len(run.phases)),
                    update=cell(means[0]),
                    draw=cell(means[1]),
                    swap=cell(means[2]),
                    gen0=cell(collections[0]),
                    gen1=cell(collections[1]),
                )
            )
        out.append("")

    profile_runs = [run for run in runs if run.profile_batches]
    if profile_runs:
        out.append("### Batch phase breakdown (`Vita: profile` + `SWAP`)")
        out.append("")
        out.append("| Run | Frames | Update mean (ms) | Draw mean (ms) | EndDraw mean (ms) | Swap mean (ms) | Gap mean (ms) | >2 s stalls | GC (0/1/2) | Blit calls (ms) |")
        out.append("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |")
        for run in profile_runs:
            batches = run.profile_batches
            frames = sum(b.frames for b in batches)
            draws = sum(b.draws for b in batches) or 1
            enddraws = sum(b.enddraws for b in batches) or 1
            upd_mean = sum(b.update_sum_ms for b in batches) / frames
            draw_mean = sum(b.draw_mean_ms * b.draws for b in batches) / draws
            enddraw_mean = sum(b.enddraw_mean_ms * b.enddraws for b in batches) / enddraws
            gap_mean = sum(b.gap_sum_ms for b in batches) / frames
            gc_str = f"{sum(b.gc0 for b in batches)}/{sum(b.gc1 for b in batches)}/{sum(b.gc2 for b in batches)}"
            swap_mean = run.swap_mean_ms()
            blit_calls = [s.blit_calls for s in run.swap_batches if s.blit_calls is not None]
            blit_ms = [s.blit_ms for s in run.swap_batches if s.blit_ms is not None]
            blit_str = (
                f"{sum(blit_calls):,} ({sum(blit_ms):.1f}ms)"
                if blit_calls and blit_ms
                else "—"
            )
            out.append(
                f"| {run.name} | {frames:,} | {upd_mean:.1f} | {draw_mean:.1f} | {enddraw_mean:.1f} | "
                f"{cell(swap_mean)} | {gap_mean:.1f} | {sum(b.over2s for b in batches):,} | {gc_str} | {blit_str} |"
            )
        out.append("")

    out.append(f"### Slowest assets (top {top} per run)")
    out.append("")
    out.append("| Run | Asset | Loads | Total (ms) | Mean (ms) | Max (ms) |")
    out.append("| --- | --- | ---: | ---: | ---: | ---: |")
    any_assets = False
    for run in runs:
        for asset in run.slow_assets(top):
            any_assets = True
            out.append(
                f"| {run.name} | `{asset.name}` | {asset.count} | {asset.total_ms:.1f} | "
                f"{asset.mean_ms:.1f} | {asset.max_ms:.1f} |"
            )
    if not any_assets:
        out.append("| _none_ | — | — | — | — | — |")
    out.append("")

    flagged = [run for run in runs if run.alerts]
    if flagged:
        out.append("### Alerts")
        out.append("")
        for run in flagged:
            out.append(f"- **{run.name}**: {len(run.alerts)} line(s), e.g. `{run.alerts[0]}`")
        out.append("")

    out.append("### Sources")
    out.append("")
    for run in runs:
        files = ", ".join(f"`{path}`" for path in run.sources) or "—"
        out.append(f"- **{run.name}**: {run.lines} lines from {files}")
    out.append("")
    return "\n".join(out)


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Compare Terraria PS Vita managed.log/launcher.log frame profiles.",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    parser.add_argument("runs", nargs="+", metavar="RUN", help="NAME=DIR|FILE (or a bare path)")
    parser.add_argument("--top", type=int, default=5, help="slow assets per run")
    parser.add_argument("--title", default=None, help="Markdown heading")
    parser.add_argument("--output", type=Path, default=None, help="write Markdown here instead of stdout")
    args = parser.parse_args(list(argv) if argv is not None else None)

    if args.top < 0:
        parser.error("--top must be >= 0")
    try:
        runs = [load_run(spec) for spec in args.runs]
    except (FileNotFoundError, ValueError) as error:
        parser.error(str(error))

    names = [run.name for run in runs]
    duplicates = {name for name in names if names.count(name) > 1}
    if duplicates:
        parser.error("duplicate run name(s): " + ", ".join(sorted(duplicates)))

    markdown = render_markdown(runs, top=args.top, title=args.title)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(markdown + "\n", encoding="utf-8")
    else:
        print(markdown)

    for run in runs:
        if run.timing_source == "none":
            print(
                f"warning: {run.name}: no frame summary or PHASE lines parsed from "
                + ", ".join(str(path) for path in run.sources),
                file=sys.stderr,
            )
    return 0 if any(run.timing_source != "none" for run in runs) else 1


if __name__ == "__main__":
    raise SystemExit(main())
