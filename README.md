# 2DTileMap Game

一个使用现代 C++ 开发的 2D 等距视角僵尸生存游戏。

玩家需要在开放区域中搜集物资、对抗感染者、建立基地并维持生存；支持单机与服务器权威联机，内容层使用 JSON + Lua / Python 脚本扩展。

## 项目特性

### 生存与探索

- 2D 等距视角，支持镜头跟随、世界地图、区域指引与多分辨率 HUD。
- 饥饿、口渴、疲劳、睡眠、体温、潮湿、伤口、流血、疼痛与感染系统。
- 近战、重击、格挡、弹反、闪避、远程武器、投掷、潜行与背刺。
- 昼夜、天气、火焰蔓延、燃烧、动物行为与尸群威胁。
- 大地图、多个兴趣点、任务链、随机世界事件、聚落与 NPC 日程。
- 室内等距可见性：按格剖切、方向墙体裁切、窗口扒看、屋顶归属、室外建筑遮挡与树冠压平。

### 基地与生产

- 建造木墙、木门、木地板、木箱、工作台、篝火、床、雨水收集器、泛光灯与电网。
- 拆建、维修、结构归属与多人协作。
- 农业、烹饪、食物保鲜、动物狩猎与资源采集。
- 储物、交易、捕兽夹/绊线警报/燃油陷阱布防、发电机供电与基地防御；陷阱有次数/冷却、拆除返还与 HUD 状态。
- 载具驾驶、载具耐久、维修、加油、后备箱与多人载具。

### 联机与扩展

- 专用服务器架构，移动、战斗、拾取、制作、建造与交易由服务器权威结算。
- 玩家档案、断线重连、服务器重启恢复与存档版本兼容。
- 内容驱动的物品、配方、建造、战利品、POI、任务、聚落、同伴、载具改装和陷阱。
- Lua / Python 双脚本后端，支持 `Mod.Data`、`Json`、`require` 与内容热重载。
- 可选 mod 内容包，支持内容指纹与客户端/服务器一致性校验。

## 技术栈

- C++20
- GLFW + bgfx
- Bullet Physics
- EnTT（ECS）
- Lua 5.4 + sol2；可选 Python 后端
- CMake + Ninja + vcpkg
- SQLite（存档元数据）

## 快速开始

### 环境要求

| 组件 | 说明 |
|---|---|
| Windows 10/11 x64 | 当前主要开发和验证平台 |
| Visual Studio 2022 | 安装“使用 C++ 的桌面开发”工作负载 |
| CMake 3.24+ | 建议加入 `PATH` |
| Ninja | 建议加入 `PATH` |
| Git | 任意较新版本 |
| vcpkg | 设置环境变量 `VCPKG_ROOT` 指向 vcpkg 根目录 |

首次配置前，在 PowerShell 中确认工具链可用：

```powershell
cmake --version
ninja --version
git --version
$env:VCPKG_ROOT
```

如果 `VCPKG_ROOT` 为空，请先设置到本机 vcpkg 仓库根目录：

```powershell
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", "C:\dev\vcpkg", "User")
$env:VCPKG_ROOT = "C:\dev\vcpkg"
```

### 构建 Debug

```powershell
.\tools\dev.ps1 cmake --preset x64-debug
.\tools\dev.ps1 cmake --build --preset x64-debug --target ZomboidLike -j 12
.\build\x64-debug\ZomboidLike.exe
```

首次配置会下载并编译 vcpkg 依赖，耗时会明显长于后续构建。

### 构建 Release

```powershell
.\tools\dev.ps1 cmake --preset x64-release
.\tools\dev.ps1 cmake --build --preset x64-release --target ZomboidLike -j 12
.\build\x64-release\ZomboidLike.exe
```

实际游玩或进行性能验证时建议使用 Release；Debug 构建未优化，敌人较多时帧率会明显下降。

### 运行测试

```powershell
.\tools\dev.ps1 cmake --build --preset x64-release --target ZomboidLikeTests -j 12
.\build\x64-release\ZomboidLikeTests.exe --no-skip
```

Python 数据测试（如已安装 Python 3）：

```powershell
py -3 -m unittest discover -s tools/tests -p "test_*.py"
```

