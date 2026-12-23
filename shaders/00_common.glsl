// 公共部分：uniform 声明 + 基础数学
// 常数块由 main.js 从 params.js 自动生成，插在本文件之前

// D2：几十个逐帧 uniform 打包成一个 std140 UBO（binding = 0），B 每帧只上传一次。
// 每个成员都用 vec4，避免 std140 里 vec3/float 对齐歧义；下面用宏映射回原 uniform 名，
// 这样 10_atmosphere / 20_cloud / 90_main 里的算法代码一行都不用动。
layout(std140, binding = 0) uniform FrameBlock {
  vec4 kRes;           // (renderW, renderH, tanHalfFov, aspect)
  vec4 kPrevFov;       // (prevTanHalfFov, prevAspect, exposure, time)
  vec4 kCamPos;        // (camPos.xyz, frame)
  vec4 kCamRight;      // (camRight.xyz, accumMax)
  vec4 kCamUp;         // (camUp.xyz, debugView)
  vec4 kCamForward;    // (camForward.xyz, stepsView)
  vec4 kPrevCamPos;    // (prevCamPos.xyz, stepsLight)
  vec4 kPrevCamRight;  // (prevCamRight.xyz, planetPreset)
  vec4 kPrevCamUp;     // (prevCamUp.xyz, cloudCover)
  vec4 kPrevCamFwd;    // (prevCamForward.xyz, atmoMieScale)
  vec4 kSunDir;        // (sunDir.xyz, atmoHScale)
  vec4 kSunIllum;      // (sunIllum.xyz, cloudSigmaScale)
  vec4 kMiscA;         // (planetRot, prevPlanetRot, cloudPhaseG, powderK)
  vec4 kMiscB;         // (silverGain, groundAlbedoScale, cloudShadowReady, weatherDriftScale)
  // P1：近地局部坐标帧（局部原点=相机脚下地表点，单位为 km；x=屏幕右向, y=径向向上, z=向后，右手系）
  vec4 kNearUp;        // (upW.xyz, nearMode)
  vec4 kNearRight;     // (rightW.xyz, altKm)
  vec4 kNearSouth;     // (southW.xyz, Rkm)
  vec4 kNearMisc;      // (moving, localSunSin, nearLocalMove, 0)
  // 近地相机基（相机朝向在局部帧 right/up/south 下的分量，double 构造局部射线，避免地平线处 float 抵消）
  vec4 kNearCamFwd;    // (fwdL.xyz, valid)
  vec4 kNearCamRight;  // (rightL.xyz, 0)
  vec4 kNearCamUp;     // (upL.xyz, 0)
  // P3：观景台局部地表锚点（星球固连系单位方向，w=1 启用）
  vec4 kLocalAnchor;   // (anchorP.xyz, anchorOn)
  // H3/H4：数据驱动 PlanetProfile（地球/火星/土卫六/金星/自定义统一读取，不再按 preset 硬编码物理常量）
  vec4 kProfAtmoA;     // (topRadius, betaR.rgb)
  vec4 kProfAtmoB;     // (mieExt.rgb, mieG)
  vec4 kProfAtmoC;     // (mieSca.rgb, hRayleigh)
  vec4 kProfAtmoD;     // (hMie, ozoneScale, absorbScaleHeight, aeroBLFlag)
  vec4 kProfAbsorb;    // (absorb.rgb, hazeTau)
  vec4 kProfHaze;      // (hazeColor.rgb, hazeG)
  vec4 kProfCloudA;    // (hazeH, cloudStyle, cloudBottom, cloudTop)
  vec4 kProfCloudB;    // (cloudSigma.rgb, cloudGBase)
  vec4 kProfCloudC;    // (cloudTint.rgb, texPreset)
  vec4 kProfGroundA;   // (groundAlbedo.rgb, 0)
  vec4 kProfSky;       // (skyZen.rgb, 0)
  vec4 kProfSkyHor;    // (skyHor.rgb, liquidType)
  // 14：近地局部重投影用上一帧相机基（局部帧分量；w=上一帧眼高 km）
  vec4 kPrevNearCamFwd;   // (prevFwdL.xyz, prevAltKm)
  vec4 kPrevNearCamRight; // (prevRightL.xyz, 0)
  vec4 kPrevNearCamUp;    // (prevUpL.xyz, 0)
};
#define uResolution        (kRes.xy)
#define uTanHalfFov        (kRes.z)
#define uAspect            (kRes.w)
#define uPrevTanHalfFov    (kPrevFov.x)
#define uPrevAspect        (kPrevFov.y)
#define uExposure          (kPrevFov.z)
#define uTime              (kPrevFov.w)
#define uCamPos            (kCamPos.xyz)
#define uFrame             (int(kCamPos.w))
#define uCamRight          (kCamRight.xyz)
#define uAccumMax          (int(kCamRight.w))
#define uCamUp             (kCamUp.xyz)
#define uDebugView         (int(kCamUp.w))
#define uCamForward        (kCamForward.xyz)
#define uStepsView         (int(kCamForward.w))
#define uPrevCamPos        (kPrevCamPos.xyz)
#define uStepsLight        (int(kPrevCamPos.w))
#define uPrevCamRight      (kPrevCamRight.xyz)
#define uPlanetPreset      (int(kPrevCamRight.w))
#define uPrevCamUp         (kPrevCamUp.xyz)
#define uCloudCover        (kPrevCamUp.w)
#define uPrevCamForward    (kPrevCamFwd.xyz)
#define uAtmoMieScale      (kPrevCamFwd.w)
#define uSunDir            (kSunDir.xyz)
#define uAtmoHScale        (kSunDir.w)
#define uSunIllum          (kSunIllum.xyz)
#define uCloudSigmaScale   (kSunIllum.w)
#define uPlanetRot         (kMiscA.x)
#define uPrevPlanetRot     (kMiscA.y)
#define uCloudPhaseG       (kMiscA.z)
#define uPowderK           (kMiscA.w)
#define uSilverGain        (kMiscB.x)
#define uGroundAlbedoScale (kMiscB.y)
#define uCloudShadowReady  (int(kMiscB.z))
#define uWeatherDriftScale (kMiscB.w)
#define uNearUp            (kNearUp.xyz)
#define uNearOn            (kNearUp.w > 0.5)
#define uNearRight         (kNearRight.xyz)
#define uNearAltKm         (kNearRight.w)
#define uNearSouth         (kNearSouth.xyz)
#define uNearRkm           (kNearSouth.w)
#define uNearMoving        (kNearMisc.x > 0.5)
#define uNearSunSin        (kNearMisc.y)
#define uNearLocalMove     (kNearMisc.z > 0.5)
// 第 8 轮：kNearMisc.w 打包「每帧平移 km + 掠云标记(+1000)」，不改 UBO 布局
#define uSkimOn            (kNearMisc.w > 500.0)
#define uNearMoveKm        (kNearMisc.w - (kNearMisc.w > 500.0 ? 1000.0 : 0.0))   // 近地相机每帧相对星球的平移量（km）
#define uNearCamFwdL       (kNearCamFwd.xyz)
#define uNearCamValid      (kNearCamFwd.w > 0.5)
#define uNearCamRightL     (kNearCamRight.xyz)
#define uNearCamUpL        (kNearCamUp.xyz)
#define uAnchorP           (kLocalAnchor.xyz)
#define uAnchorOn          (kLocalAnchor.w > 0.5)
#define uPrevNearCamFwdL   (kPrevNearCamFwd.xyz)
#define uPrevNearAltKm     (kPrevNearCamFwd.w)
#define uPrevNearCamRightL (kPrevNearCamRight.xyz)
#define uPrevNearCamUpL    (kPrevNearCamUp.xyz)

