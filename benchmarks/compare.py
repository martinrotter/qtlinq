"""Run Release builds of the QtLinq comparison and summarize the paired samples."""

import argparse
import csv
import hashlib
import math
import os
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path
from statistics import median


LIBRARIES = ("Eager QtLinq", "Lazy QtLinq", "cdervis/linq", "qb-linq", "boolinq")
SEEDS = (56123, 91874, 27427)
BLOCKS = 30
LABELS = {
    "where-int-128": "Filter 128 ints",
    "where-int-32768": "Filter 32,768 ints",
    "select-double-32768": "Project 32,768 doubles",
    "sum-double-32768": "Sum 32,768 doubles",
    "where-row-32768": "Filter 32,768 trivial records",
    "where-article-4096": "Filter 4,096 owning records",
    "where-select-take-int-32768": "Filter → project → take 16, ints",
    "where-select-take-row-32768": "Filter → project → take 16, trivial records",
    "where-select-take-article-32768": "Filter → project → take 16, owning records",
    "where-select-take-row-bounded-sink-32768": "Filter → project → take 16, trivial records, bounded sink",
    "any-row-first": "Any, first trivial record matches",
    "any-row-last": "Any, last trivial record matches",
    "any-article-miss-4096": "Any, 4,096 owning records, miss",
    "flatten-int-512-groups": "Flatten 512 groups of ints",
    "flatten-article-512-groups": "Flatten 512 groups of owning records",
    "order-by-row-32768": "Sort 32,768 trivial records",
    "order-by-article-4096": "Sort 4,096 owning records",
    "distinct-int-32768": "Distinct 32,768 ints",
    "distinct-by-article-4096": "Distinct by key, 4,096 owning records",
    "group-by-row-4096": "Group 4,096 trivial records",
    "group-by-article-4096": "Group 4,096 owning records",
    "where-take-select-int-32768": "`whereTake()` → project, 32,768 ints",
    "where-take-select-row-32768": "`whereTake()` → project, 32,768 trivial records",
    "where-take-select-article-32768": "`whereTake()` → project, 32,768 owning records",
    "any-row-first-direct": "Direct `any()`, first trivial record matches",
    "flatten-int-512-groups-direct": "Direct `flatten()`, 512 groups of ints",
    "flatten-article-512-groups-direct": "Direct `flatten()`, 512 groups of owning records",
    "chain-bounded-int": "Filter → project → filter → skip 8 → take 16, ints",
    "chain-bounded-article": "Filter → project → filter → skip 8 → take 16, owning records",
    "chain-full-int": "Filter → project → filter, all ints",
    "chain-full-article": "Filter → project → filter, all owning records",
    "chain-sum-int": "Filter → project → filter → sum, ints",
    "chain-sort-row": "Filter → sort → take 64 → project, trivial records",
    "chain-sort-article": "Filter → sort → take 64 → project, owning records",
    "chain-flatten-int": "Flatten → filter → take 16, ints",
    "chain-flatten-article": "Flatten → filter → take 16, owning records",
    "qt-all-int": "All, no early stop, 32,768 ints",
    "qt-count-value-int": "Count occurrences of one value, 32,768 ints",
    "qt-count-projected-article": "Filter → project → filter → count, 4,096 owning records",
    "qt-index-article": "Find index of an owning record midway through 4,096",
    "qt-first-article": "First match, owning record at index 64",
    "qt-first-or-default-article": "First-or-default, no match in 4,096 owning records",
    "qt-min-int": "Minimum of 32,768 ints",
    "qt-max-key-article": "Maximum projected title, 4,096 owning records",
    "qt-min-by-article": "Owning record with the minimum key, 4,096 records",
    "qt-max-by-article": "Owning record with the maximum key, 4,096 records",
    "qt-aggregate-int": "Filter → aggregate, 32,768 ints",
    "qt-for-each-article": "For each, 4,096 owning records",
    "qt-reverse-article": "Reverse 4,096 owning records",
    "qt-take-int": "Take 1,024 of 32,768 ints",
    "qt-skip-int": "Skip 1,024 of 32,768 ints",
    "qt-take-article": "Take 1,024 of 4,096 owning records",
    "qt-skip-article": "Skip 1,024 of 4,096 owning records",
    "qt-of-type-article": "Filter by derived type, 4,097 pointers",
}


def libraries_for(case):
    return LIBRARIES[:2] if case.startswith("qt-") else LIBRARIES