## 联机

先启动服务器：

```powershell
.\build\x64-release\ZomboidLike.exe --server
```

再启动客户端。同一台机器运行多个客户端时，每个客户端必须使用不同的 `net.playerIdentity`：

```powershell
.\build\x64-release\ZomboidLike.exe --net.mode=client --game.startState=world --net.playerIdentity=alice --net.playerName=Alice
.\build\x64-release\ZomboidLike.exe --net.mode=client --game.startState=world --net.playerIdentity=bob --net.playerName=Bob
```

服务器与客户端需使用一致的游戏内容与 mod；内容指纹不一致时会在握手阶段拒绝连接。

## 常用操作

| 操作 | 默认按键 |
|---|---|
| 移动 | `W` `A` `S` `D` |
| 轻击 / 重击 | `Space` / `Left Shift` |
| 格挡 / 闪避 | 按住 `Left Ctrl` / `Z` |
| 远程攻击 / 投掷 | `V` |
| 潜行 | `N` |
| 交互 / 拾取 / 布防或解除陷阱 | `E` |
| 打开背包 | `I` |
| 建造模式 / 放置陷阱 | `B` + 鼠标左键 |
| 拆除陷阱 | `X`（建造模式） |
| 角色面板 | `C` |
| 世界地图 | `M` |
| 手电/提灯开关 | `U` |
| 切换任务焦点 | `L` |
| 快速存档 | `F12` |
| 联机聊天 | `Enter` |

按键可在配置中调整；具体玩法提示会随当前装备、目标与界面状态变化。

## 室内可见性配置

以下键位于 `config/game.json` 的 `render` 下，进入世界时读取一次，修改后需重进世界：

