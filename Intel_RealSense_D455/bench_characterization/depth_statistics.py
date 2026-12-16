#!/usr/bin/env python3
"""Summarize one raw depth ROI frame CSV without modifying the input."""
import argparse
import csv
import json
import math
import statistics


def summarize(path, ground_truth_mm, uncertainty_mm):
    if not (math.isfinite(ground_truth_mm) and math.isfinite(uncertainty_mm)
            and 0 <= uncertainty_mm < ground_truth_mm):
        raise ValueError('Require 0 <= uncertainty < positive ground truth')
    with open(path, newline='', encoding='utf-8') as f:
        rows = list(csv.DictReader(f))
    if len(rows) < 2:
        raise ValueError('Need at least two recorded frames')
    frames = [int(r['frame']) for r in rows]
    depth = [float(r['median_mm']) for r in rows]
    fill = [float(r['valid_fraction']) for r in rows]
    if not all(math.isfinite(x) and x > 0 for x in depth):
        raise ValueError('Invalid depth median; inspect missing-frame evidence')
    if not all(math.isfinite(x) and 0 <= x <= 1 for x in fill):
        raise ValueError('Invalid fill fraction')
    steps = [b-a for a,b in zip(frames, frames[1:])]
    median = statistics.median(depth)
    error = median - ground_truth_mm
    return {'frame_count': len(rows), 'frame_gaps': sum(x>1 for x in steps),
            'nonpositive_frame_steps': sum(x<=0 for x in steps),
            'median_mm': median, 'minimum_frame_median_mm': min(depth),
            'maximum_frame_median_mm': max(depth),
            'frame_median_sample_sd_mm': statistics.stdev(depth),
            'median_valid_fraction': statistics.median(fill),
            'ground_truth_mm': ground_truth_mm, 'ground_truth_uncertainty_mm': uncertainty_mm,
            'signed_error_mm': error, 'signed_error_pct': 100*error/ground_truth_mm,
            'worst_case_abs_error_pct_reference_only': max(
                100*abs(median-g)/g for g in
                (ground_truth_mm-uncertainty_mm, ground_truth_mm+uncertainty_mm))}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('csv')
    p.add_argument('--ground-truth-mm', type=float, required=True,
                   help='Axial reference depth, already corrected to depth origin')
    p.add_argument('--uncertainty-mm', type=float, default=0.0,
                   help='Bound on reference measurement only; excludes other uncertainty sources')
    args = p.parse_args()
    print(json.dumps(summarize(args.csv, args.ground_truth_mm, args.uncertainty_mm),
                     indent=2, allow_nan=False))
