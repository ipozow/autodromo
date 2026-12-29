# Spa-Francorchamps

Select **Circuito → Spa-Francorchamps** in the [garage](garage.md). The course supports [races with five other drivers](racing.md), time trials with ghosts and untimed practice. The long pit straight leads to the La Source hairpin. The approach to Eau Rouge drops sharply before the climb to Raidillon. Keep an eye on the crest when assessing a pass onto Kemmel.

![A race at Spa-Francorchamps captured in the native renderer](spa.png)

## Course definition

The [circuit](https://www.spa-francorchamps.be/en/the-circuit) and [FIA Grand Prix layout](https://www.fia.com/system/files/decision-document/2025_belgian_grand_prix_-_event_notes_-_circuit_map_pit_lane_emergency_exits_quarantine_zone_and_red_zones.pdf#page=2) provide the length and turn references for the 7.004 km layout. [Event timing documentation](https://www.bgdc.be/files/R5FRANCO200/2024BRIEFINGFRANCO200#page=2) places the two intermediate gates at 2,243.5 and 5,112.7 m. The 19 [corner markers](../src/sim/MountPanorama.cpp) divide this particular model into review intervals. Corner centres, track widths, banking, runoffs, barriers, signs and buildings are approximations. Strategy races use an assisted pit lane on the right and individual service positions. Its geometry and the pit stop choreography are specific to the game. See the [Spa timing cross-checks](telemetry-reference.md).

The centreline, heights and terrain use data from the Service public de Wallonie (SPW). See [attribution and changes](../assets/NOTICE.md#spa-francorchamps-and-the-ardennes) for the [orthophotos](https://geoportail.wallonie.be/catalogue/a12b5915-e56e-4827-8e4c-1f774934a2b1.html), [bare-earth model](https://geoportail.wallonie.be/catalogue/a004e570-99d6-4fe5-b83d-49b774409278.html) and CC BY 4.0 terms. This is an independent interpretation for driving simulation. It has no circuit certification or survey accuracy guarantee.

## Offline reconstruction

Run these commands from the project root. CMake uses the checked-in asset. Rebuilding the terrain requires only Python 3.9 or later.

```sh
mkdir -p build/reconstruction
python3 tools/spa.py tools/geo/spa build/reconstruction/Spa.bht
cmp assets/Spa.bht build/reconstruction/Spa.bht
cmake --build --preset release --target spa_tests track_asset
build/release/spa_tests assets
```

The [baker](../tools/spa.py) checks the input hashes, fits a periodic cubic through 185 points, resamples the loop at 8,192 positions and smooths the fast stretches more heavily than the hairpins. Road heights come from 1,024 bare-earth samples. A wraparound filter preserves grade through the timing line. Horizontal dimensions receive a common factor of about 0.999664 to match the published lap length in three dimensions.

The binary starts with `SPA00001`, a count and the timing length. It stores 4,096 local XYZ stations in the engine's X, Z, height order, two centimetre-encoded terrain grids and a vegetation-density grid. The [geometry test](../tests/spa_tests.cpp) measures a 7,003.898 m polyline, 101.942 m of vertical range and a peak absolute grade of 14.56% in this model. These are properties of the reconstructed road. The 7,004 m timing coordinate is shared by vehicle contact, the field planner, gates, minimap, ghosts and car recovery.

The [scenery builder](../src/world/Spa.cpp) places the pits, grandstands, timing gantry, marshals' boards, kerbs and barriers using the same road stations. A build step calculates sky visibility for that exact vertex sequence. Changing the scenery requires regenerating `Spa.ambient`. Static shadows and the local reflection probe use the selected session light.

## Source sampling record

The [pinned numeric inputs](../tools/geo/spa) preserve the samples used for this build. The live data services may change. The app, tests and release packaging never query them.

- All source coordinates use Belgian Lambert 2008 (EPSG 3812). Local X is easting minus 763,480 m. Local Z is 626,250 m minus northing. The 365 m height offset is local to the engine.
- The road control points in `center.json` were traced from the 2024 orthophoto. Every eighth point of `xy(center)` was transformed back to projected coordinates and rounded to centimetres. Batches of 64 points went to the [MNT identify service](https://geoservices.wallonie.be/arcgis/rest/services/RELIEF/WALLONIE_MNT_2021_2022/MapServer/identify) as an `esriGeometryMultipoint`, with `sr=3812`, zero tolerance, extent `762000,624950,764680,627550` and display `3000,3000,96`. The numeric `Stretch.Pixel Value` entries rounded to millimetres form `height.json`. Rounding does not establish measurement precision.
- The following exports used [MNT](https://geoservices.wallonie.be/arcgis/rest/services/RELIEF/WALLONIE_MNT_2021_2022/MapServer/export) and [Orthophotos 2024](https://geoservices.wallonie.be/arcgis/rest/services/IMAGERIE/ORTHO_2024/MapServer/export) with `bboxSR=3812`, `imageSR=3812` and `f=image`. The bounds list west, south, east and north in metres.

| Input | Source | Bounds | Dimensions |
| --- | --- | --- | --- |
| Road reference | Orthophotos | 762680,624950,764680,627550 | 3150 × 4096 JPEG returned for 3200 × 4160 |
| spa-mnt.png | MNT | 761800,624600,764920,629280 | 780 × 1170 PNG24 |
| hills.png | MNT | 753240,616640,773720,632000 | 640 × 480 PNG24 |
| ground.jpg | Orthophotos | 760680,623440,766280,629040 | 1120 × 1120 JPEG |

The optional [reduction script](../tools/geo/spa/reduce.py) uses macOS `sips` to read the last three images. Pass the export directory and a separate existing output directory. The resulting `relief.gz` holds contour indices at approximately 4 and 32 m spacing and a 5 m canopy estimate based on colour and brightness. The palette has about 3.53 m between elevation levels. These filtered contours only drive surrounding terrain. The road uses the separate numeric samples. The game averages canopy to roughly 10 m patches and generates individual trees procedurally.