| 键 | 默认 | 说明 |
|---|---|---|
| `roomCutaway` | `true` | 室内剖切总开关 |
| `cutawayPerSquare` | `true` | 按格剖切；`false` 回退房间级 |
| `cutawayLockMs` | `750` | 每格剖切状态锁 |
| `cutawayTrimMode` | `"edges"` | 墙裁切方式：`edges` / `ratio` |
| `buildingOcclusion` | `true` | 室外建筑遮挡 |
| `occluderBuildingsMax` | `8` | 每帧最多遮挡建筑数 |
| `occluderLockMs` | `750` | 建筑阻挡进入/退出迟滞 |
| `windowPeek` | `true` | 窗外朝窗扒看 |
| `windowPeekRange` | `0.9` | 扒看距离（格） |
| `roofCull` | `true` | 屋顶按建筑归属隐藏 |
| `foliageFlatten` | `true` | 树/高草遮挡时压平、淡化 |
| `foliageAlpha` | `0.4` | 植被压平后的 alpha 上限 |
| `foliageKeepRatio` | `0.55` | 植被压平后保留高度比例 |
| `lighting` | `true` | 昼夜/室内光照总开关 |
| `lightingGlows` | `true` | 局部光斑开关；`false` 时只保留环境暗度（低配回退） |
| `lightingOutdoorNightAlpha` | `0.58` | 室外午夜暗度 |
| `lightingIndoorNightAlpha` | `0.74` | 室内午夜暗度 |
| `lightingIndoorDayAlpha` | `0.12` | 室内白天暗度 |
| `lightingMaxLights` | `32` | 候选光源上限（实际绘制最多 24） |
| `lightingGlowScale` | `1.0` | 局部光斑半径缩放 |
| `lightOcclusion` | `true` | 墙/窗格级可见性；墙截断、窗按 h/v 朝向透光 |
| `lightWindowTransmission` | `0.72` | 穿过每个窗格后的基础光强（仅法线方向） |
| `lightWindowSillThickness` | `0.12` | 窗台厚度：收窄窗光、增加起点偏移并轻微衰减 |
| `lightWindowCurtainThickness` | `0.25` | 窗帘厚度：衰减穿窗光与独立窗光斑 |
| `lightWindowPatchRadius` | `4.5` | 独立窗光斑半径（格） |
| `lightWindowPatchIntensity` | `0.80` | 独立窗光斑强度 |
| `lightWindowPatchConeDegrees` | `110` | 独立窗光斑锥角（度） |
| `lightRayCount` | `48` | 每光源可见性射线数（8–128） |
| `flashlightConeDegrees` | `55` | 手电前向锥角（度） |
| `lightingDebug` | `false` | 光照统计日志（P50/P95/max、候选/绘制/预算） |
| `fogOfWar` | `true` | 逐格视野/记忆雾；`false` 回退 T9 视图 |
| `fogConeDot` | `0.20` | 白天视野锥最小前向点积；夜间按 PZ 行为收窄 |
| `weatherFog` | `true` | PZ `ImprovedFog` 风格天气雾视觉总开关 |
| `weatherFogAlpha` | `0.38` | 天气雾基础 alpha 缩放 |
| `weatherFogIndoorScale` | `0.18` | T12 回退路径室内衰减；逐像素 T30 改由 alphaCircle 室内档处理 |
| `weatherFogBands` | `10` | 每层天气雾带数量（1–24） |
| `weatherFogPuffs` | `24` | 每层噪声雾团数量（0–32） |
| `weatherFogClearRadius` | `0.10` | T12 回退路径近身清雾半径 |
| `weatherFogClearFeather` | `0.18` | T12 回退路径近身清雾过渡宽度 |
| `weatherFogCircleAlpha` | `0.10` | 逐像素雾玩家中心 alpha 地板（PZ alphaCircle） |
| `weatherFogCircleRadius` | `2.50` | 逐像素雾 PZ alphaCircle 半径倍率 |
| `weatherFogBorderTop` | `0.38` | 高质量档行段顶部软边高度；低质量固定 0.32 |
| `weatherFogBorderBottom` | `0.24` | 高质量档行段底部软边高度；低质量固定 0.32 |
| `weatherFogBorderSidePixels` | `64` | 行段左右软边宽度（像素，PZ `32*TileScale`，0–256） |
| `weatherFogDriftSpeed` | `0.18` | 天气雾漂移速度（0–2） |
| `weatherFogPerPixel` | `true` | 逐行室外段 + 逐像素体积雾；`false` 回退 T12 雾团 |
| `weatherFogHighQuality` | `true` | PZ FogQuality 0 高质量档；`false` 使用 PZ 非高质量 alpha 圆、0.32 边界、隔行和上层 alpha 1.0（T31 楼层层语义） |
| `weatherFogRowStep` | `1` | 可见等距行扫描步长（1–4） |
| `weatherFogRowAlpha` | `1.00` | 室外行段逐像素 alpha 缩放（T37 对齐 PZ 行 alpha 基线；可从 0.02 调回 0.20 做 A/B） |
| `weatherFogRowHeight` | `96` | 室外行段屏幕高度（像素；T29 对齐 PZ 行高基准） |
| `cutawayDebug` | `false` | 输出剖切重算候选/射线/耗时摘要 |

排障时可单独关闭 `roomCutaway`、`buildingOcclusion`、`windowPeek`、`roofCull` 或 `foliageFlatten` 回退；这些只影响客户端绘制，不改碰撞、存档或联机复制字段。

## 黑暗感知配置

以下键位于 `config/game.json` 的 `perception` 下，影响僵尸视觉发现距离；`render.lighting=false` 只关闭视觉暗度/光斑，不关闭这些玩法规则：

| 键 | 默认 | 说明 |
|---|---|---|
| `outdoorNightSightScale` | `0.60` | 室外深夜僵尸视距倍率 |
| `indoorNightSightScale` | `0.52` | 室内深夜僵尸视距倍率 |
| `lightExposureBonus` | `0.55` | 强光暴露把夜间视距拉回的比例 |
| `handheldExposure` | `0.90` | 手电/提灯暴露强度 |
| `fireExposure` | `0.85` | 明火暴露强度 |
| `floodlightExposure` | `0.70` | 泛光灯暴露强度 |
| `vehicleExposure` | `0.60` | 车灯暴露强度 |
| `vehicleLightRadius` | `5.0` | 车灯玩法照明半径（格） |

潜行可视倍率、夜间黑暗和光源暴露按乘法叠加；近距全向感知不受这些倍率影响。

## 项目结构

