// A1.1 球壳求交 + A1.2 密度剖面
// 单位统一为行星半径，海平面 = 1.0

// [SHELL]
// 视线穿过大气的区间。tEnter 进、tExit 出；撞到地面就在地面处结束。
void atmosphereRange(vec3 ro, vec3 rd, out float tEnter, out float tExit, out bool hitGround) {
  float t0, t1;

  hitGround = false;

  if (!raySphere(ro, rd, profAtmoTop(), t0, t1)) {
    // 这条视线根本没碰到大气，比如背对行星看太空
    tEnter = 0.0;
    tExit = 0.0;
    return;
  }

  // 相机在大气里时 t0 是负数，从 0 开始算
  tEnter = max(t0, 0.0);
  tExit = t1;

  float g0, g1;
  if (raySphere(ro, rd, P_PLANET_R, g0, g1) && g0 > 0.0) {
    hitGround = true;
    tExit = min(tExit, g0);
  }
}
// [/SHELL]

// [DENSITY]
// 相对海平面的密度：三个成分分开算，后面按各自的系数乘

// 瑞利：空气分子，8 km 稀一半
float atmosphereDensityR(float h) {
  return exp(-max(h, 0.0) / max(profHRayleigh() * uAtmoHScale, 1e-7));
}

// 米氏：尘埃和水滴，1.2 km 就稀一半
float atmosphereDensityM(float h) {
  float hh = max(h, 0.0) / uAtmoHScale;
  float d = exp(-hh / max(profHMie(), 1e-7));
  // P4-3c 地球：低空再叠一层 0.5km 标高的边界层气溶胶（高浓度、贴地），其他星球由 profile 禁用
  if (profAeroBL() > 0.5) {
    d += P_AERO_BL_W * exp(-hh / P_AERO_BL_H);
  }
  return d;
}

// 臭氧：15 km 附近一圈钟形，只影响日落的紫红过渡；其他星球可按 profile 缩放/关闭
float atmosphereDensityO(float h) {
  float z = (max(h, 0.0) - P_OZONE_CENTER) / P_OZONE_WIDTH;
  return exp(-z * z) * profOzoneScale();
}
// [/DENSITY]

// H3：大气物理系数全部从 PlanetProfile UBO 读取
vec3 betaR() { return profBetaR(); }
vec3 betaMExt() { return profBetaMExt(); }
vec3 betaMSca() { return profBetaMSca(); }
vec3 ch4Beta() { return profAbsorb(); }

// [MULTI_ATMO]
// B2 大气多散射近似（解析式，不依赖外部 LUT）。
// 单散射只算了"太阳直射光 Tsun 被散射一次"；实际上被散射出直射光的那部分能量
// (1 - Tsun) 并没有消失，还会在大气里继续被散射第 2、3……次，变成各向同性的漫射天空光。
// 这里用几何级数把二阶以上全部折成一个增益：
//   msIso = SHARE / (1 - R) * (1 - Tsun)
// R 是每多散射一次剩下的能量比例，SHARE 是被散射掉的能量里回到该点漫射照明的比例。
// 返回的是"相对太阳直射照度的各向同性照度系数"，三通道独立：蓝光 Tsun 小 → 补得多，
// 晨昏/地平线偏暗、偏灰的问题会缓和。太阳被行星挡住时（Tsun 恰为 0）不补，避免夜面发亮。
vec3 atmoMultiScatterIso(vec3 Tsun) {
  if (Tsun.r <= 0.0) return vec3(0.0);
  float gain = P_MS_ATMO_SHARE / (1.0 - P_MS_ATMO_R);
  return gain * (vec3(1.0) - clamp(Tsun, 0.0, 1.0));
}
// [/MULTI_ATMO]

// P4-3a/H3：吸收气体密度，随高度指数衰减，标高由 profile 给出（土卫六 CH4、自定义金属蒸气等）
float ch4Density(float h) {
  return exp(-max(h, 0.0) / max(profAbsorbH(), 1e-6));
}

// P4-3b/H3：当前行星的米氏相函数 g（火星沙尘中等前向，地球 0.76，土卫六 tholin 0.78）
float mieG() {
  return profMieG();
}