def run(executable, qt_bin, argument):
    environment = os.environ.copy()
    if qt_bin:
        environment["PATH"] = str(qt_bin.resolve()) + os.pathsep + environment.get("PATH", "")
    process = subprocess.run([str(executable.resolve()), str(argument)], env=environment, capture_output=True)
    if process.returncode:
        sys.stderr.buffer.write(process.stderr)
        process.check_returncode()
    return process.stdout, process.stderr.decode(encoding="utf-8", errors="replace")


def read_samples(directory, major):
    data = defaultdict(dict)
    for seed in SEEDS:
        positions = defaultdict(Counter)
        with (directory / f"qt{major}-{seed}.csv").open(encoding="utf-8", newline="") as source:
            for record in csv.DictReader(source):
                case = record["case"]
                index = int(record["block"])
                library = record["library"]
                block = data[case].setdefault((seed, index), {})
                time = float(record["ns"])
                if not 0 <= index < BLOCKS or library in block or not math.isfinite(time) or time <= 0:
                    raise ValueError(f"Invalid timing row for Qt {major}, {case}, seed {seed}, block {index}")
                positions[case][library, len(block)] += 1
                block[library] = time
        for case in LABELS:
            libraries = libraries_for(case)
            if any(positions[case][library, position] != BLOCKS // len(libraries)
                   for library in libraries for position in range(len(libraries))):
                raise ValueError(f"Missing or unbalanced timing blocks for Qt {major}, {case}, seed {seed}")
    if data.keys() != LABELS.keys():
        raise ValueError(f"Workload mismatch for Qt {major}: {data.keys() ^ LABELS.keys()}")
    for case, blocks in data.items():
        libraries = libraries_for(case)
        if len(blocks) != BLOCKS * len(SEEDS) or not all(b.keys() == set(libraries) for b in blocks.values()):
            raise ValueError(f"Incomplete timing data for Qt {major}, {case}")
    return data


def duration(ns):
    if ns >= 1_000_000:
        return f"{ns / 1_000_000:.2f} ms"
    if ns >= 1_000:
        return f"{ns / 1_000:.2f} µs"
    return f"{ns:.2f} ns"


def table(directory, major, metadata, data):
    fields = ("case", "library", "samples", "median_ns", "eager_over_library", "ratios_by_seed")
    headings = ["| Workload | " + " | ".join(LIBRARIES) + " | Eager ÷ lazy |", "|---|" + "---:|" * 6]
    lines = [f"## {metadata.split(', seed')[0]}", "", *headings]
    with (directory / f"summary-qt{major}.csv").open("w", encoding="utf-8", newline="") as destination:
        output = csv.DictWriter(destination, fieldnames=fields)
        output.writeheader()
        for case, caption in LABELS.items():
            libraries = libraries_for(case)
            if case == "chain-bounded-int":
                lines.extend(["", "### Multi-stage chains", "", *headings])
            if case == "qt-all-int":
                lines.extend(["", "### Additional QtLinq operations", "",
                              "| Workload | " + " | ".join(libraries) + " | Eager ÷ lazy |", "|---|---:|---:|---:|"])
            blocks = data[case]
            medians = {name: median(block[name] for block in blocks.values()) for name in libraries}
            fastest = min(medians.values())
            cells = []
            for name in libraries:
                ratios = {key: block["Eager QtLinq"] / block[name] for key, block in blocks.items()}
                ratio = median(ratios.values())
                by_seed = [median(value for key, value in ratios.items() if key[0] == seed) for seed in SEEDS]
                output.writerow(dict(case=case, library=name, samples=len(blocks), median_ns=f"{medians[name]:.5f}",
                                     eager_over_library=f"{ratio:.5f}",
                                     ratios_by_seed=" ".join(f"{v:.4f}" for v in by_seed)))
                formatted = duration(medians[name])
                cells.append(f"**{formatted}**" if medians[name] == fastest else formatted)
                if name == "Lazy QtLinq":
                    lazy_ratio = ratio
            lines.append("| " + " | ".join([caption, *cells, f"{lazy_ratio:.2f}×"]) + " |")
    return lines


