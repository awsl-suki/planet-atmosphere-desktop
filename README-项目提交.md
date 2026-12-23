# 行星大气与体积云实时渲染器

计算机图形学期末大作业：基于 **OpenGL 4.6 / GLSL 460** 的行星大气、体积云与地表实时渲染器。原生 C++17 自建 Win32/WGL 宿主，不依赖 GLFW、GLAD、CMake 或游戏引擎；除 Dear ImGui（MIT）外没有引入第三方库。

![轨道视角地球](docs/screenshots/cover_earth.jpg)

## 它是什么

- **全屏光线步进**：只光栅化一个铺满屏幕的矩形，每个像素发出一条视线，沿视线分段积分大气散射/消光、体积云光照和地表 PBR。
- **五个星球预设 + 可编程实验室**：地球、火星、土卫六、金星、自定义；统一 `PlanetProfile` 配方卡，参数变化时按需重烘 LUT，不用改 shader 分支。
- **五颗星球五套云纹理**：地球用原始天气图；火星是东西向拉长的冰云丝带；土卫六是孤立对流风暴团；金星是全球纬向硫酸云带；自定义星球按种子随机生成。
- **随机星球骰子**：`--dice <seed>` / 面板「随机星球（骰子）」按种子生成一颗风格受控的异星，同种子可复现，`Ctrl+点击` 复现上一颗。
- **五种相机**：Orbit / FreeFly / Surface / CloudSkim / Cine；`--cine` 提供 102 s 长版与 45 s 短版一镜到底。
- **稳帧与画质**：compute 预烘噪声与 LUT、TAA 时域累积、FXAA、6 级 Bloom、ACES、3D LUT 色彩分级、动态分辨率五档、Catmull-Rom 双三次上采样。

| 地球黄昏临边（掠云机位） | 金色云海 |
|---|---|
| ![黄昏临边](docs/screenshots/dusk_limb.jpg) | ![金色云海](docs/screenshots/cloud_sea.jpg) |

![四颗星球模拟](docs/screenshots/four_planets.jpg)

## 直接运行

**Windows 10/11 64 位 + 支持 OpenGL 4.6 Core 的显卡**（实测环境：联想拯救者 Y9000P 2024 / NVIDIA GeForce RTX 4060 Laptop）。整个文件夹一起拿走，**保持相对目录结构不变**；`planet64.exe` 必须和 `shaders/`、`assets/`、`presets/` 在同一级目录，程序按相对路径读资源。

在 PowerShell 中切到本目录：

```powershell
.\planet64.exe
```

常用启动方式：

```powershell
# 1080p 投影：窗口 1920x1080，内部 67% 渲染再上采样
.\planet64.exe --res 1920x1080 --scale 0.67

# 2K 屏：窗口 2560x1440，内部 50% 渲染再上采样
.\planet64.exe --res 2560x1440 --scale 0.5
```

- 启动后等约 10 秒让噪声与 LUT 烘焙完成；黑色控制台窗口是日志，不要关闭。
- `F4` 显示/隐藏参数面板；`F1 / F2 / F3` 切地球/火星/土卫六；`M` 循环 Orbit → FreeFly → Surface；`0~6` 调试通道（`0` 正常，`2` 云密度）；`P` 截图；`R` 录屏；`T` 暂停自转；`Esc` 退出。
- 2K 窗口不要在实时演示时锁 `--scale 1.0`（本机约 14 fps）；2K 原生静帧用 `--scale 1.0` 离线出图即可。

完整操作、命令行、已知限制见 `README-桌面版.md`。

## 重新编译（可选）

默认已带编译好的 `planet64.exe`，平时不用编译。改代码后需 64 位 MinGW-w64 g++ 与现有 `third_party/imgui`：

```powershell
g++ -O2 -std=c++17 -static -finput-charset=UTF-8 -fexec-charset=GBK `
  -I third_party\imgui -I third_party\imgui\backends `
  -o planet64.exe desktop\main.cpp build\imgui.o build\imgui_draw.o build\imgui_tables.o `
  build\imgui_widgets.o build\imgui_impl_win32.o build\imgui_impl_opengl3.o `
  -lopengl32 -lgdi32 -luser32 -lcomctl32 -ldwmapi
```

首次或更新 ImGui 时，需要先从 `third_party/imgui/*.cpp` 与 `third_party/imgui/backends/*.cpp` 重新编译生成 `build/*.o`（本仓库不提交 `build/`）。也可直接用 `build.bat`（按自己机器上的 MinGW 路径调整）。

## 目录结构

```text
planet-atmosphere-desktop/
├── planet64.exe              # 直接运行（Windows 64 位）
├── build.bat                 # 编译脚本（可选）
├── desktop/main.cpp          # C++17 宿主：Win32/WGL、相机、ImGui、相机/预设/天气图/命令行
├── shaders/                  # 12 个 GLSL 460 / compute 着色器
│   ├── 00_common.glsl / 10_atmosphere.glsl / 20_cloud.glsl
│   ├── 30_noise.comp / 31_scatter_lut.comp / 33_cloud_shadow.comp / 34_color_lut.comp
│   └── 90_main.frag / 91_tonemap.frag / 92_resolve.frag / 93_bloom.frag / 95_upscale.frag
├── assets/                   # 地表颜色/地形/掩膜、天气图、蓝噪声、贴图来源说明
├── presets/                  # earth/mars/titan/venus JSON 预设
├── third_party/imgui/        # Dear ImGui 源码（MIT）
├── docs/screenshots/         # README 展示图
└── README-桌面版.md          # 完整使用说明与逐轮改动记录
```

## 资产说明

- 地表贴图由 NASA / USGS / NASA PDS / Cassini 公开数据整理而来，来源与通道含义见 `assets/README-贴图来源.md`。
- 地球天气图来自 Solar System Scope 免费地球云图（CC BY 4.0，基于 NASA Blue Marble 云合成），生成方式见 `assets/README-贴图来源.md`。
- 九个地表 `.bin` 文件各 32 MB，仓库已包含；若托管平台限制仓库体积，可用 Git LFS 或把 `assets` 打包作为 Release 附件。
- 对比用真实照片均为 NASA/JPL 公版，不属于本仓库代码。

## 参考与致谢

- 算法参考：Bruneton & Neyret (2008) 预计算大气散射；Hillaire (2020) 实时天空与大气；Schneider & Vos (2015) 实时体积云；Narkowicz (2015) ACES 色调映射近似。
- 课程课件中的往届 demo 索引见提交材料 `04-参考demo项目/参考demo项目与资料清单.md`。
- UI 使用 Dear ImGui（MIT License）。

> 详细项目汇报、使用说明、展示视频与参考清单见课程提交包 `07-作业提交/`。