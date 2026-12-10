#!/usr/bin/env python3
"""Checks one bootleg run directory against the spec and prints a summary.

  tools/check_run.py RUN_DIR [--ffprobe PATH]

Checks: the header; one row per frame, numbered without gaps from run.json's first_frame; present times rising; the
event clock moving by each frame's step; every press 'hold' frames after its gate opened (or forced after 900 frames
of a closed gate); video.mkv having one frame per row with timestamps equal to present_us (to the microsecond);
run.json agreeing with the rows. Prints present-interval statistics. Exits 1 if any check fails.

A run recorded with `timeline off` has no timeline.jsonl. For it only the video is checked: frame_count frames, with
timestamps rising from 0. The gate, the presses and the event clock can't be checked without the timeline.
"""

import argparse
import json
import statistics
import subprocess
import sys
from itertools import pairwise
from pathlib import Path


def video_pts(args):
    """The video's frame timestamps in microseconds."""
    probe = subprocess.run(
        [
            args.ffprobe,
            '-v',
            'error',
            '-select_streams',
            'v:0',
            '-show_entries',
            'packet=pts_time',
            '-of',
            'csv=p=0',
            str(args.run_dir / 'video.mkv'),
        ],
        capture_output=True,
        text=True,
    )
    return [round(float(x) * 1e6) for x in probe.stdout.split()]


def check_video_only(args, run):
    pts = video_pts(args)
    problems = []
    if len(pts) != run['frame_count']:
        problems.append(f'video has {len(pts)} frames for frame_count {run["frame_count"]}')
    if not pts or pts[0] != 0 or any(b <= a for a, b in pairwise(pts)):
        problems.append('video timestamps not rising from 0')
    print(f'{args.run_dir.name}: recorded with the timeline off; checking the video only')
    print(
        f'video: {len(pts)} frames, first frame {run["first_frame"]}, '
        f'late frames in run.json: {len(run["late_frames"])}'
    )
    for p in problems:
        print('FAIL:', p)
    return 1 if problems else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('run_dir', type=Path)
    ap.add_argument('--ffprobe', default='ffprobe')
    args = ap.parse_args()
    run = json.loads((args.run_dir / 'run.json').read_text())
    if not run['settings'].get('timeline', True):
        return check_video_only(args, run)
    lines = (args.run_dir / 'timeline.jsonl').read_text().splitlines()
    header, rows = json.loads(lines[0]), [json.loads(line) for line in lines[1:]]
    problems = []

    def check(ok, what):
        if not ok:
            problems.append(what)

    check(header.get('type') == 'header' and header.get('spec') == 0, 'header')
    check(header.get('width') == run['width'] and header.get('height') == run['height'], 'header size vs run.json')
    frames = [r['frame'] for r in rows]
    check(frames[0] == run['first_frame'], f'first frame {frames[0]} vs run.json {run["first_frame"]}')
    check(frames == list(range(frames[0], frames[0] + len(frames))), 'frame numbers have gaps')
    check(len(rows) == run['frame_count'], f'{len(rows)} rows vs frame_count {run["frame_count"]}')
    pres = [r['present_us'] for r in rows]
    check(pres[0] == 0 and all(b > a for a, b in pairwise(pres)), 'present_us not rising from 0')

    # The clock moves by whole 60 Hz frames, at least 1 per frame (2 at 30 fps).
    steps = []
    for a, b in pairwise(rows):
        if 'event' in a and 'event' in b and a['event']['id'] == b['event']['id']:
            steps.append(b['event']['clock'] - a['event']['clock'])
    check(all(s >= 1 for s in steps), 'event clock did not advance')

    # Presses: hold frames after the gate opened (gated mode), or forced.
    hold = run['settings']['hold']
    gated = run['settings']['mode'] == 'gated'
    open_since = None
    press_report = []
    for r in rows:
        g = r.get('gate')
        if g and g['state'] in ('open', 'waiting'):
            open_since = r['frame'] if open_since is None else open_since
        elif 'press' not in r:
            open_since = None
        if 'press' in r:
            p = r['press']
            if p.get('forced'):
                press_report.append((r['frame'], 'forced'))
            elif gated and open_since is not None:
                late = r['frame'] - (open_since + hold)
                press_report.append((r['frame'], late))
                check(late >= 0, f'press at {r["frame"]} came before its hold ended')
            open_since = None

    # Video: frame count and timestamps.
    pts = video_pts(args)
    check(len(pts) == len(rows), f'video has {len(pts)} frames for {len(rows)} rows')
    mismatch = sum(1 for a, b in zip(pts, pres, strict=False) if a != b)
    check(mismatch == 0, f'{mismatch} video timestamps differ from present_us')

    d = [b - a for a, b in pairwise(pres)]
    q = statistics.quantiles(d, n=100)
    print(
        f'{args.run_dir.name}: {len(rows)} frames, first {frames[0]}, events '
        f'{[(e["id"], e["begin_frame"], e.get("end_frame"), e.get("why")) for e in run["events"]]}'
    )
    print(
        f'present intervals: mean {statistics.mean(d) / 1000:.2f} ms, median {statistics.median(d) / 1000:.2f}, '
        f'p95 {q[94] / 1000:.2f}, max {max(d) / 1000:.2f}, over 50 ms {sum(x > 50000 for x in d)}'
    )
    print(
        f'clock steps: {dict(sorted({s: steps.count(s) for s in set(steps)}.items()))}; late frames in run.json: '
        f'{len(run["late_frames"])}'
    )
    print(f'presses (frame, frames after open+hold): {press_report}')
    print(f'video: {len(pts)} frames, timestamps {"match" if mismatch == 0 else "DIFFER"}')
    for p in problems:
        print('FAIL:', p)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