// H3：PlanetProfile 访问器（所有物理常量统一从这里取，默认值与旧地球常量逐位一致）
float profAtmoTop() { return kProfAtmoA.x; }
vec3  profBetaR() { return kProfAtmoA.yzw; }
vec3  profBetaMExt() { return kProfAtmoB.xyz; }
float profMieG() { return kProfAtmoB.w; }
vec3  profBetaMSca() { return kProfAtmoC.xyz; }
float profHRayleigh() { return kProfAtmoC.w; }
float profHMie() { return kProfAtmoD.x; }
float profOzoneScale() { return kProfAtmoD.y; }
float profAbsorbH() { return kProfAtmoD.z; }
float profAeroBL() { return kProfAtmoD.w; }
vec3  profAbsorb() { return kProfAbsorb.xyz; }
float profHazeTau() { return kProfAbsorb.w; }
vec3  profHazeColor() { return kProfHaze.xyz; }
float profHazeG() { return kProfHaze.w; }
float profHazeH() { return kProfCloudA.x; }
int   profCloudStyle() { return int(kProfCloudA.y + 0.5); }
float profCloudBottom() { return kProfCloudA.z; }
float profCloudTop() { return kProfCloudA.w; }
vec3  profCloudSigma() { return kProfCloudB.xyz; }
float profCloudG() { return kProfCloudB.w; }
vec3  profCloudTint() { return kProfCloudC.xyz; }
int   profTexPreset() { return int(kProfCloudC.w + 0.5); }
vec3  profGroundAlbedo() { return kProfGroundA.xyz; }
vec3  profSkyZen() { return kProfSky.xyz; }
vec3  profSkyHor() { return kProfSkyHor.xyz; }
float profLiquidType() { return kProfSkyHor.w; }
// 额外霾层（火星沙尘 / 土卫六 tholin / 金星硫酸雾）：指数衰减的三波段等效光学系数
vec3 profHazeExt(float h) {
  if (profHazeTau() <= 0.0) return vec3(0.0);
  return profHazeColor() * profHazeTau() * exp(-max(h, 0.0) / max(profHazeH(), 1e-5));
}

