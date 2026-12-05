#!/usr/bin/env python3
"""Minimum internal heap guard for the pre-flash gate.

Reads serial or simulator logs and fails when the lowest minimum internal heap
reading is below the floor (default 40960 B). Logs without any heap reading
are reported and skipped, so the guard only blocks when it has evidence.

Recognized lines (secrets are never parsed or echoed):
  AbRing ... heap: internal free N, largest DMA block N, min ever N, psram free N
  AbEsc  ... status: ... int=N min=N dma=N psram=N
  QEMU   ... AB_HEAP internal_free=N internal_min=N psram_free=N

Usage: heap-guard.py [--min-bytes N] [--require] [--report out.tsv] LABEL=PATH...
LABEL is free text such as device, sim or qemu; it is copied to the report.
Exit codes: 0 pass or no reading, 1 below floor, 2 usage error, 3 --require and no reading.
"""
import argparse
import re
import sys

PATTERNS = [
    re.compile(r'heap: internal free (?P<free>\d+), largest DMA block \d+, min ever (?P<min>\d+)'),
    re.compile(r'status:.*\bint=(?P<free>\d+) min=(?P<min>\d+) dma=\d+'),
    re.compile(r'AB_HEAP internal_free=(?P<free>\d+) internal_min=(?P<min>\d+)'),
]


def readings(path):
    out = []
    with open(path, errors='replace') as f:
        for line in f:
            for pat in PATTERNS:
                m = pat.search(line)
                if m:
                    out.append((int(m['free']), int(m['min'])))
                    break
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--min-bytes', type=int, default=40960)
    ap.add_argument('--require', action='store_true', help='fail when no log has a heap reading')
    ap.add_argument('--report', help='write a TSV summary here')
    ap.add_argument('logs', nargs='*', help='LABEL=PATH')
    args = ap.parse_args()
    rows = []
    for item in args.logs:
        label, sep, path = item.partition('=')
        if not sep or not path:
            print(f'heap-guard: expected LABEL=PATH, got {item!r}', file=sys.stderr)
            return 2
        r = readings(path)
        if r:
            rows.append((label, path, len(r), min(m for _, m in r), min(f for f, _ in r)))
        else:
            rows.append((label, path, 0, None, None))
    lines = ['label\tpath\treadings\tmin_internal_b\tmin_free_b\tstatus']
    worst = None
    for label, path, n, mn, fr in rows:
        status = 'NO_READING' if n == 0 else ('FAIL' if mn < args.min_bytes else 'PASS')
        lines.append(f'{label}\t{path}\t{n}\t{mn if mn is not None else "-"}\t{fr if fr is not None else "-"}\t{status}')
        if mn is not None and (worst is None or mn < worst):
            worst = mn
    text = '\n'.join(lines) + '\n'
    if args.report:
        with open(args.report, 'w') as f:
            f.write(text)
    sys.stdout.write(text)
    if worst is None:
        print(f'heap-guard: no heap reading (floor {args.min_bytes} B)')
        return 3 if args.require else 0
    verdict = 'FAIL' if worst < args.min_bytes else 'PASS'
    print(f'heap-guard: {verdict} min_internal={worst} floor={args.min_bytes}')
    return 1 if verdict == 'FAIL' else 0


if __name__ == '__main__':
    sys.exit(main())
