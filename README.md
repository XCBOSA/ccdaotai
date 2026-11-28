# 鳌太线 · Aotai Trail

从龙王河谷旧入口出发，过浅溪、沿湿石林径上山，经过火烧坡和药棚营地，走到 **2900 营地**。主线约 **5.581 公里**，沿线水平距离约 **3 公里** 内的地形可以自由探索。使用 CCD 原生 SDL3 / Metal + CCDUI，运行无需联网；不包含鳌太全线。

A hiking game for C Code Develop. The **5.581 km** trail runs from the old Longwang Valley trailhead through the creek, Huoshaopo and Yaopeng Camp to **Camp 2900**. Terrain extends up to **3 km** from the trail. This is not the full Aotai route.

## 运行 / Play

1. 在支持 SDL3 自定义 Metal 着色器的新版 C Code Develop 中，从项目外页导入 Git：`https://github.com/XCBOSA/ccdaotai.git`。
2. 打开项目，点运行。左下摇杆走动，屏幕右侧拖动改变视角；右下「沿路前行」切换辅助步行，碰摇杆随时接管。横屏更容易看清河谷。
3. 轻点小地图打开区域地形图，查看路线、位置、等高线和营地。Debug 可切换第一／第三人称和 **1×–20×** 行走速度。只有通过「Debug → 地图瞬移」才能在地图上选择落点并确认传送，不能传到探索区外。到 2900 营地后仍可自由走动，也可一键回到起点。

Import the Git URL into a version of C Code Develop that supports custom SDL3 Metal shaders, open the project and press Run. The left stick moves, dragging on the right looks around, and the lower-right button toggles assisted walking. Tap the minimap to open the terrain map. Debug switches perspective and sets walking speed from 1× to 20×; only its map can teleport to a confirmed point in the playable area. Landscape is recommended.

## Data and architecture

- `Contents/` is the complete runtime package. No code generator or dependency download runs in CCD.
- The original woods keep their 1-m ground mesh and baked shade. A stitched 2-m mesh follows the trail farther uphill; outside it, the rendered terrain and walking surface come from the same 32-m DEM.
- Vegetation streams in 32-m tiles at four levels of detail. Dense broadleaf crowns use overlapping leaf clusters; conifers have staggered sprays. Bent grass blades, fern fronds, and shrubs fill the forest floor without obscuring the tread or streams. The first tier changes around 57 m from a tile's center, followed by transitions around 103 m and 155 m, with separate enter/leave distances to reduce visible switching. Each tile places pre-baked plant shapes rather than rebuilding their branches and leaves during play.
- On cold loads, visible terrain gets a light vegetation mesh first. The game replaces it with the intended detail level in later frames and avoids streaming distant scenery behind the camera.
- The old white entrance house, the pair of fallen logs at Yaopeng and Camp 2900's sloping clearing and conifer edge are scenic reconstructions. Camp terrain and spring siting are approximate; see the source notes below.
- The hiker uses the original glTF material maps and rig motion: the SDL3 shader blends two sampled bone poses, and the stride advances with distance traveled.
- Terrain and path are derived from the original hiking web game; the creek width, vegetation, and local terrain details are artistic reconstruction. This game is not a navigation aid.
- Data attribution, source resolution, and license terms are in [Contents/Assets/CREDITS.md](Contents/Assets/CREDITS.md). The OSM-derived path is distributed separately from the game code.

## Developer checks

```sh
clang -std=c11 -O2 -Wall -Wextra -Wpedantic \
  Tests/terrain-smoke.c Contents/mesh.c Contents/valley.c -lm -o /tmp/ccdaotai-terrain-smoke
(cd Contents && /tmp/ccdaotai-terrain-smoke)
```

`tools/bake-valley.mjs` and `tools/bake-extension.mjs` optionally regenerate the runtime data from the original web project. To regenerate the hiker, unpack the original GLB's compressed geometry (without changing the rig or animations), then run `blender --background --python tools/bake-hiker-poses.py -- hiker-unpacked.glb Contents/Assets/hiker.lwh`. `Tests/CCDAotaiAcceptance.swift` and `tools/make-test-fixture.mjs` enable real touch/launch regression in the CCD host. The game's timing log reports successful SDL drawable submissions (not physical panel refreshes).

After changing plant shapes, rebuild their library before baking the sun atlas. Changes to terrain, placement, or sun direction also require a new sun atlas:

```sh
clang -std=c11 -O2 -I Contents tools/bake-plants.c Contents/mesh.c Contents/valley.c \
  -lm -o /tmp/ccdaotai-bake-plants
/tmp/ccdaotai-bake-plants Contents/Assets/plants.lwp
clang -std=c11 -O2 -I Contents tools/bake-sun-map.c Contents/mesh.c Contents/valley.c \
  -lm -o /tmp/ccdaotai-bake-sun
(cd Contents && /tmp/ccdaotai-bake-sun Assets/woods-sun.rgba)
```

The current CCD bridge accepts a full texture mip per upload, not partial rows.
Geometry uploads can still be chunked. Meshes drawn only in an occasional shadow
pass may be evicted between those passes; baking the fixed sunlight avoids
re-uploading off-screen forest tiles while walking.

精选预览由 CCD 的精选媒体库托管，不是项目运行依赖。不要把宣传截图放回仓库：
公开主仓和备用镜像都必须允许未登录用户完整克隆，不能靠访问 Git LFS 才能检出工作树。

## 运行验收 / Runtime check

验收脚本在 iPad Pro 13-inch (M5) 模拟器的 CCD 中执行实际触摸操作，检查人物、地图、林下徒步和 2900 营地，并保留运行截图。终端里的帧率是 SDL drawable 提交速率，不等于真机屏幕刷新率；冷区块与稳定段应分开观察。
