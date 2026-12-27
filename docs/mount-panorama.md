# Mount Panorama · Bathurst

The default time trial follows a reconstruction of a public road in New South Wales. It combines road centerlines and elevation data with original road furniture, buildings and vegetation. See [asset credits and changes](../assets/NOTICE.md).

## Dimensions and accuracy

[Bathurst Regional Council](https://www.bathurst.nsw.gov.au/Services/Facilities/Mount-Panorama/About-the-Mount/Track-Facts) lists a counterclockwise 6.213 km course, 23 corners, a steepest grade of 1 in 6.13 and a 174 m difference between Pit Straight and Skyline. The [municipal circuit description](https://www.bathurst.nsw.gov.au/Services/Facilities/Mount-Panorama/About-the-Mount/The-Circuit) distinguishes the race start from the control line. Time trials use one approximate control line on Pit Straight.

| Property | Reconstructed course |
| --- | --- |
| Centerline | 4,096 stations at nominal 1.517 m spacing |
| Sum of 3D chords | 6,212.95 m over 6,213 m of parameterized distance |
| Vertical range | 173.87 m |
| Total ascent | 188.61 m per lap |
| Steepest absolute grade | 16.26% |
| Sector ends | 2,414 m, 3,939 m and 6,213 m |
| Corner timing | 23 approximate centers with game-specific timing windows |

Sector distances follow the [circuit diagram](https://motorsport.hyundai.com/wp-content/uploads/2023/11/2023.1-Mount-Panorama-Circuit-Diagram-1.pdf) and [2024 event guide, page 17](https://tcraustralia.com/wp-content/uploads/sites/3/2024/11/TCR-RD7-BINT-Team-Guide.pdf#page=17). Corner names and numbering draw on the municipal description and this [corner guide](https://www.purplesector.dev/guides/mount-panorama-corners). The [timing guide](time-trial.md) explains how the engine constructs the windows.

The [NSW Road Segment dataset](https://data.nsw.gov.au/data/dataset/nsw-foundation-spatial-data-framework-transport-road-segment) supplied 27 polylines along Pit Straight, Mountain Straight, Brocks Skyline and Conrod Straight. The records declare 10 m horizontal accuracy. Resampling at shorter intervals cannot improve the survey accuracy. The [NSW Digital Elevation Model](https://data.nsw.gov.au/data/dataset/nsw-foundation-spatial-data-framework-elevation-and-depth-digital-elevation-model) supplied two floating-point grids in meters from the 5 m photogrammetry service. The track grid is 512 × 580 and the valley grid is 630 × 585, resampled to roughly 40 m cells. See [Spatial Services terms](https://www.spatial.nsw.gov.au/copyright) and the [NSW framework](https://www.spatial.nsw.gov.au/__data/assets/pdf_file/0004/232726/37824_NSW_Foundation_Spatial_Data_Framework_July24.pdf).

Road widths, camber, markings, barriers and curbs are interpretations. The project uses the approximate location of the [hillside lettering](https://www.waymarking.com/waymarks/wmQM0K_MOUNT_PANORAMA_Bathurst_NSW_Australia) and the stepped shape of the [hotel by The Chase](https://www.rydges.com/accommodation/regional-nsw/mount-panorama-bathurst/) as visual references. The lighting represents three fixed conditions. They all use the same grip model.

## From survey to simulation

[The offline baker](../tools/bathurst.py) joins endpoints, verifies closure, projects to local meters and orients the loop in race direction. It blends filters with radii from 8 to 21 m, samples the elevation, smooths the profile, constrains grade and distributes the closing error. A binary search fits the 3D arc to the published distance with a horizontal multiplier of 1.0061252. Both terrain grids share that scale. The baker resamples 4,096 stations and stores terrain heights in centimeters relative to 700 m.

The rendered road and dynamics share a frame, normal, bank and limits at each station. Gravitational acceleration projects along the slope. Crests and compressions change normal loads. The chassis follows the tangent plane while suspension responds to individual contact heights. Free flight and rollover remain outside this model.

```sh
(cd tools/geo/bathurst && shasum -a 256 --check SHA256SUMS)
mkdir -p build
python3 tools/bathurst.py tools/geo/bathurst build/MountPanorama.bht
cmp assets/MountPanorama.bht build/MountPanorama.bht
ctest --preset release -R 'dynamics.panorama|dynamics.trial|world.integrity'
```

The expected SHA-256 of `MountPanorama.bht` is `b0c169f4784038bb6a49cb0db5c016c9a6765e680fcb151c90783ed8495e2a0b`. The [input folder](../tools/geo/bathurst) contains only the relevant road geometry and names, plus the two GeoTIFF responses. The original [road query](https://portal.spatial.nsw.gov.au/server/rest/services/NSW_Transport_Theme_multiCRS/MapServer/5/query?geometry=149.545%2C-33.460%2C149.563%2C-33.434&geometryType=esriGeometryEnvelope&inSR=4326&outSR=4326&spatialRel=esriSpatialRelIntersects&outFields=*&returnGeometry=true&f=json) returned SHA-256 `6d6d0b046109a063a08a66ab502cb85df2fc2d6358625391f72d0e823413f8e8` before filtering. The [track](https://maps.six.nsw.gov.au/arcgis/rest/services/public/NSW_5M_Elevation/ImageServer/exportImage?bbox=149.543,-33.462,149.566,-33.436&bboxSR=4326&imageSR=4326&size=512,580&format=tiff&pixelType=F32&adjustAspectRatio=false&interpolation=RSP_BilinearInterpolation&f=image) and [valley](https://maps.six.nsw.gov.au/arcgis/rest/services/public/NSW_5M_Elevation/ImageServer/exportImage?bbox=149.420,-33.552,149.690,-33.342&bboxSR=4326&imageSR=4326&size=630,585&format=tiff&pixelType=F32&adjustAspectRatio=false&interpolation=RSP_BilinearInterpolation&f=image) elevation queries were retrieved on December 12, 2026. Use the archived inputs for repeatability.

## Visual checks

Terrain triangle steps are 5, 20 and 80 m. An internal test of 8,005 trees measured at most 0.000031 m between the trunk base and the rendered triangle. Minimum canopy clearance from the tested edge was 1.377 m. This checks the consistency of the generated mesh. Real trees and road features can differ substantially.

Thirty braking boards mark distances to the selected apexes. The [tests](testing.md) check their projection and contrast from two cameras at 35 and 48 m before each board. The roof pillars or the mirror may still obscure a board for part of the approach. The bridge shows current and previous times. Pit stalls, seats, marshal posts, vineyards and power lines help identify different sections of the course.

## Ground reflectance

Contains modified Copernicus Sentinel data 2025. [License](https://cds.climate.copernicus.eu/licences/ec-sentinel) · [STAC item, September 30, 2025](https://earth-search.aws.element84.com/v1/collections/sentinel-2-l2a/items/S2C_55HGD_20250930_0_L2A) · [Earth Search collection](https://github.com/Element84/earth-search/blob/main/docs/collections/sentinel-2-l2a.md). The scene provides 10 m bands in EPSG 32755 with `earthsearch:boa_offset_applied=true`. The red crop median was 639 units. Applying the radiometric offset again would bias the result.

[The reflectance converter](../tools/BathurstReflectance.cpp) reads selected tiles, decompresses DEFLATE, reverses horizontal prediction and projects cell centers to WGS 84 / UTM zone 55S. It bilinearly samples B04, B03, B02 and near-infrared B08. `Bathurst.cover` contains a row-major 2048 × 1536 RGBA8 grid covering 20.48 × 15.36 km. RGB stores linear reflectance times 3.5. Alpha stores `(NDVI + 0.2) / 1.2` with `NDVI = (B08 − B04) / (B08 + B04)`. The outer edges blend into field material.

The preprocessed result ships in the repository. Optional `sh tools/geo/sentinel.sh` downloads selected COG ranges, checks hashes, builds the converter with the macOS SDK and compares its output. The application has no runtime dependency on those services.
