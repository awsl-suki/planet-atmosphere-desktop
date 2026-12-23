# 行星地表贴图说明（assets）

三颗星各三张 4096×2048 RGBA8 原始字节（`.bin`，无文件头，行 0 = 北极，列 0 = 最西/经度最小），
由 `辅助\脚本\make_planet_textures.py` 从 NASA / USGS 官方源图统一裁切、重采样生成。

| 星球 | 文件 | 内容 | 官方来源 |
|---|---|---|---|
| 地球 | earth_color.bin | 真彩色（Blue Marble） | NASA Blue Marble |
| 地球 | earth_topo.bin | 地形浮雕灰度 | NASA Blue Marble Topography |
| 地球 | earth_mask.bin | 海陆掩膜（白=陆，黑=海） | 派生 |
| 火星 | mars_color.bin | 彩色镶嵌 | USGS Astrogeology, Mars Viking Colorized Global Mosaic 232m（1km jpg） |
| 火星 | mars_topo.bin | 高程 8bit（-7000..+12000 m 线性映射） | NASA PDS MGS MOLA MEGDR 16ppd（megt90n000eb.img） |
| 火星 | mars_mask.bin | 极冠掩膜（白=陆，黑=极冠冰） | 由彩色图派生（亮+低饱和，\|lat\|>72°） |
| 土卫六 | titan_color.bin | 938nm 全球拼接灰度 | NASA/JPL-Caltech/Univ. Arizona, Cassini ISS PIA22770 |
| 土卫六 | titan_topo.bin | 高程 8bit（-1800..+600 m 线性映射） | NASA/JPL, Cassini RADAR 全球地形 PIA16848（解码色条+抹掉原图经纬网格） |
| 土卫六 | titan_mask.bin | 湖海掩膜（白=陆，黑=液态甲烷/乙烷湖海） | 由 938nm 图派生（暗+高纬度） |

经度约定：地球 / 火星贴图 左 = 180°W；土卫六两张 NASA 图是 0°E→360°E 从左到右，
所以 `20_cloud.glsl` 里对 preset==2 把经度 UV 多转半圈（`gu += 0.5`）。

`bluenoise128.bin`：A2 蓝噪声 LUT，128×128 RGBA8（4 个通道是 4 张独立的蓝噪声，void-and-cluster 算法），
由 `辅助\脚本\gen_blue_noise.py` 生成；shader 里按屏幕像素取它给云阴影抖动，取代 `hash13` 白噪声。

`ground_tex.bin` 是早期占位纹理，现已弃用，可删。

## E 阶段新增（2026-12-16）

### E1：3D 噪声（不再读 noise64.bin）

启动时由 `shaders/30_noise.comp` 在 GPU 上用 compute shader 现场烘焙，不落盘：

| 纹理 | 尺寸 | 格式 | 单元 | 通道含义 |
|---|---|---|---|---|
| `uNoise`（`noiseTex`） | 128³ | RGBA8 | 0 | R=Perlin fBm（周期 4/8/16/32，权重 1/0.5/0.25/0.125，对比度 0.35~0.65）；G/B/A=Worley(6/12/24) 的 1−F1，映射 0.05~0.95 |
| `uWorley`（`worleyTex`） | 128³ | RGBA8 | 12 | R=F1；G=F2；B=F2−F1（≈0 = 胞边界）；A=最近胞格随机数；一格 8×8×8 个特征点 |

旧的 `noise64.bin` 只作为 compute 不可用时的兜底保留；`assets/noise64.bin` 可以继续放着。

### E3：天气图 `weather_1024x512.bin`

| 文件 | 尺寸 / 格式 | 来源 | 生成脚本 |
|---|---|---|---|
| `weather_1024x512.bin` | 1024×512 RGBA8，无文件头，行 0=北极、列 0=180°W | 由 Solar System Scope 免费地球云图 `2k_earth_clouds.jpg`（CC BY 4.0，基于 NASA Blue Marble 云合成）降采样 + 按海陆/纬度拆通道 | `辅助\脚本\make_weather_map.py` |
| `weather_src` 原图 | 2048×1024 JPEG | https://www.solarsystemscope.com/textures/download/2k_earth_clouds.jpg | 存于 `辅助\脚本\素材\earth_clouds_2k_solarsystemscope.jpg` |
| `weather_preview.png` | 1024×1024 RGBA 四通道预览 | 生成脚本顺带输出，仅调试看 | `辅助\脚本\make_weather_map.py` |

通道含义（与 `20_cloud.glsl` 的 `weatherUV()` 采样 UV 对齐）：

- **R** = 锋面 / 辐合带大尺度云带强度（中纬风暴轴 + 赤道辐合带加权）→ ① 锋面云带、② 厚层云盾
- **G** = 低层云量（原始云图中尺度模糊 + 副热带海洋加权）→ ③ 闭胞、④ 开胞、⑤ 云街、⑨ 陆地热力积云；shader 里再乘 `earth_mask` 区分海陆
- **B** = 深对流潜势（9 px 高斯模糊的云团 + 热带/陆地加权）→ ⑥ 深对流柱 + 砧
- **A** = 高层云量（大尺度云盾 + 中尺度纹理）→ ⑦ 卷云、⑧ 薄幕

天气图 UV 与地表贴图同约定（行 0 北极、列 0 180°W）；shader 里随时间缓慢东移（`u += ph*0.18`），并按 `uTime`（真实秒数）驱动云平流，不会因鼠标键盘交互重置。