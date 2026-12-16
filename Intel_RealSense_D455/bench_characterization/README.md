# D455 depth and IMU bench characterization

Complementary to the RGB checkerboard workflow in the parent folder. This is a generic, device-independent bench methodology and read-only capture/analysis toolkit. No measured device data, serial numbers, calibration tables, facility images or robot configurations are distributed. This is not a safety certification or a calibration-writing tool.

## Setup and safety
Use a stationary, immobilized platform with actuators independently isolated. Stop competing camera drivers. Use a single identified camera and stable USB power. Record firmware, SDK version, stream profiles, temperature, exposure, target dimensions and reference measurement uncertainty. Keep experimental SDK builds isolated from production libraries. The C++ probes were developed with librealsense 2.56.5; the IMU probe also supports matching older headers/runtime, subject to device/profile availability. Verify linkage and exact supported profiles before running. Do not globally replace libraries or firmware just to perform the experiment.

Compile with a matching SDK build (example paths supplied by the operator):

```bash
SDK_INCLUDE=/path/to/librealsense/include
SDK_LIB=/path/to/librealsense/build/Release
mkdir -p runs
for pair in 'native_imu_probe.cpp imu_probe' 'stereo_pair.cpp stereo_pair'; do
    read -r source executable <<< "$pair"
    g++ -std=c++14 -O2 "$source" -I"$SDK_INCLUDE" -L"$SDK_LIB" \
        -Wl,-rpath,"$SDK_LIB" -lrealsense2 -pthread -o "$executable" || exit 1
    env -u LD_LIBRARY_PATH -u LD_PRELOAD ldd "$executable" | grep realsense
 done
```

### IMU: stationary, six positions, independent validation

Select the exact device serial from the SDK enumeration; do not infer identity from USB order. Example rates are device-dependent. In a fresh run directory:

```bash
read -rp 'Camera serial: ' SERIAL
mkdir runs/imu_pose_01
( cd runs/imu_pose_01 && env -u LD_LIBRARY_PATH -u LD_PRELOAD ../../imu_probe "$SERIAL" 200 63 30 60 | tee probe.log )
python3 imu_summary.py runs/imu_pose_01/samples.csv
```

Repeat with each native axis pointing up and down, keeping a rigid level fixture and recording warmup/record periods. For opposite-pose mean values `p`, `n`, use `b=(p+n)/2`, `s=(p-n)/(2g)` and corrected axis `(a-b)/s`. Use a declared gravity reference; standard gravity 9.80665 m/s² is a convention, not a local measurement. Fit with six poses and validate against independent compound orientations, not the fitting data. Gravity magnitude alone does not establish directional accuracy, cross-axis coupling or dynamic performance. Report gyro stationary bias in rad/s, integrated rotations with independent angle reference and timestamp/gap checks. Do not infer robot yaw from native camera-axis labels. Do not write correction into the device or deploy a ROS transform without separate validation.

### RGB and stereo geometry

Use a measured, flat checkerboard and independent training/validation poses. Reprojection RMS is `sqrt(sum(dx²+dy²)/N)` for N points (not L2 norm divided by N). Respect the SDK distortion model and compare the same 3D points in a common optical frame. Keep factory intrinsics unless the independent improvement is meaningful; test edge coverage as well as center.

The stereo capture tool records five synchronized frame sets (RGB, left/right IR, raw Z16 at 1280×720, 30 Hz), device intrinsics/extrinsics, depth scale and metadata. It expects SDK 2.56.5 and a new existing output directory:

```bash
mkdir runs/stereo_pose_01
env -u LD_LIBRARY_PATH -u LD_PRELOAD ./stereo_pair "$SERIAL" runs/stereo_pose_01
```

Keep the target stationary. Use matched corresponding corners to measure horizontal disparity and vertical residual RMS. For rectified parallel geometry with equal principal points, depth is `fx * baseline / disparity`; otherwise use the actual projection matrices or Q matrix. Compare with raw depth and checkerboard pose transformed into the depth frame. Check exposure, missing pixels, synchronization and independent physical distance. Saved PGM depth is 16-bit big-endian by format; multiply counts by recorded depth scale. Do not confuse raw Z16 and color-aligned depth.

### Depth accuracy and recovery

Measure a flat textured target at several independent distances, including a return to the first distance. Measure perpendicular to the target, convert the cover-glass measurement to the actual depth origin using the relevant model documentation, and record reference uncertainty. For each pose log 60 or more consecutive frames, valid fraction, frame median and raw snapshots. Analyze a declared ROI and separately characterize spatial spread; frame-median SD is not pixel accuracy. Example offline CSV columns: `frame,timestamp_ms,median_mm,valid_fraction`.

```bash
python3 depth_statistics.py runs/depth_pose_01/frames.csv \
    --ground-truth-mm 1000 --uncertainty-mm 3
```

The numeric reference above is illustrative, not a measurement. Set criteria before collecting data. If a serious error occurs, isolate SDK effects with A/B/A, compare direct stereo disparity to Z16, inspect depth scale/disparity settings, and use manufacturer-supported calibration documentation. An internal health score is not independent validation. Backup device-specific calibration, check firmware compatibility, and preserve rollback before considering any persistent calibration write. Do not transplant calibration tables across devices. A temporary preview that fails to change may be affected by firmware/SDK limitations; consult the applicable errata rather than assume a successful write is safe. This package deliberately excludes permanent-write tooling. After any separately authorized calibration, power-cycle and independently validate persistence, normal-resolution depth, multiple ranges, stereo and RGB-depth alignment before deployment. An SDK's depth-table getter can report thermal-state-dependent coefficients; do not automatically equate a changed readback with persistent corruption.

References: [RealSense self-calibration guide](https://dev.realsenseai.com/docs/intel-realsense-self-calibration-for-d400-series-depth-cameras/), [librealsense v2.56.5](https://github.com/realsenseai/librealsense/tree/v2.56.5), [D400 specification update Rev039](https://www.realsenseai.com/wp-content/uploads/2025/02/RealSense-D400-Series-Spec-Update-039.pdf).

## Data handling
Use only authorized captures; keep all output under ignored `runs/`. Review staged changes before committing. Raw captures, serials, calibration tables and facility data must not be uploaded to a public repository. The native tools are adapted from bench utilities; the offline depth-statistics helper is newly added and tested against synthetic input. No claim is made that every camera/SDK combination works.