// [OPTICAL]
// 光学厚度：沿 dir 走 dist，累加 密度 × 系数。返回 RGB 三通道，无量纲。
// 中点采样，步长均匀；steps 由调用方给，主步和向光步共用这一个函数。
vec3 opticalDepthSteps(vec3 p, vec3 dir, float dist, int steps) {
  if (steps < 1 || dist <= 0.0) return vec3(0.0);

  vec3 tau = vec3(0.0);
  float ds = dist / float(steps);

  for (int i = 0; i < steps; i++) {
    vec3 q = p + dir * (ds * (float(i) + 0.5));
    float h = length(q) - P_PLANET_R;
    // P0-2：臭氧吸收（Chappuis 带）也计入光学厚度，透射率里才有臭氧项
    vec3 coef = betaR() * atmosphereDensityR(h)
              + betaMExt() * uAtmoMieScale * atmosphereDensityM(h)
              + vec3(P_BETA_O * atmosphereDensityO(h))
              + ch4Beta() * ch4Density(h)
              + profHazeExt(h);
    tau += coef * ds;
  }

  return tau;
}

// 朝太阳方向的透过率。撞到行星说明太阳被挡住，直接 0。
// D1：球对称大气里 T_sun 只取决于 (高度 h, 当地法线与太阳夹角 cosθ)，
// 直接查 compute 预烘焙的 uScatterLUT，替代每步 12 次向光光学厚度积分。
vec3 transmittanceToSun(vec3 p) {
  float r = length(p);
  float top = profAtmoTop();
  // 采样点在大气外（相机位置 / 太空里的太阳盘查询）：LUT 只烘焙到大气顶，
  // 不能把高度 clamp 到顶部再按“贴地太阳低于地平线”判遮挡——那样看太阳时整盘会被判 0。
  // 大气外沿太阳方向：先查行星遮挡，再看是否擦过大气层，都没碰到就是完全透明 1。
  if (r > top) {
    float tp0, tp1;
    if (raySphere(p, uSunDir, P_PLANET_R, tp0, tp1) && tp0 > 0.0) return vec3(0.0);
    float ta0, ta1;
    if (!raySphere(p, uSunDir, top, ta0, ta1) || ta1 <= 0.0) return vec3(1.0);
    float t0 = max(ta0, 0.0);
    float seg = max(ta1 - t0, 0.0);
    if (seg <= 1e-5) return vec3(1.0);
    return exp(-opticalDepthSteps(p + uSunDir * t0, uSunDir, seg, max(uStepsLight, 8)));
  }
  float h = max(r - P_PLANET_R, 0.0);
  vec3 n = p / max(r, 1e-6);
  float cosTheta = dot(n, uSunDir);

  // 地平线以下直接判被行星遮挡；同时避免 LUT 在地平线边界线性插值漏光
  float sinHorizon = sqrt(max(1.0 - (P_PLANET_R * P_PLANET_R) / (r * r), 0.0));
  if (cosTheta < -sinHorizon - 1e-6) return vec3(0.0);

  float u = cosTheta * 0.5 + 0.5;
  // P1：V 用 sqrt(h/HMAX)（与 31_scatter_lut.comp 同步），贴地 0~20 km 能拿到足够高度分辨率
  float v = sqrt(clamp(h / P_H_LUT_MAX, 0.0, 1.0));
  return max(texture(uScatterLUT, vec2(u, v)).rgb, vec3(0.0));
}

// P1 近地局部坐标专用：只依赖高度 hNorm（离地高度 / 行星半径）和星球固连方向，
// 不构造「1.0 + 米」的世界坐标，避免 float32 把 2 m 眼高四舍五入成 0.76 m 的格子。
vec3 transmittanceToSunLocal(float hNorm, vec3 radialP, vec3 sunDirP) {
  float h = max(hNorm, 0.0);
  float r = P_PLANET_R + h;
  float cosTheta = dot(normalize(radialP), sunDirP);
  float sinHorizon = sqrt(max(1.0 - (P_PLANET_R * P_PLANET_R) / (r * r), 0.0));
  if (cosTheta < -sinHorizon - 1e-6) return vec3(0.0);
  float u = cosTheta * 0.5 + 0.5;
  float v = sqrt(clamp(h / P_H_LUT_MAX, 0.0, 1.0));
  return max(texture(uScatterLUT, vec2(u, v)).rgb, vec3(0.0));
}

