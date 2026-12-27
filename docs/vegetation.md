# Trackside vegetation

The game generates all tree, shrub and grass silhouettes from seeded curves
and tapered strokes in [Foliage.cpp](../src/world/Foliage.cpp). Placement uses
the existing [Spa canopy grid](spa.md) and [Bathurst land cover](mount-panorama.md).
These masks describe vegetation density. Species, individual trees and verge
plants are artistic interpretations.

## Texture and geometry

The renderer loads a single 2,048 × 1,536 RGBA8 atlas. It occupies 12 MiB
before mip generation and just under 16 MiB across eight mip levels before
driver alignment. Each worker writes one disjoint cell with a local random
seed. Generation happens during asset loading.

* Eight 512 × 512 crowns provide conifer and broadleaf silhouettes. Near
  trees keep the inner crown, then add a tapered trunk and individually
  oriented branches. Hanging needles and broadleaf branches use different
  growth directions. The plane of each spray rotates around its branch.
* Eight 256 × 512 cells hold spruce, fir, oak, birch, gum, willow, scrub and
  grass sprays. The alpha channel stores coverage. The three other channels
  store local brightness, a lateral normal adjustment and the fraction of
  visible wood. All three are premultiplied by coverage before filtering.
* The bottom atlas row also supplies the wind gradient. Branch roots stay
  anchored while tips move. The color, shadow and reflection passes use
  the same coverage source. A transparent border helps separate adjacent
  cells. A flat spray can still look thin when viewed edge-on.

Spa uses muted needle colors and shorter deciduous trees. The distant
crowns extend to the lower of the two terrain surfaces, keeping the tree
rooted as the ground changes detail. The same method supports Bathurst's
windbreaks and groves. Nearby eucalypts have bent trunks, branching collars
and hanging sprays. Bahía Clara keeps the open coastal sightlines.

Each pair of crossing planes now uses two related silhouettes. A local seed
derived from the horizontal root position controls their orientation, width
and relative height. The bare section of each stem determines where the
close mesh can replace the painted trunk without cutting off branches.
Nearby trees share a gradual color shift across the stand, consistent
between the detailed geometry and the distant silhouette.

The generator makes the width of a spray perpendicular to its limb and
limits it to the limb's length. Near the road at Spa and Mount Panorama,
sprays that would appear edge-on turn a little around the growth axis.
The reference point lies 35 to 68 m back along the approach at a height
of 1.3 m. These angles stay fixed as the car moves. Oblique views,
especially in replays or from the opposite direction, can still expose
flat edges or crossing planes.

Grass appears on wide grassy shoulders and beyond barriers. Groups cover
128 m of road and disappear beyond a 103 m culling distance. The denser
Mountain Straight and Conrod Straight groups use a 141 m limit. These combine
wind-blown texture cards and sparse 3D stalks. The game still uses the road
survey for surface physics.

## Geometry cost of the initial vegetation pass

The table compares the first vegetation revision with `3729293`. Later
changes to other scenery are excluded from this historical comparison.
Sizes count 40 bytes per vertex and four bytes per index before batching.
These figures exclude the shared atlas, car geometry and render targets.

| Circuit | Previous triangles | First pass triangles | Previous mesh | First pass mesh |
| --- | ---: | ---: | ---: | ---: |
| Mount Panorama | 1,541,563 | 1,530,264 | 92.64 MiB | 89.40 MiB |
| Bahía Clara | 346,934 | 348,234 | 18.28 MiB | 18.39 MiB |
| Spa-Francorchamps | 1,582,662 | 1,586,206 | 93.89 MiB | 94.20 MiB |

The mountain mesh saves 81,409 vertices overall. Its extra visible grass
groups can still require more draws. Profile the CPU and GPU on the target
machine before changing density or culling distances.

## Crown and branch comparison

The subsequent crown changes preserved the vertex, triangle and batch
counts on every circuit. The orientation and color changes use the same
texture and take place when building scenery. For each distant tree with
a neighbor within 24 m, a local audit compared its pair of atlas cells in
draw order with that of its nearest neighbor. With root positions rounded
to centimeters, the fraction sharing both profiles fell from 59.39% to
16.49% at Mount Panorama and from 17.51% to 6.99% at Spa. This measures
repetition in the generated mesh. It does not measure tree visibility.

The following short offscreen samples used an M1 Pro, a Release build,
1920 × 1080, 4× MSAA, dry pavement, the nose camera, no HUD and no motion
blur. Each comparison kept the same car, road stations and light. Four
baseline and four revised runs per section followed the order ABBA BAAB.
Each run discarded 36 warmup frames, then measured 84. The table reports
the median of each set of four per-run medians. Thermal state was nominal.

| Section | Car | Start | Lead | Sampled stations | GPU before | GPU after |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Spa forest | Filo V8 | 2,900 m | 6 s | 2,999–3,040 m | 6.763 ms | 6.751 ms |
| Mount Panorama | Bruma S6 | 1,380 m | 6 s | 1,477–1,506 m | 4.850 ms | 4.851 ms |
| Spa Kemmel | Filo V8 | 1,470 m | 6 s | 1,627–1,693 m | 5.842 ms | 5.865 ms |

Median Metal allocation did not change. The forest sample rose from 77 to
78 median draws because the visible bounds changed. Differences under
0.5% in these GPU samples are too small to establish a performance gain.
These observations cover specific views only and cannot predict lap-wide
performance or the displayed frame rate.

## Regression checks

The [foliage test](../tests/foliage_tests.cpp) checks repeatability, atlas
borders and filtering, branch geometry, the heights of 126,058 full crown
cards on both Spa terrain surfaces, and the location of grass clusters.
The [terrain test](../tests/terrain_tests.cpp) independently samples the
indexed terrain beneath the Bathurst groves.

The foliage test also checks the lower trim against alpha coverage in each
atlas cell, the width and angle of eucalypt sprays, and the handling of
equidistant road stations when rebuilding the spatial index. A separate
cold-load audit compared two Release runs and two ASan/UBSan runs. All
four produced identical mesh checksums. The revised and previous scenes
agreed on 210,273 sampled road contacts across all three circuits, along
with the terrain heights on the two elevated circuits.

Tree colors participate in the baked visibility signature. Build the
`track_asset` target in each build directory after changing them. Building
the application also regenerates these assets through CMake. Avoid copying
old `.ambient` files into a new build.

```sh
cmake --preset release
cmake --build --preset release --target foliage_tests terrain_tests mesh_tests Autodromo
ctest --preset release -R '^world\.(terrain|foliage|assets)$' -V
APP=./build/release/Autodromo.app/Contents/MacOS/Autodromo
"$APP" --mute --no-hud --size 1920x1080 --track spa --camera nose --car filo \
  --start 2900 --at 6 --no-blur --profile-gpu --benchmark 84 --warmup 36 \
  --capture build/forest.png --csv build/forest.csv
"$APP" --mute --no-hud --size 1920x1080 --track spa --camera nose --car filo \
  --at 141 --no-blur --benchmark 120 --warmup 60 --capture build/trees.png --csv build/trees.csv
"$APP" --mute --no-hud --size 1920x1080 --track panorama --camera nose --car bruma \
  --at 22 --no-blur --benchmark 180 --warmup 60 --capture build/verge.png --csv build/verge.csv
"$APP" --mute --no-hud --size 1920x1080 --track bahia --camera nose --car bruma \
  --at 29 --no-blur --benchmark 120 --warmup 60 --capture build/coast.png --csv build/coast.csv
```

These are offscreen comparisons. Match the camera, road station, weather,
light and render settings when comparing captures. Offscreen throughput
cannot establish the displayed frame rate.