uniform sampler3D uNoise;
uniform sampler2D uGroundTex;   // 地表颜色（Blue Marble），纹理单元 2
uniform sampler2D uTopoTex;     // 地形浮雕灰度（bump），纹理单元 3
uniform sampler2D uLandMask;    // 海陆掩膜（白=陆，黑=海），纹理单元 4
// 火星（单元 5~7）与土卫六（单元 8~10）：同结构三张一套，按 uPlanetPreset 选用
uniform sampler2D uGroundTexMars;
uniform sampler2D uTopoTexMars;
uniform sampler2D uLandMaskMars;
uniform sampler2D uGroundTexTitan;
uniform sampler2D uTopoTexTitan;
uniform sampler2D uLandMaskTitan;
// A2 蓝噪声 LUT（128×128 RGBA8，4 通道独立，NEAREST + REPEAT），纹理单元 11
uniform sampler2D uBlueNoise;
// E1 compute 烘焙的 128³ Worley 体纹理（R=F1 / G=F2 / B=F2-F1 / A=胞格随机），纹理单元 12
uniform sampler3D uWorley;
// E3 地球天气图（1024×512 RGBA8：R 锋面带 / G 低层云量 / B 对流潜势 / A 高层云量），纹理单元 13
uniform sampler2D uWeather;

// D1 compute 烘焙的大气透射率/散射 LUT（64 角 × 256 高，RGBA16F，LINEAR/CLAMP），纹理单元 14
// RGB = 朝太阳方向的透过率 T_sun，A = 散射损失比例 1 - luminance(T_sun)。
// 旧 WebGL2 里 uScatterLUT 与别的 sampler 撞单元的问题在桌面版不用担心：这里固定绑 14，
// 与 0~13 所有采样器都不重叠。
uniform sampler2D uScatterLUT;
// D1 附加 compute LUT：云层太阳阴影光学厚度 3D 纹理（128 经 × 64 纬 × 16 高 RGBA16F，R=raw tau），单元 15
uniform sampler3D uCloudShadow;

const float PI = 3.14159265359;

// 绕 Y 轴旋转（右手系）：+angle 为星体→世界。
vec3 rotateY(vec3 v, float a) {
  float c = cos(a), s = sin(a);
  return vec3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
}
// 世界方向 → 星球固连坐标（贴图、海陆、天气图、云噪声都在这个坐标系里）
vec3 worldToPlanet(vec3 v) { return rotateY(v, -uPlanetRot); }
// 星球固连坐标 → 世界坐标（地形法线扰动后转回世界）
vec3 planetToWorld(vec3 v) { return rotateY(v, uPlanetRot); }

// [SPHERE]
// 射线与球求交。命中返回 true，t0 近端、t1 远端（都可能为负）。
bool raySphere(vec3 ro, vec3 rd, float radius, out float t0, out float t1) {
  float b = dot(ro, rd);
  float c = dot(ro, ro) - radius * radius;
  float h = b * b - c;
  if (h < 0.0) {
    t0 = -1.0;
    t1 = -1.0;
    return false;
  }
  h = sqrt(h);
  t0 = -b - h;
  t1 = -b + h;
  return t1 > 0.0;
}
// [/SPHERE]
