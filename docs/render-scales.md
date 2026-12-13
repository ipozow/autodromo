# Render scale and image quality

On the tested 16-core M1 Pro, **4** selected the lowest median batch cost in both views. It reconstructs a scene rendered at 80% on each axis in the tone mapping shader. **3** restores native resolution. **2** requests MetalFX at 80%, **1** at 67%. The MetalFX path adds perceptual color input and output surfaces. AUTO selects the available filter at a fixed percentage. The HUD always uses the output grid. **T** displays the actual path.

## Mount Panorama descent

These 32 offscreen Release batches preceded the cockpit inset adjustment and trackside audio. The Mac was on AC power, user session locked, thermal state nominal, macOS 26.6.2. Each configuration ran four times in a rotated and reversed order. Start 101 seconds into the second lap, discard 120 submissions and measure 720 at four physics steps per image. Output was 3456 × 2234, HUD on, hints and sound off.

Hashes of all 54 driving and trial fields matched across batches. Each included 565 submissions with an inset ghost across turns 11–13. The cockpit also rendered a mirror.

| Camera | Internal | Path | Batch ms per image | Batch range | Median GPU ms | GPU p95 | Peak GPU | Metal MiB |
|---|---|---|---:|---:|---:|---:|---:|---:|
| Chase | 3456 × 2234 | Native | 6.260 | 6.255–6.265 | 10.881 | 12.057 | 12.415 | 693.3 |
| Chase | 2765 × 1787 | MetalFX | 6.449 | 6.444–6.460 | 11.277 | 12.351 | 12.632 | 844.3 |
| Chase | 2765 × 1787 | MSL | 5.116 | 5.109–5.432 | 8.710 | 9.841 | 31.855 | 605.5 |
| Chase | 2316 × 1497 | MetalFX | 5.617 | 5.616–5.628 | 9.680 | 10.730 | 10.988 | 783.5 |
| Cockpit | 3456 × 2234 | Native | 6.346 | 6.339–6.359 | 10.330 | 11.431 | 11.730 | 693.3 |
| Cockpit | 2765 × 1787 | MetalFX | 6.652 | 6.638–6.658 | 10.995 | 12.022 | 12.314 | 844.3 |
| Cockpit | 2765 × 1787 | MSL | 5.226 | 5.216–5.237 | 8.238 | 9.293 | 9.567 | 605.5 |
| Cockpit | 2316 × 1497 | MetalFX | 5.897 | 5.883–5.910 | 9.561 | 10.583 | 10.876 | 783.5 |

Divide elapsed batch time, including completion, by 720. The table reports the median and range of four such results. GPU timings span 2,880 individual submissions per case. Overlap allows a single duration to exceed the average time per image. All 15 GPU durations over 1/60 s occurred in batch 8. The 80% MSL path reduced median batch time by 18.3% in chase and 17.6% in cockpit and saved about 88 MiB of peak Metal allocation versus native. These are device-specific observations. See [foreground results](performance.md).

## Error relative to native pixels

Sample at 4, 25, 50, 80, 96, 109, 117, 126, 134, 138, 151 and 174 seconds into lap two. Each camera produced 12 references and 36 reconstructions with ghost, daylight, 4× MSAA, blur and bloom. The HUD and inset are disabled. Compare matching sRGB8 RGB samples, ignoring alpha. MAE averages absolute differences, RMS emphasizes larger errors. The last column is the largest per-image 99th percentile of the maximum channel error at each pixel. Pixel errors alone cannot assess motion stability.

| Camera | Scale | Path | MAE | RMS | Worst p99 |
|---|---:|---|---:|---:|---:|
| Chase | 80 % | MetalFX | 1.366 | 3.461 | 20 |
| Chase | 80 % | MSL | 0.726 | 3.095 | 18 |
| Chase | 67 % | MetalFX | 1.469 | 3.984 | 25 |
| Cockpit | 80 % | MetalFX | 1.266 | 3.489 | 19 |
| Cockpit | 80 % | MSL | 0.710 | 3.533 | 19 |
| Cockpit | 67 % | MetalFX | 1.388 | 4.106 | 23 |

## Forrest’s Elbow cross-check

Paired passes from `escala-a` to `escala-h` in the measurement archive. GPU durations are in ms. A had 19 submissions over 1/60 s. The other seven had none. A longer study would be needed to establish stability.

| Path | Passes | Medians | p95 | Peak |
|---|---|---:|---:|---:|
| Native | A, D | 11.344 and 11.343 | 13.157 and 12.918 | 44.486 and 13.384 |
| MetalFX 80 % | B, C | 11.595 and 11.538 | 12.967 and 13.006 | 13.326 and 13.282 |
| MSL 80 % | E, H | 8.923 and 8.916 | 10.297 and 10.358 | 10.785 and 10.874 |
| MetalFX 67 % | F, G | 9.770 and 9.774 | 11.304 and 11.297 | 11.654 and 11.675 |

## Reproduce

Check the committed inputs without a GPU.

```sh
python3 tools/escalas.py tests/fixtures/panorama/escalas.csv.gz --panorama \
  --quality tests/fixtures/panorama/calidad.csv
```

For fresh measurements use an unused output directory. The image comparison uses a fixed 3456 × 2234 output and requires the corresponding time series.

```sh
cmake --preset release
cmake --build --preset release --target Autodromo compare_scale
./build/release/compare_scale build/release/generated build/montana.csv --panorama
python3 tools/escalas.py build/descenso --panorama --run --quality build/montana.csv
```

[Earlier Bahía Clara results](benchmarks-0.1.md) use a different course and revision.
