# 龙王河谷 · Longwang Valley

龙王河谷的一段第一人称徒步短篇。旧入口出发，过浅溪，到林下上坡的路标为止，约 **370 米**。这是 CCD 原生 SDL3 / Metal + CCDUI 项目，不是网页容器；运行无需联网。暂不包含鳌太全线。

A first-person hiking vignette for C Code Develop: start at the old trailhead, cross the creek and follow the wooded ascent to the end marker. The playable section is about **370 metres**.

## 运行 / Play

1. 在支持 SDL3 自定义 Metal 着色器的新版 C Code Develop 中，从项目外页导入 Git：`https://github.com/XCBOSA/ccdaotai.git`。
2. 打开项目，点运行。左下摇杆走动，屏幕右侧拖动改变视角；右下「沿路前行」切换辅助步行，碰摇杆随时接管。横屏更容易看清河谷。
3. 上方显示路段、路线进度和近几秒的提交帧率。到终点后可返回起点。

Import the Git URL into a version of C Code Develop that supports custom SDL3 Metal shaders, open the project and press Run. The left stick moves, dragging on the right looks around, and the lower-right button toggles assisted walking without teleporting. Landscape is recommended.

## Data and architecture

- `Contents/` is the complete runtime package. No code generator or dependency download runs in CCD.
- The game uses a bounded route corridor, a 1-m reconstructed local mesh and a 32-m distant terrain mesh. They share an edge. The terrain and vegetation are generated at startup and then kept in immutable indexed buffers, with 32-m tile bounds used to cull unseen draws. Walking does not regenerate geometry.
- Past the ford, the woods narrow around a rocky dirt tread, with multi-stem shrubs, exposed roots, bent trunks, overhanging branches and distinct two-sided leaves. Dappled sunlight comes from a static light-depth atlas baked from that same geometry. No extra forest render pass is needed during play.
- Terrain and path are derived from the original hiking web game; the creek width, vegetation, and local terrain details are artistic reconstruction. This game is not a navigation aid.
- Data attribution, source resolution, and license terms are in [Contents/Assets/CREDITS.md](Contents/Assets/CREDITS.md). The OSM-derived path is distributed separately from the game code.

## Developer checks

```sh
clang -std=c11 -O2 -Wall -Wextra -Wpedantic \
  Tests/terrain-smoke.c Contents/mesh.c Contents/valley.c -lm -o /tmp/ccdaotai-terrain-smoke
(cd Contents && /tmp/ccdaotai-terrain-smoke)
```

`tools/bake-valley.mjs` optionally regenerates the runtime data from the original web project. `Tests/CCDAotaiAcceptance.swift` and `tools/make-test-fixture.mjs` enable real touch/launch regression in the CCD host. The game's timing log reports successful SDL drawable submissions (not physical panel refreshes).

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

## 试玩验收 / Playthrough

在 iPad Pro 13-inch (M5) 模拟器里的 CCD 6.0.0 中，实际操作摇杆和视角、过溪并沿路完成试玩。手动控制后使用了沿路前行辅助，实际移动 **368.5 m**，跨过 **14 次** 32 m 地块边界；HUD 到达 **370 / 370 m**。1814 × 1147 的 Metal drawable 上，101.31 秒内成功提交 4,799 帧，平均 **47.36 FPS**；帧间隔 P50 / P95 / P99 为 **19 / 24 / 68 ms**，本次游戏首帧约 **21.0 秒**。这是一次模拟器测量，包含长帧，不代表实机表现。

精选素材来自这次运行的原始屏幕截图，位于 `Showcase/`，以像素相同的无损 WebP 通过 Git LFS 分发，不裁切、不缩放，不是项目运行依赖。