def report(directory, environment, builds):
    benchmark_dir = Path(__file__).resolve().parent
    eager = benchmark_dir / "reference" / "eager_qtlinq.h"
    lazy = benchmark_dir.parent / "include" / "qtlinq"
    hashes = [f"Lazy header `{path.relative_to(lazy).as_posix()}` SHA-256 `{hashlib.sha256(path.read_bytes()).hexdigest()}`."
              for path in sorted(lazy.rglob("*.h"))]
    lines = [
        "# Lazy QtLinq performance comparison", "",
        f"{environment}. C++17 Release builds.", "",
        "Times are medians per call. Bold marks the lowest observed median in a row. The eager-to-lazy ratio",
        "uses the median of within-block ratios. Values above 1 indicate lower time for lazy QtLinq.", "",
        "Each workload used 90 interleaved timing blocks across three processes per Qt version. Each process",
        "placed every implementation in each run position equally often. The Windows runner pins the timing thread.", "",
        "Every implementation in a row receives the same logical input and must produce the same complete result. Timed",
        "calls include source setup, evaluation, and materialization to `QList` or `QHash<int, QList<T>>` where",
        "applicable. The comparison uses pure callbacks. Owning records contain a `QString` and a heap-backed",
        "`std::string`. Sorting uses unique ranks and grouping uses 16 keys. The additional QtLinq rows",
        "cover operations with different peer interfaces or return conventions.", "",
        "cdervis/linq uses its native Qt materializer except in bounded-sink rows. qb-linq and boolinq append",
        "into `QList`. The direct flatten rows let QtLinq accept the nested list as-is, with peer adapters",
        "using prebuilt references to the same groups. If the first trivial-record filter needs 33 predicates",
        "to find 16 matches, the correctness log records how many predicates each pipeline actually evaluates.", "",
        f"Eager header SHA-256 `{hashlib.sha256(eager.read_bytes()).hexdigest()}`.",
        *hashes, "",
        "- [cdervis/linq 8ddcaea](https://github.com/cdervis/linq/tree/8ddcaea9901061836db3473ca38d8db5f12f468c)",
        "- [qb-linq 68119cb](https://github.com/isndev/qb-linq/tree/68119cbcb304639693ebc803432010905f5228c6)",
        "- [boolinq 2f0e648](https://github.com/k06a/boolinq/tree/2f0e6485ed7c42cf14a6289c04df1fcace354aac)", "",
    ]
    for major, metadata in sorted(builds.items(), reverse=True):
        lines.extend(table(directory, major, metadata, read_samples(directory, major)))
        lines.append("")
    with (directory / "comparison-results.md").open("w", encoding="utf-8", newline="\n") as destination:
        destination.write("\n".join(lines) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt5", type=Path, help="Qt 5 Release executable")
    parser.add_argument("--qt5-bin", type=Path, help="Add this Qt 5 DLL directory to the subprocess PATH")
    parser.add_argument("--qt6", type=Path, help="Qt 6 Release executable")
    parser.add_argument("--qt6-bin", type=Path, help="Add this Qt 6 DLL directory to the subprocess PATH")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--environment", default="Local benchmark machine", help="Platform and hardware for the report")
    args = parser.parse_args()
    builds = {major: (exe, qt_bin) for major, exe, qt_bin in ((5, args.qt5, args.qt5_bin), (6, args.qt6, args.qt6_bin)) if exe}
    if not builds:
        parser.error("Provide at least one Release executable")
    args.output.mkdir(parents=True, exist_ok=True)
    metadata = {}
    for major, (executable, qt_bin) in sorted(builds.items()):
        _, checks = run(executable, qt_bin, "check")
        build_info = checks.splitlines()[0] if checks else ""
        if not build_info.startswith(f"Qt {major}."):
            raise ValueError(f"Expected a Qt {major} executable, got {build_info or 'no build metadata'}")
        if sum(line.startswith("Matched ") for line in checks.splitlines()) != len(LABELS):
            raise ValueError(f"Expected correctness checks for {len(LABELS)} workloads on Qt {major}")
        (args.output / f"correctness-qt{major}.txt").write_text(checks, encoding="utf-8")
        metadata[major] = build_info
        print(f"Verified {len(LABELS)} workloads on {metadata[major]}", flush=True)
    for seed in SEEDS:
        for major in sorted(builds, reverse=bool(seed % 2)):
            print(f"Timing Qt {major}, seed {seed}", flush=True)
            samples, _ = run(*builds[major], seed)
            (args.output / f"qt{major}-{seed}.csv").write_bytes(samples)
    report(args.output, args.environment, metadata)
    print(f"Verified {BLOCKS * len(SEEDS)} blocks per workload in {args.output}")


if __name__ == "__main__":
    main()
