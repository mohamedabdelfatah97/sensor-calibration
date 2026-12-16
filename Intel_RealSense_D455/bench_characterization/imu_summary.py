#!/usr/bin/env python3
"""Read native SDK CSV. No changes to raw values. Standard library only."""
import csv, json, math, statistics, sys
from pathlib import Path

def summarize(path):
    with open(path, newline='') as f:
        rows = [r for r in csv.DictReader(f) if r['phase'] == 'record']
    result = {}
    for stream in ('gyro', 'accel'):
        all_rows = [r for r in rows if r['stream'] == stream]
        items = [(r, tuple(float(r[k]) for k in 'xyz')) for r in all_rows]
        valid = [(r,v) for r,v in items if all(map(math.isfinite,v))]
        d = {'count':len(items), 'nonfinite_xyz':len(items)-len(valid)}
        if len(valid) < 2:
            result[stream] = d
            continue
        axes = list(zip(*(v for _,v in valid)))
        means = [statistics.mean(a) for a in axes]
        norms = [math.sqrt(sum(x*x for x in v)) for _,v in valid]
        d.update(unit='rad/s' if stream=='gyro' else 'm/s^2', axis_mean=means,
                 axis_sd=[statistics.stdev(a) for a in axes], norm_of_mean=math.sqrt(sum(x*x for x in means)),
                 mean_norm=statistics.mean(norms), sd_norm=statistics.stdev(norms))
        if stream=='gyro': d['mean_norm_deg_s']=math.degrees(d['mean_norm'])
        else: d['mean_norm_gravity_error_pct']=(d['mean_norm']/9.80665-1)*100
        # CSV callbacks may be serialized in slightly different order. Sort by host reception per stream.
        rr=sorted(all_rows,key=lambda r:float(r['host_steady_s']))
        host=[float(r['host_steady_s']) for r in rr]; span=host[-1]-host[0]
        d['host_span_s']=span; d['host_rate_hz']=(len(rr)-1)/span if span>0 else None
        ts=[float(r['sensor_timestamp_ms']) for r in rr]; domains=sorted(set(r['timestamp_domain'] for r in rr))
        delta=[b-a for a,b in zip(ts,ts[1:])]; finite=[x for x in delta if math.isfinite(x)]; positive=[x for x in finite if x>0]
        d.update(timestamp_domains=domains, nonfinite_timestamp_intervals=len(delta)-len(finite), nonpositive_timestamp_intervals=sum(x<=0 for x in finite), median_positive_sensor_dt_ms=statistics.median(positive) if positive else None, max_positive_sensor_dt_ms=max(positive) if positive else None)
        frames=[int(r['frame_number']) for r in rr]; steps=[b-a for a,b in zip(frames,frames[1:])]; d['frame_number_nonpositive_steps']=sum(x<=0 for x in steps); d['frame_number_steps_gt_one']=sum(x>1 for x in steps)
        result[stream]=d
    return result
if __name__=='__main__':
    for p in sys.argv[1:]:
        print(json.dumps({'file':str(Path(p)), **summarize(p)}, indent=2, allow_nan=False))