// D1 之前的直接积分版本：保留做离线对照/兜底，不再走主循环
vec3 transmittanceToSunDirect(vec3 p) {
  float t0, t1;
  if (!raySphere(p, uSunDir, profAtmoTop(), t0, t1)) {
    return vec3(1.0);
  }

  float g0, g1;
  // 注意用 >= ：贴地时太阳刚压到地平线，g0 正好是 0，也算被挡
  if (raySphere(p, uSunDir, P_PLANET_R, g0, g1) && g0 >= 0.0) {
    return vec3(0.0);
  }

  return exp(-opticalDepthSteps(p, uSunDir, max(t1, 0.0), uStepsLight));
}
// [/OPTICAL]

// [AIRGLOW]
// P4-2 气辉近似：夜侧大气层里随高度指数衰减的微弱蓝绿自发光（不依赖太阳）。
// 只做视觉，不求解光化学；幅度进 params，保持微弱，别把夜面照成白天。
vec3 airglow(float h) {
  return P_AIRGLOW * exp(-max(h, 0.0) / P_AIRGLOW_H);
}
// [/AIRGLOW]

// [SCATTER]
// 单次散射：沿视线把每一小段的散射光累加，返回线性 HDR 亮度（不是 0-1 的颜色）

// 米氏相函数 Henyey-Greenstein。g 越大越"前向"，太阳附近越亮
float hgPhase(float cosT, float g) {
  float g2 = g * g;
  float d = 1.0 + g2 - 2.0 * g * cosT;
  return (1.0 - g2) / (4.0 * PI * d * sqrt(d));
}

// tEnter/tExit 来自 atmosphereRange，已经是"在大气里走的那一段"
vec3 atmosphereScatter(vec3 ro, vec3 rd, float tEnter, float tExit) {
  float span = tExit - tEnter;
  if (span <= 0.0 || uStepsView < 1) return vec3(0.0);

  // 视线和太阳的夹角：决定相位函数给多少前向光
  float cosT = dot(uSunDir, rd);
  float phaseR = 3.0 / (16.0 * PI) * (1.0 + cosT * cosT);
  float phaseM = hgPhase(cosT, mieG());
  float phaseH = hgPhase(cosT, profHazeG());

  float ds = span / float(uStepsView);

  vec3 L = vec3(0.0);  // 累积的散射亮度
  vec3 T = vec3(1.0);  // 从相机走到当前点的透过率，逐步乘衰减

  for (int i = 0; i < uStepsView; i++) {
    // 中点采样：取这一小段的中间位置算密度
    vec3 p = ro + rd * (tEnter + ds * (float(i) + 0.5));
    float h = max(length(p) - P_PLANET_R, 0.0);

    float dR = atmosphereDensityR(h);
    float dM = atmosphereDensityM(h);

    // 这一小段吃掉多少光 / 往视线方向散射多少光
    // P0-2 补齐：视线自身的消光里也要有臭氧，否则只有"看向太阳那一段"变紫，
    // 天空整体会偏亮偏白，日落的紫红过渡就淡了
    vec3 ext = betaR() * dR + betaMExt() * uAtmoMieScale * dM
             + vec3(P_BETA_O * atmosphereDensityO(h))
             + ch4Beta() * ch4Density(h)
             + profHazeExt(h);
    vec3 scaR = betaR() * dR;
    vec3 scaM = betaMSca() * uAtmoMieScale * dM;
    vec3 scaH = profHazeExt(h) * phaseH;
    vec3 sca = scaR * phaseR + scaM * phaseM + scaH;

    // 从这一点看太阳，中间还有多少空气挡着
    vec3 Tsun = transmittanceToSun(p);
    // B2：直射光 + 多散射漫射光（各向同性 1/4π）
    vec3 msSca = (scaR + scaM + profHazeExt(h)) * atmoMultiScatterIso(Tsun) * (1.0 / (4.0 * PI));

    L += T * (sca + msSca) * Tsun * uSunIllum * ds;
    T *= exp(-ext * ds);
  }

  return L;
}
// [/SCATTER]