```text
src/        游戏运行时、状态、服务器、网络、存档、ECS、AI 与 UI
assets/     地图、物品、配方、UI、音频与占位资源
config/     游戏主配置
mods/       示例 mod 与内容扩展
tests/      C++ 自动化测试
tools/      地图生成、数据处理与开发辅助脚本
docs/       架构、开发规范、内容格式与开发日志
```

构建产物写入 `build/`，运行时存档写入 `saves/`，两者默认不纳入版本控制。

## 文档

- [架构总览](docs/00-架构总览.md)
- [里程碑与任务清单](docs/01-里程碑与任务清单.md)
- [技术选型与开发规范](docs/02-技术选型与开发规范.md)
- [Mod 开发指南](docs/modding.md)
- [地图格式](docs/mapformat.md)
- [Tiled 地图导入](docs/tiled-import.md)
- [M38 垂直世界 2.0 规划](docs/26-M38垂直世界2.0.md)
- [M39 渲染深度对齐 2.0 规划](docs/27-M39渲染深度对齐.md)
- [开发日志](docs/devlog.md)

## 开发状态

项目仍在持续开发中。核心生存、战斗、建造、联机、存档与内容扩展链路已经可运行，后续继续补充内容、表现、平衡与平台适配。

M34 潜行、投掷与陷阱的代码和自动回归已完成；15–30 分钟自然玩法流程、陷阱触发/火焰/背刺/读档和双客户端服务器重启仍待人工验收。

M36 室内可见性（按格剖切、方向墙裁切、窗外扒看、屋顶归属、室外建筑遮挡、树冠压平）自动化已完成：Release/Debug 全量 **1178/1178**、Python **127/127**、双客户端冒烟通过；室内重算 P95 **0.111ms**，500 人口村庄巡航 FPS 中位 **60**。1280 十张验收截图、1920 抽检与用户实机确认仍待人工。

