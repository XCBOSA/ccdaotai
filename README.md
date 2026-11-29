# 鳌太线 · Aotai Trail

从龙王河谷旧入口出发，过浅溪、沿湿石林径上山，经过火烧坡、药棚和 2900 营地，上鳌山，穿过南天门、九层石海和东跑马梁，走到 **大爷海**。游戏主线约 **51.46 公里**，沿线水平距离约 **3 公里** 内的地形可以自由探索。使用 CCD 原生 SDL3 / Metal + CCDUI，运行无需联网；本段不是鳌太全线，也不是现实导航。

A hiking game for C Code Develop. The **51.46 km** main trail goes from the old Longwang Valley trailhead to **Dayehai Lake**, crossing shaded woods, camps, exposed ridges and alpine scree. Terrain extends up to **3 km** from the trail. This is neither the full Aotai route nor a navigation aid.

## 运行 / Play

1. 在支持 SDL3 自定义 Metal 着色器的新版 C Code Develop 中，从项目外页导入 Git：`https://github.com/XCBOSA/ccdaotai.git`。
2. 打开项目，点运行。左下摇杆走动，屏幕右侧拖动改变视角；右下「沿路前行」切换辅助步行，碰摇杆随时接管。横屏更容易看清河谷。
3. 轻点小地图打开地形图：用双指或按钮缩放，放大后拖动平移，轻点全线景点或自定义位置计算路线。蓝线是当前导航，不能安全直达的标点只会导航到附近步道。用「全线」回到总览，用「定位」回到脚下。
4. 左上里程下方显示脚下地形的实时海拔（米）。正常徒步时自动保存位置、视角和路线进度；同一个项目下次运行从存档处继续。Debug 瞬移或加速不会覆盖正常存档。
5. 地图的「2800 支线」列出北坡白云峡和南坡核桃坪，和主线一样开放沿线周边约 3 公里。白云峡是困难支线，在断崖边需要点「使用绳索」，涉水时行走减速。核桃坪的林场岩洞可进入，但须原路返回。北坡为基于真实地形的游戏路线，不是实测步道；瀑布、绳索和洞口是景观重建。只有「Debug → 地图瞬移」可瞬移，Debug 也可切换视角与 **1×–20×** 步速。游戏不能用于实地导航。

Import the Git URL into a version of C Code Develop that supports custom SDL3 Metal shaders, open the project and press Run. The left stick moves, dragging on the right looks around, and the lower-right button toggles assisted walking. Tap the minimap to open the terrain map. Debug switches perspective and sets walking speed from 1× to 20×; only its map can teleport to a confirmed point in the playable area. Landscape is recommended.

Zoom with buttons or a pinch, pan once zoomed, and tap a landmark or place a custom pin to route along the trail network. A pin off the safe tread may only receive directions to the nearest accessible trail. The “2800 支线” shortcut shows White Cloud Gorge and Walnut Terrace. The northern tread is fictional; the contours use the same real terrain data as the game. Both waterfall viewpoints are reconstructed, not surveyed locations.

The upper-left HUD shows the ground elevation in metres below the distance readout. Normal hikes automatically save your location, viewpoint and route progress in the project. Debug teleports and accelerated runs leave that checkpoint intact.

## Data and architecture

- `Contents/` is the complete runtime package. No code generator or dependency download runs in CCD.
- The original woods keep their 1-m ground mesh and baked shade. Beyond Camp 2900, 32 m DEM sectors stream around the walker; nearby sectors replace matching coarse terrain with a 2 m trail mesh. Collision samples the same baked height data independently of GPU residency.
- Upper-route vegetation uses the original regional ecology and scree masks. Site geometry is packed and uploaded on approach, independently of the core terrain. The trail includes both glacier lakes, the two navigation structures, the Yaowang shrine, and the Dayehai shoreline huts. See the [photo and acceptance ledger](Docs/Dayehai-photo-acceptance.md) for appearance and evidence limits.
- A terrain-derived panorama provides the two lakes' reflected ridges in the ordinary Metal draw; the shader animates water normals and evaluates sky reflections without submitting a second world pass. The panorama is scenery data, not a screenshot or reference photo.
- High ridges look down on a drifting, world-space cloud layer. Terrain above it still occludes the clouds, and low routes avoid the thick deck rather than gaining a uniform white overlay.
- Vegetation streams in 32-m tiles at four levels of detail. Dense broadleaf crowns use overlapping leaf clusters; conifers have staggered sprays. Bent grass blades, fern fronds, and shrubs fill the forest floor without obscuring the tread or streams. The first tier changes around 57 m from a tile's center, followed by transitions around 103 m and 155 m, with separate enter/leave distances to reduce visible switching. Each tile places pre-baked plant shapes rather than rebuilding their branches and leaves during play.
- On cold loads, visible terrain gets a light vegetation mesh first. The game replaces it with the intended detail level in later frames and avoids streaming distant scenery behind the camera.
- The old white entrance house, the pair of fallen logs at Yaopeng and Camp 2900's sloping clearing and conifer edge are scenic reconstructions. Camp terrain and spring siting are approximate; see the source notes below.
- The hiker uses the original glTF material maps and rig motion: the SDL3 shader blends two sampled bone poses, and the stride advances with distance traveled.
- Terrain and path are derived from the original hiking web game; the creek width, vegetation, and local terrain details are artistic reconstruction. This game is not a navigation aid.
- Data attribution, source resolution, and license terms are in [Contents/Assets/CREDITS.md](Contents/Assets/CREDITS.md). The OSM-derived path is distributed separately from the game code.

