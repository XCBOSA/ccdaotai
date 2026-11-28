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
The OSM-derived local route in `valley-path.txt` is available under the
[Open Data Commons Open Database License (ODbL) 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The database includes a photo-inspired, in-game creek (not an OpenStreetMap river survey).
The assets include the route database itself in plain text; the original project's exported
centreline fingerprint is preserved in the provenance record.

## Art

Trees, rocks, lighting, water, and sky use procedural geometry and shaders.
The woods atlas uses CC0 materials already shipped by the original web project:

- [Forest Ground 06](https://polyhaven.com/a/forest_ground_06) and [Grass Ground](https://polyhaven.com/a/grass_ground), Charlotte Baglioni / Poly Haven.
- [Rock Ground 02](https://polyhaven.com/a/rock_ground_02), Poly Haven.
- Bark material from [Fir Tree 01](https://polyhaven.com/a/fir_tree_01), Poly Haven; extracted by the web project's Penjing material pipeline. Only bark color is reused, not a tree model.

The four diffuse textures are resampled and packed by `tools/bake-woods-materials.mjs`.
The user's woodland reference photo is not bundled or used as a game texture.