M37 光照与黑暗 2.0 自动化验收及代码复核完成（Release 1231/1231、Debug M37 定向 54/54、Python 127/127；Debug 全量网络时序 flake 见 docs/25）：T1 昼夜/室内暗度、T2 火源/泛光灯/车灯局部光斑、T3 手电/提灯与联机权威耗电、T4 黑暗感知/光源暴露/潜行叠乘、T5 性能/回退/双客户端、T6 真实光源组合与 1280/1920 截图、T7 墙/窗格级透光与锥形手电、T8 `window_h/window_v` 窗向入射边、T9 窗台/窗帘厚度与独立窗光斑、T10 逐格视野/记忆雾与光照层级修正（5×5 平滑 + 四角插值消除黑色格块边缘）、T11 PZ `ImprovedFog` 风格天气雾（T31 改为 zLayer 地面单层）、T12 程序化噪声雾团/四角渐变/近身清雾、T13 逐行室外分段/逐像素雾、T14 PZ 雾色/风角/风强对齐、T15 PZ alphaCircle/alphaBorders 边界、T16 PZ highQuality 档位、T17 PZ 32px 行段侧边、T18 PZ 低画质行步/边界/层 alpha、T19 PZ 载具 alpha 圆、T20 PZ 2D 三通道噪声/alpha 曲线、T21 PZ 逐行边界偏移/A 通道噪声、T22 PZ fcoord 屏幕空间 UV/三通道风偏移、T23 PZ scalingX/Y 累计风缩放、T24 PZ NoiseTexture 纹理采样、T25 PZ 雷暴 alpha 圆 0.6、T26 PZ alphaCircle 玩家屏幕中心、T27 PZ fogIntensity 平滑、T28 PZ 更新 tick/0.8 倍率、T29 PZ 96px 行高基准、T30 PZ 室内逐像素 baseAlpha、T31 PZ zLayer 层 alpha/地面单层、T32 PZ alphaBorders 边界 min 合成、T33 PZ 行 alpha 无屏幕行权重、T34 PZ 行矩形水平边界、T35 PZ 雾色直接使用、T36 PZ `renderRowsBehind` 行间绘制顺序、T37 PZ 行 alpha 默认对齐、T38 PZ 空块/未加载格室外语义；复核修正视觉开关与光源耗电解耦、设置页 U 改键与 15 项布局，并在 `lighting=false/glows=false` 下实测 U 开启后电量 0.9942→0.9630、HUD 96%。用户实机观感与同距离感知差异待确认（证据 `build/m37_t6_shots/`、`build/m37_review_verify/`、`build/m37_window_light/`、`build/m37_window_occlusion/`、`build/m37_fov_smooth/`、`build/m37_weather_fog_rows/`、`build/m37_weather_fog_climate/`、`build/m37_weather_fog_climate_full/`、`build/m37_weather_fog_alpha_borders/`、`build/m37_weather_fog_quality/`、`build/m37_weather_fog_border_pixels/`、`build/m37_weather_fog_quality_t18/`、`build/m37_weather_fog_vehicle_t19/`、`build/m37_weather_fog_pz_noise_t20/`、`build/m37_weather_fog_row_offset_t21/`、`build/m37_weather_fog_screen_uv_t22/`、`build/m37_weather_fog_wind_scaling_t23/`、`build/m37_weather_fog_noise_texture_t24/`、`build/m37_weather_fog_storm_t25/`、`build/m37_weather_fog_circle_center_t26/`、`build/m37_weather_fog_intensity_t27/`、`build/m37_weather_fog_update_t28/`、`build/m37_weather_fog_row_height_t29/`、`build/m37_weather_fog_indoor_t30/`、`build/m37_weather_fog_layer_t31/`、`build/m37_weather_fog_border_min_t32/`、`build/m37_weather_fog_row_weight_t33/`、`build/m37_weather_fog_row_rect_t34/`、`build/m37_weather_fog_color_t35/`、`build/m37_weather_fog_interleave_t36/`、`build/m37_weather_fog_default_alpha_t37/`、`build/m37_weather_fog_empty_square_t38/`、`build/m37_weather_fog/`、`build/m37_weather_fog_normal/`）。手电/提灯占主手，按 `U` 开关（设置页可改键）；空手按 `U` 会自动从背包取第一件光源。手电筒/提灯分别由房屋工具柜/村庄储物柜必出，也可用 `craft_flashlight` 制作。低配可设 `render.lightingGlows=false` 只保留环境暗度，或用 `render.lighting=false` 完全回退 M36 视觉；关闭视觉不影响手电耗电与黑暗感知玩法。`render.fogOfWar=false` 可关闭逐格视野雾，`render.weatherFog=false` 可关闭天气雾；高保真雾可通过 `render.weatherFogPuffs`（默认 24）、`render.weatherFogClearRadius`（0.10）和 `render.weatherFogClearFeather`（0.18）调整雾团密度与近身清雾范围。T13 默认 `weatherFogPerPixel=true`、`weatherFogRowStep=1`、`weatherFogRowAlpha=1.0`（T37 对齐 PZ 行 alpha）、`weatherFogRowHeight=96`（T29 对齐 T13 helper 的 PZ 96px 行高基准）：按可见等距行只绘制室外段，shader 初版每像素做多深度噪声体积近似，T22 已改为 PZ `fcoord` 屏幕空间单次三通道采样，室内格不生成雾段；设为 `false` 回退 T12 雾团。T30 对齐 PZ 室内语义：逐像素雾不再乘 `weatherFogIndoorScale`，室内只由 alphaCircle 的 `0/1.25` 清雾；该配置仅保留给 T12 回退。T14 让 `WeatherState` 输出各天气的雾色、风角和风强，逐像素雾按 PZ 的风角映射漂移；默认雾天保持 T13 视觉色，雨/寒潮会呈更冷色，T12 回退只共用雾色、不读取逐像素风场。T15 让逐像素雾按 PZ `alphaCircle` 使用玩家中心 alpha 地板/半径，并按 `alphaBorders` 的顶/底/侧边做非对称软边和噪声收边；室内 alpha 地板降为 0、半径 1.25。`weatherFogCircleAlpha/CircleRadius/BorderTop/BorderBottom/BorderSidePixels` 可调，T12 回退仍用 `weatherFogClearRadius/Feather`。T16 新增 `weatherFogHighQuality`（默认 true）：true 对应 PZ FogQuality 0 的 `0.10/2.50` 室外 alpha 圆，false 使用 PZ 非高质量 `0.16/3.00`，室内分别为 `0/1.25` 和 `0/1.50`；T16 时低档只改 alpha 圆，T18 已按 PZ 补隔行、0.32/0.32 边界和上层 alpha 1.0，关闭仍用 `weatherFog=false`；T31 对照 PZ `IsoCell.performRenderTiles`/`ImprovedFog.startRender`，地面只画 z=0 单层，z>0 使用 0.5（高）/1.0（低）楼层层 alpha，室内跳过上层，不再把第二层叠在同一地面行。T32 对照 `fog.frag::alphaBorders`，行段顶/底/左/右四边权重用 `min` 合成而非水平×垂直，局部 Y 直接取 0–1、不再 `fract`，日志新增 `边界合成=min`；无新配置。T33 对照 PZ `ImprovedFog.renderFogSegment`/`fog.frag`，逐像素行 alpha 不再乘屏幕 Y 的 `WeatherFogRowWeight`，也不再按该权重剔除屏幕顶/底行，顶/底软边只由矩形内 `alphaBorders` 负责；日志新增 `行权重=PZ`，T12 回退保留旧行权重，无新配置。T34 对照 PZ 行矩形 `XToScreenExact(start)-32*TileScale` / `XToScreenExact(end)+32*TileScale`，`32*TileScale` 已是半格，删除 `WeatherFogMakeRowRect` 额外 32px 水平外扩，行宽严格为连续格数×`kTileW`；行高 96px 与顶部上扩不变，无新配置/shader。T35 对照 PZ `ImprovedFog.update`/`renderFogSegment`，雾色直接使用 `ClimateManager.getColorNewFog().getExterior()` 的 RGB，`fog.frag` 只乘噪声 `n`；删除逐像素路径额外的 `0.58+0.42*ambient` 暗度，T12 回退保留旧暗度，日志新增 `雾色=PZ`，无新配置/shader。T36 对照 PZ `IsoCell.performRenderTiles`/`ImprovedFog.renderRowsBehind`，雾行 R 在本行绘制项之后、下一行绘制项之前插入 stage1 画家序，会盖住本行及更远行已画出的墙/家具/实体；`WeatherFogRowsThrough` 计算前缀，`DrawFogOfWar` 回到 stage1 之前，T12 回退仍整批先于 stage1；日志新增 `行插入=PZ`，无新配置；1280 夜间同场景 drawcall 约 101–103 → 186–191、批次 6 → 90–92。T37 对照 PZ `ImprovedFog.renderFogSegment`，逐像素行 alpha 只由 `baseAlpha`/`renderEveryXRow`/`layerAlpha` 决定，没有额外逐行缩放；把 `weatherFogRowAlpha` 默认 0.20→1.0，`weatherFogAlpha=0.38` 保留总强度，1920 夜间默认参数雾层从几乎不可见变为可见但不过曝，日志新增 `行alpha基准=PZ`，T12 回退不读取该键。T38 对照 PZ `ImprovedFog.renderRowsBehind`，z=0 的 null/空块/未加载格按室外起雾，z>0 保留稀疏层保护，日志新增 `空块=PZ`；正常村落行/四边形不变，空区隔离演示从无雾变为连续雾层。T17 对照 PZ `alphaBorders` 的 `32*TileScale` 像素侧边，按每段实际屏幕宽度用 `dFdx` 换算，顶/底/侧边改为 PZ 线性渐变；`weatherFogBorderSidePixels` 默认 64，T15 的归一化 `weatherFogBorderSide=0.06` 由它取代。T19 对照 PZ `ImprovedFog.startRender` 的 `getVehicle()!=null` 分支：进入驾驶位或乘客位后清雾圆中心 alpha 为 0，高质量半径 2.0、低质量 2.6，且优先于室内档；无新增载具配置，雷暴 0.6 倍由 T25 通过确定性雨块标记接入。T20 对照 PZ `fog.frag::fogNoise` 的 R/G/B `0.5/0.25/0.125` 权重、B 3× 频率、`n=0.5+0.5*(value/0.875)` 与 `(n-0.5)/0.5` alpha 曲线，用程序化 2D 三通道噪声替代旧 3D fBm，颜色乘 `n`；不复制 PZ 1024×1024 `fog_noise.png`，无新增配置。T21 对照 PZ `ImprovedFog.renderFogSegment` 的 `offsets[row % 30]` 与 `fog.frag` 的 `alphaBorders`：30 项逐行偏移传入雾顶点，顶/底边界使用 `uv`/`uv+0.5` 等价 A 通道程序化噪声，日志新增 `行偏移=PZ`；仍无新增配置。 T22 对照 PZ `fog.frag::fogNoise` 的 `fcoord = gl_FragCoord/(screen/zoom)` 与 `worldOffset`：雾噪声改用屏幕空间 UV，R/G/B 风偏移 `.00035/.00070/.00040`、B 3× 采样，移除旧 3 深度切片，`u_fogNear.xy` 改为相机世界偏移，日志新增 `屏幕UV=PZ`；仍无新增配置。T23 对照 PZ `ImprovedFog.update`：按映射风向/风强/`GameTime.getMultiplier` 逐帧累积 `scalingX/Y`，无雾清零，`fs_fog` 的 `u_fogWind.xy` 直接接收累计偏移，`weatherFogDriftSpeed/0.18` 为兼容缩放，日志新增 `风缩放=(x,y)`；T24 对照 PZ `NoiseTexture`：按 PZ `fog_noise.png` 的 RGBA 通道统计生成项目自有 512×512 噪声纹理，`fs_fog` 改为 R/G/B 三次纹理采样与边界 A 采样，删除 shader 内程序化 fractal；启动日志 `PZ 雾噪声纹理：512x512，生成 256 ms`，纹理创建失败回退 T12；T25 对照 PZ `ImprovedFog.startRender` 的 `isTropicalStorm()||isThunderStorm()` 分支：`weather.thunderStormChance=0.35` 在雨块上确定性生成 `thunderStorm` 标记，HUD 显示“雷暴”，普通室外 alpha 圆半径乘 0.6，载具/室内固定半径优先；日志新增 `雷暴/圆`，不新增 `WeatherKind`/存档/协议；T26 对照 PZ `fog.frag::alphaCircle` 的 `center`/`worldOffset.z/w` 视线中心语义，用 `WeatherFogPzCircleCenter` 把玩家屏幕位置作为清雾圆心，复用 `u_fogWind.zw` 传入 shader，自由相机/巡航下不再固定屏幕中心；日志新增 `圆心`，无新 uniform/配置/存档/协议，T12 回退仍用屏幕中心；T27 对照 PZ `ImprovedFog.update`/`SteppedUpdateFloat`，以 0.005 步长平滑天气雾当前值，首次采样对齐目标，之后按 `frameDt×60×GameTime.SpeedScale` 步进，雾降到 0 时清零风缩放；日志新增 `雾强=当前->目标`，无新配置/shader/uniform/存档/协议。