The trail keeps advancing when you drag the camera during assisted walking.
The map pans during a drag; new CCD hosts also update zoom during a pinch.
On older CCD hosts, the same project pans live and applies the pinch zoom on release.

## Developer checks

```sh
clang -std=c11 -O2 -Wall -Wextra -Wpedantic \
  Tests/terrain-smoke.c Contents/mesh.c Contents/valley.c -lm -o /tmp/ccdaotai-terrain-smoke
(cd Contents && /tmp/ccdaotai-terrain-smoke)
```

`tools/bake-valley.mjs`, `tools/bake-extension.mjs` and `tools/bake-dayehai.mjs` regenerate the terrain and scenery from the original web project, in that order. Run `tools/bake-aotai-rock.mjs` for the upper granite atlas. To regenerate the hiker, unpack the original GLB's compressed geometry (without changing the rig or animations), then run `blender --background --python tools/bake-hiker-poses.py -- hiker-unpacked.glb Contents/Assets/hiker.lwh`. `Tests/CCDAotaiAcceptance.swift` and `tools/make-test-fixture.mjs` exercise real touch and launch in CCD. The displayed FPS measures SDL drawable submissions, not physical panel refreshes.

After re-baking the mainline, run `tools/bake-branches.py` with the original terrain project and the reviewed OSM extracts. Sources, versions and the changed archive checksums are in [branch provenance](Contents/Assets/aotai-branches-provenance.json). The branch bake extends the coarse terrain southward without resampling existing rows and regenerates the close-ground patches and river channels used exclusively by the new routes.

After changing plant shapes, rebuild their library before baking the sun atlas. Changes to terrain, placement, or sun direction also require a new sun atlas:

```sh
clang -std=c11 -O2 -I Contents tools/bake-plants.c Contents/mesh.c Contents/valley.c \
  -lm -o /tmp/ccdaotai-bake-plants
/tmp/ccdaotai-bake-plants Contents/Assets/plants.lwp
clang -std=c11 -O2 -I Contents tools/bake-sun-map.c Contents/mesh.c Contents/valley.c \
  -lm -o /tmp/ccdaotai-bake-sun
(cd Contents && /tmp/ccdaotai-bake-sun Assets/woods-sun.rgba)
```

When changing the two alpine basins, rebuild the terrain/landmark packs first, then the reflection atlas:

```sh
clang -std=c11 -O3 -I Contents tools/bake-lake-reflections.c Contents/valley.c +  -lm -o /tmp/ccdaotai-bake-reflections
(cd Contents && /tmp/ccdaotai-bake-reflections Assets/aotai-lake-reflections.rgba)
```

The current CCD bridge accepts a full texture mip per upload, not partial rows.
Geometry uploads can still be chunked. Meshes drawn only in an occasional shadow
pass may be evicted between those passes; baking the fixed sunlight avoids
re-uploading off-screen forest tiles while walking.

精选预览由 CCD 的精选媒体库托管，不是项目运行依赖。不要把宣传截图放回仓库：
公开主仓和备用镜像都必须允许未登录用户完整克隆，不能靠访问 Git LFS 才能检出工作树。

## 运行验收 / Runtime check

验收脚本在 iPad Pro 13-inch (M5) 模拟器的 CCD 中执行实际触摸操作，检查人物、地图、林下徒步和 2900 营地，并保留运行截图。终端里的帧率是 SDL drawable 提交速率，不等于真机屏幕刷新率；冷区块与稳定段应分开观察。
