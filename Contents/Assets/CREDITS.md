# Dragon valley data and assets

## Terrain

Produced using Copernicus WorldDEM-30 © DLR e.V. 2010–2014 and
© Airbus Defence and Space GmbH 2014–2018 provided under COPERNICUS
by the European Union and ESA; all rights reserved.

- [Copernicus DEM product and attribution](https://doi.org/10.5270/ESA-c5d3d65)
- [COP-DEM-GLO-30-F data license](https://documentation.dataspace.copernicus.eu/APIs/SentinelHub/Data/DEM/resources/license/License-COPDEM-30.pdf)

The original DEM data were reprojected, cropped, resampled and quantized, then modified for the
walkable scene. The one-metre game mesh does not imply one-metre survey accuracy. See
`valley-provenance.json` for reproducible source and runtime data hashes. The licensor and
organizations providing Copernicus data are not responsible for this game's terrain or its use.

## Trail

© [OpenStreetMap contributors](https://www.openstreetmap.org/copyright).
The OSM-derived route points in `valley-path.txt` and `route-extension.lwx`
are available under the
[Open Data Commons Open Database License (ODbL) 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The files also carry derived elevation and a photo-inspired in-game creek
(not an OpenStreetMap river survey); elevation attribution is above.
The first 370 metres are stored as plain text. The extension stores five
little-endian float32 values per point: local x, z, elevation, trail width and
distance in metres. Read the point count at byte 4 and the points from byte 16.
The original track fingerprint is in `valley-provenance.json`. The extension
uses original web route chainages 3955.92–8042.76 m; Huoshaopo is at 7650.78 m
on that route. `tools/bake-extension.mjs` verifies the upstream fingerprint
and source elevation tile checksums before resampling.

| Runtime data | SHA-256 |
| --- | --- |
| `route-extension.lwx` | `cd303c5f59d8185588601ae65533d961b09a1b83559f44f77bd8b834eaa28c09` |
| `route-ridges.lwg` | `2c3a33965433f165c3f3c80034a9410517bda8f5e81cff262c3115e8ea208ec4` |

## Art

Trees, rocks, lighting, water, and sky use procedural geometry and shaders.
The woods atlas uses CC0 materials already shipped by the original web project:

- [Forest Ground 06](https://polyhaven.com/a/forest_ground_06) and [Grass Ground](https://polyhaven.com/a/grass_ground), Charlotte Baglioni / Poly Haven.
- [Rock Ground 02](https://polyhaven.com/a/rock_ground_02), Poly Haven.
- Bark material from [Fir Tree 01](https://polyhaven.com/a/fir_tree_01), Poly Haven; extracted by the web project's Penjing material pipeline. Only bark color is reused, not a tree model.

The four diffuse textures are resampled and packed by `tools/bake-woods-materials.mjs`.
The user's woodland reference photo is not bundled or used as a game texture.

### Hiker

`hiker.lwh` is a reduced and reposed version of the original Aotai web game's
`hiker-preview.glb` (SHA-256 `b93a1d506f5e9e7029ec074d95c0ddb26dbd0f518dc6ae1c6969d633c0897709`).
`tools/bake-hiker.py` decimates the posed geometry and transfers diffuse colors
to its vertices. The pack is original to the Aotai web project. Walking motion in
CCD is procedural; the source character's idle pose includes retargeted CC0 motion.

- Mesh, rig, eyes, hair and skin: [MakeHuman Community](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html), CC0.
- Hooded top: [Elvaerwyn](https://static.makehumancommunity.org/assets/assetpacks/shirts02.html), CC BY.
- Trousers and boots: [Mindfront trousers](https://static.makehumancommunity.org/assets/assetpacks/pants02.html) and [Mindfront boots](https://static.makehumancommunity.org/assets/assetpacks/shoes03.html), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
- Fabric maps: [Rico Cilliers / colormass, Bi Stretch](https://polyhaven.com/a/bi_stretch), CC0.
- Idle pose source: [Quaternius' Universal Animation Library](https://quaternius.itch.io/universal-animation-library), CC0.
