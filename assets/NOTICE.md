# Asset sources and attribution

These notices cover the input files, the derived game assets and the corresponding scenery in screenshots and videos. The Apache license for Autódromo does not replace third-party terms. The project includes no extracted assets from other games.

## Photography and surface maps

The following original files come from [Poly Haven](https://polyhaven.com/license) under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/). The shader adjusts the appearance in response to surface orientation, lighting and wear. The three 2K RGBE skies are lighting references photographed outside Bathurst. The engine rotates them, separates the solar disc and adjusts exposure. Sources checked December 11–12, 2026.

- [asphalt_track_diff_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/asphalt_track/asphalt_track_diff_1k.jpg) · [Asphalt Track](https://polyhaven.com/a/asphalt_track) · Dimitrios Savva
- [asphalt_track_nor_gl_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/asphalt_track/asphalt_track_nor_gl_1k.jpg) · [Asphalt Track](https://polyhaven.com/a/asphalt_track) · Dimitrios Savva
- [asphalt_track_rough_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/asphalt_track/asphalt_track_rough_1k.jpg) · [Asphalt Track](https://polyhaven.com/a/asphalt_track) · Dimitrios Savva
- [aerial_asphalt_01_diff_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/aerial_asphalt_01/aerial_asphalt_01_diff_1k.jpg) · [Aerial Asphalt 01](https://polyhaven.com/a/aerial_asphalt_01) · Rob Tuytel
- [aerial_grass_rock_diff_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/aerial_grass_rock/aerial_grass_rock_diff_1k.jpg) · [Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock) · Rob Tuytel
- [sandy_gravel_diff_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/sandy_gravel/sandy_gravel_diff_1k.jpg) · [Sandy Gravel](https://polyhaven.com/a/sandy_gravel) · Charlotte Baglioni
- [gravel_concrete_diff_1k.jpg](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/gravel_concrete/gravel_concrete_diff_1k.jpg) · [Gravel Concrete](https://polyhaven.com/a/gravel_concrete) · Dario Barresi, Charlotte Baglioni
- [kloofendal_38d_partly_cloudy_puresky_2k.hdr](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/kloofendal_38d_partly_cloudy_puresky_2k.hdr) · [Kloofendal 38d Partly Cloudy (Pure Sky)](https://polyhaven.com/a/kloofendal_38d_partly_cloudy_puresky) · Greg Zaal, Jarod Guest
- [Rock Face](https://polyhaven.com/a/rock_face) · Dario Barresi and Greg Zaal · [color](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/rock_face/rock_face_diff_1k.jpg) and [normal map](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/rock_face/rock_face_nor_gl_1k.jpg).
- [Concrete Wall 005](https://polyhaven.com/a/concrete_wall_005) · Dario Barresi and Dimitrios Savva · [color](https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/concrete_wall_005/concrete_wall_005_diff_1k.jpg).
- [Qwantani Late Afternoon (Pure Sky)](https://polyhaven.com/a/qwantani_late_afternoon_puresky) · photography by Greg Zaal and processing by Jarod Guest · [HDR](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/qwantani_late_afternoon_puresky_2k.hdr).
- [Lonely Road Afternoon (Pure Sky)](https://polyhaven.com/a/lonely_road_afternoon_puresky) · photography by Dimitrios Savva and processing by Jarod Guest · [HDR](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/lonely_road_afternoon_puresky_2k.hdr).

## Mount Panorama and Bathurst terrain

Contains data from © State of New South Wales (NSW Department of Customer Service, Spatial Services). Crown copyright. The [Road Segment](https://data.nsw.gov.au/data/dataset/nsw-foundation-spatial-data-framework-transport-road-segment) and [Digital Elevation Model](https://data.nsw.gov.au/data/dataset/nsw-foundation-spatial-data-framework-elevation-and-depth-digital-elevation-model) catalogs credit the Department of Finance, Services and Innovation and specify Creative Commons Attribution. See [Spatial Services terms](https://www.spatial.nsw.gov.au/copyright) and [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

The project retains 27 selected road segments and two elevation crops obtained December 12, 2026. The adapted MountPanorama.bht joins and smooths polylines, projects positions to local meters, limits grade and adjusts course length. Heights are relative and quantized. Bathurst.ambient derives occlusion from the resulting scene. Barriers, camber, widths, buildings, vegetation, branding and lettering are original interpretations. The game has no endorsement or certification from NSW, Bathurst Regional Council or other providers. The model is unsuitable for navigation or real driving.

## Bathurst valley reflectance

Contains modified Copernicus Sentinel data 2025. See the [Copernicus legal notice](https://cds.climate.copernicus.eu/licences/ec-sentinel). Source product S2C_MSIL2A_20250930T000241_N0511_R030_T55HGD_20250930T023913.SAFE, September 30, 2025, via [Element 84 Earth Search](https://earth-search.aws.element84.com/v1/collections/sentinel-2-l2a/items/S2C_55HGD_20250930_0_L2A). The project crops and resamples bands B02, B03, B04 and B08 to derive ground reflectance and NDVI in Bathurst.cover. The game combines this layer with NSW terrain and procedural materials. Individual trees are approximate. The European Union and data providers do not endorse the adaptation.

## Spa-Francorchamps and the Ardennes

Includes modified geographic data from the Service public de Wallonie (SPW), Belgium, used under [Creative Commons Attribution 4.0 International](https://creativecommons.org/licenses/by/4.0/).

- Source : Service public de Wallonie (SPW) – [Orthophotos 2024](https://geoportail.wallonie.be/catalogue/a12b5915-e56e-4827-8e4c-1f774934a2b1.html) (2026-01-15). [Dataset identifier](https://geodata.wallonie.be/id/a12b5915-e56e-4827-8e4c-1f774934a2b1).
- Source : Service public de Wallonie (SPW) – [Relief de la Wallonie - Modèle Numérique de Terrain (MNT) 2021-2022](https://geoportail.wallonie.be/catalogue/a004e570-99d6-4fe5-b83d-49b774409278.html) (2024-01-23). [Dataset identifier](https://geodata.wallonie.be/id/a004e570-99d6-4fe5-b83d-49b774409278).

The project traces and smooths a road centreline, resamples bare-earth elevations, scales horizontal distances, filters terrain contours and derives a local vegetation-density estimate. The adaptations include the numerical inputs under tools/geo/spa, Spa.bht and the sky visibility in Spa.ambient. Trackside structures, barriers, widths, camber, kerbs, foliage and signs are original approximations. No SPW photograph is used as a game texture. This independent interpretation is unsuitable for navigation or real driving. Neither the data providers nor the circuit endorse the game.