### M38 垂直世界 2.0（T9 完成，T10 未开始）

M38-T1 已完成楼层数据通道统一；T2 完成 `verticalLinks`、运行时 `VerticalLinkRegistry`、四张自制楼梯占位帧与两层验收地图；T3 完成逐层静态碰撞组、地板支撑、上层边缘按轴停步与 `--world.debugPlayerZ`；T4 完成自动/E 楼梯触发、smoothstep 过渡、`TeleportBody` 切层与中断回退；T5 完成逐层通行位图/3D A*、`PathRequest.goalZ`/`Waypoint.z`、楼梯端点点击切层与 AI 追楼；T6 完成近战/火焰/陷阱/电网、搜刮/仓库、建造/门/床、载具与服务器/脚本同层拦截；T7 完成可见层裁剪、当前层不透明、剖切/相机/鼠标按 z；T8 完成逐层视野/记忆、同层光照、天气雾与 `verticalFov/verticalWeatherFog` 回退。T9 把 z 范围扩到 `[-1,8)`：`kMinZ=-1`、9 层/900 格，`Chunk`/`ChunkDiff`/`MapLoader`/`ChunkData`/存档/复制/脚本/物理 9 层碰撞组/`ChunkPassability`/A*/`VerticalTraversal` 均支持负层；`vertical_demo_m38` 增加 z=-1 地下室、房间、墙体、地板、两段楼梯、crate/workbench（T9 时 3 房间/198 objects/2 链接，mapHash `b16b01e311cf65b6`；T10 v3 扩为 203 objects、`9cd09fb0d7413feb`）。`VisibleFloors` 仅在玩家进入负层时显示地下室，`ToScreen`/相机/鼠标/雾/光照/剖切支持负 z，地下室无天气雾且走室内暗度；新增 `vertical.basement`（默认 true），false 时剥离负层对象/房间、过滤地下层链接、物理/寻路/渲染回退 z≥0。`ServerHost::PlaceServerPlayer` 校验负 z、`ProfilePosition` 读取 z、`RespawnNetworkPlayer(..., targetZ)` 支持负层；内容指纹升 v25，旧 v24 客户端不静默降级。`M38-T8*` **4/4（33）**、`M38-T9*` **8/8（125）**、`M38-*` Release/Debug **42/42（544）**、Release 全量 **1272/1272（147298）** 干净、Python **132/132**；本地实测 `LoadChunk(6,2)=1.6–3.0ms`、`BuildChunkStatics(6,2)=0.23–0.34ms`、27 个静态体、`sizeof(Chunk)=129616`（800→900 格，设计增量 12.5%）。Debug 全量仍有既有网络/性能 flake，M38 定向 Debug 通过。手动 `build/m38_t9_smoke/` 含 `basement_entrance.png`、`basement_noon.png`、`basement_night.png`、`fallback_basement.png`，stderr 为空。限制：负层双客户端完整流程/服务器重启恢复负层档案/地下室自然战斗与搜刮内容留 T10；地下室 crate 仍静态家具；建造/门/床仍只 z=0。旧地图 `village_demo_m31` 暂不修改。规则见 [docs/26-M38垂直世界2.0.md](docs/26-M38垂直世界2.0.md)。
M38-T10 自动化/内容阶段：`gen_vertical_demo.py` v3 最终地图为 3 房间/203 objects/2 条楼梯链接，二楼东侧开放楼板/小阳台与两扇窗，三层各一台工作台，mapHash `9cd09fb0d7413feb`；`ZombieFactory`/`SpawnZombieOnFloorAt`/脚本支持 z，房屋 chunk 就绪后生成三层战斗点，服务器在新档/旧档均补 z=-1 房屋容器。`M38-T10*` Release/Debug **4/4（74）**、`M38-*` **46/46（618）**、Python **133/133**；双客户端 A 二楼/B 一楼→A 地下室→保存/重启/同身份重连通过。Release 全量 1276 用例在外部负载下出现 12 个既有网络/性能 flake；10–15 分钟自然流程、同楼梯错身、过渡存档、双客户端同屏/12 张验收图与用户实机确认仍待补。截图见 `build/m38_t10_smoke/`。

### M36 已知限制

- 剖切/窗口/屋顶/植被均为客户端表现近似，不做逐像素遮挡；判定使用格、屏幕矩形、朝向/视线与画家序。
- 树冠压平只改本帧绘制矩形与 alpha，不影响碰撞、采集、燃烧或存档。
- `render.cutawayTrimMode=ratio` 是旧观感回退，不等价于方向性裁切。
- 双客户端只验证了连接、快照与各自渲染无报错；A 室内/B 室外同屏的人工观感仍待验收。

### M34 已知限制

- 陷阱只能通过建造模式放置，不支持可携带陷阱、PvP 陷阱或拆陷阱小游戏。
- 投掷物只有短时本地飞行表现，不复制远端逐帧投掷物；伤害、火焰、回收和陷阱状态由服务器权威结算。
- 旧尖刺陷阱/电网保持原有行为；新放置陷阱的局部扫描按 chunk 粗粒度，同 chunk 内仍会遍历实体，候选超限时尾部目标本 tick 不触发。

## 说明

本项目为独立开发项目。仓库中的代码、配置与文档用于本项目开发；引入第三方素材时，以素材自身的授权与使用条款为准。
