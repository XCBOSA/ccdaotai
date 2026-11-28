# 鳌太线 · Aotai Trail

从龙王河谷旧入口出发，过浅溪、沿湿石林径上山、经过火烧坡，走到药棚营地。可玩路线约 **4.087 公里**，不包含鳌太全线。使用 CCD 原生 SDL3 / Metal + CCDUI，运行无需联网。

A hiking game for C Code Develop. Walk about **4.087 km** from the old Longwang Valley trailhead, crossing the creek and Huoshaopo on the way to Yaopeng Camp. It is not the full Aotai route.

## 运行 / Play

1. 在支持 SDL3 自定义 Metal 着色器的新版 C Code Develop 中，从项目外页导入 Git：`https://github.com/XCBOSA/ccdaotai.git`。
2. 打开项目，点运行。左下摇杆走动，屏幕右侧拖动改变视角；右下「沿路前行」切换辅助步行，碰摇杆随时接管。横屏更容易看清河谷。
3. 右上角小地图显示附近步道、当前朝向和接近的地标。Debug 面板可切换第一／第三人称、在 **1×–20×** 之间调节行走速度；默认第三人称和 1×。到药棚营地后可返回起点。

Import the Git URL into a version of C Code Develop that supports custom SDL3 Metal shaders, open the project and press Run. The left stick moves, dragging on the right looks around, and the lower-right button toggles assisted walking without teleporting. The minimap follows your position. The Debug panel switches perspective and adjusts walking speed from 1× to 20×. Landscape is recommended.

## Data and architecture

- `Contents/` is the complete runtime package. No code generator or dependency download runs in CCD.
- The game uses a bounded route corridor and a 32-m distant terrain mesh. The original woods keep their 1-m ground mesh and baked shade; the extension uses the same height data for collisions and a stitched 2-m render mesh. Vegetation is loaded in 32-m tiles near the hiker.
- Past the ford, the woods narrow around a rocky dirt tread, with multi-stem shrubs, exposed roots, bent trunks, overhanging branches and distinct two-sided leaves. Dappled sunlight comes from a static light-depth atlas baked from that same geometry. No extra forest render pass is needed during play.
- Terrain and path are derived from the original hiking web game; the creek width, vegetation, and local terrain details are artistic reconstruction. This game is not a navigation aid.
- Data attribution, source resolution, and license terms are in [Contents/Assets/CREDITS.md](Contents/Assets/CREDITS.md). The OSM-derived path is distributed separately from the game code.

## Developer checks

```sh
clang -std=c11 -O2 -Wall -Wextra -Wpedantic \
  Tests/terrain-smoke.c Contents/mesh.c Contents/valley.c -lm -o /tmp/ccdaotai-terrain-smoke
(cd Contents && /tmp/ccdaotai-terrain-smoke)
```

`tools/bake-valley.mjs` and `tools/bake-extension.mjs` optionally regenerate the runtime data from the original web project. `Tests/CCDAotaiAcceptance.swift` and `tools/make-test-fixture.mjs` enable real touch/launch regression in the CCD host. The game's timing log reports successful SDL drawable submissions (not physical panel refreshes).

After changing terrain, plant placement, or sun direction, regenerate the sun atlas:

```sh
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

## 试玩验收 / Playthrough

在 iPad Pro 13-inch (M5) 模拟器的 CCD 里实际操作摇杆和视角，切换第一／第三人称，
过浅溪，再用 20× 模式经过火烧坡到药棚营地。累计跨过 163 次地块边界，界面显示
`4087 / 4087 m`。在 1814 × 1147 的 Metal drawable 上，133.44 秒内提交 3810 帧，
平均 28.55 FPS，帧间隔 P50／P95／P99 为 20／120／261 ms。首帧约 14.36 秒；
20× 触发新区块时仍有短时波动。这不是设备屏幕的实测刷新率。

The real CCD simulator playthrough includes touch movement and camera controls,
perspective switching, and full route completion in debug fast-walk mode. Average
drawable submission rate was 28.55 FPS; the accelerated forest can still hitch
as new tiles load. Simulator only, not a physical device benchmark.
