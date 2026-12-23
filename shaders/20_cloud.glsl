// A2 之前只有空壳：云密度恒为 0，不会影响大气
// traceRadiance 定义在本文件末尾，位置从开工到最后不变

// A4.1b：当前行星地面贴图的色调/亮度缩放。贴图本身已是真彩色（地球 Blue Marble /
// 火星 Viking / 土卫六 938nm 灰度），乘这个系数把整体亮度与色调拉到渲染器想要的地表反照率。
vec3 groundAlbedo() {
  return profGroundAlbedo();
}

// [CLOUD_DENSITY]
// 云密度：0 = 纯空气，1 = 完全不透明。
// 早退：不在云层高度带内直接返回 0，连噪声都不采样。

// 线性重映射并夹住。a==b 时给个极小分母防除零
float remap01(float x, float a, float b) {
  return clamp((x - a) / max(b - a, 1e-5), 0.0, 1.0);
}

// P1-3 三段云型：按云层内归一化高度 t 混出当前段的两个系数。
// 返回 vec2：x=密度缩放，y=前向相位 g。低=层云、中=积云、高=卷云，
// 段间用 smoothstep 平滑过渡，保证不出现一条横线。
vec2 cloudTypeMix(float t) {
  float t1 = P_CLOUD_TYPE_T.x;         // 低→中边界
  float t2 = P_CLOUD_TYPE_T.y;         // 中→高边界
  float w = min(t1, t2 - t1) * 0.5;    // 过渡半宽
  float wLow = 1.0 - smoothstep(t1 - w, t1 + w, t);
  float wHigh = smoothstep(t2 - w, t2 + w, t);
  float wMid = 1.0 - wLow - wHigh;
  vec3 w3 = vec3(wLow, wMid, wHigh);
  return vec2(dot(w3, P_CLOUD_TYPE_DENS), dot(w3, P_CLOUD_TYPE_GF));
}

// P3-2 curl noise：把 uNoise 的 R/G/B 三通道当成三个潜在场，取旋度得到无散速度场。
// 前向差分，4 次采样；只做视觉伪对流，不是真实 CFD（不求解 Navier-Stokes）。
vec3 curlNoise(vec3 p, float e) {
  vec3 c  = texture(uNoise, p).rgb;
  vec3 px = texture(uNoise, p + vec3(e, 0.0, 0.0)).rgb;
  vec3 py = texture(uNoise, p + vec3(0.0, e, 0.0)).rgb;
  vec3 pz = texture(uNoise, p + vec3(0.0, 0.0, e)).rgb;
  float invE = 1.0 / e;
  return vec3((py.z - c.z) - (pz.y - c.y),
              (pz.x - c.x) - (px.z - c.z),
              (px.y - c.y) - (py.x - c.x)) * invE;
}

// =============================================================
// E3 多形态云（地球）：一张天气图分区 + 单云壳内按归一化高度 t 分三段，
// 每段调用不同密度函数，固定权重相加（不随时间做 sin 混合，避免"变糊再变回来"）。
//
// 云类型与天气图/高度的对应（9 类真实云形态见 文档/云形态截图）：
//   低层 t≈0~0.30：
//     ③ 海洋层积云-闭胞  —— 海洋 + 副热带 + 高气压区，厚云盖 + 细缝
//     ④ 海洋层积云-开胞  —— 海洋 + 副热带 + 低压区，蜂窝边上有云、胞心晴
//     ⑤ 积云街           —— 海洋热带/中纬信风带，沿纬圈拉长的条带
//     ⑨ 陆地热力积云     —— 陆地 + 对流潜势，小团蓬松积云
//   中层 t≈0.22~0.82：
//     ① 锋面云带         —— 中纬风暴轴/ITCZ，斜向拉长的云带（中下层）
//     ② 厚层状云盾       —— 大尺度云盾区，大块平滑厚云盖（中上层）
//   整层（低→高）：
//     ⑥ 深对流 + 砧状云  —— 热带/陆地潜势高值区，窄核心柱 + 高层铺开的砧
//   高层 t≈0.62~1.00：
//     ⑦ 高空卷云         —— 高空强风切变拉出的细丝
//     ⑧ 薄层状云幕       —— 高层平滑薄纱
//
// 天气图 uWeather（1024×512 RGBA8，等价柱投影，行0=北极、列0=180°W）：
//   R = 锋面带/大尺度云带   G = 低层云量   B = 深对流潜势   A = 高层云量
// 局地形态用 uNoise（128³ Perlin+Worley）与 uWorley（128³ F1/F2/F2-F1/胞格随机）。
// =============================================================

// 云量滑块对天气图门槛的整体平移：云量越高门槛越低
float coverShift(float c) { return (0.5 - c) * 0.28; }

// 球面方向 → 固定等距柱 UV（不随时间移动）：给海陆掩膜、地表贴图这类固连地表的纹理用
vec2 sphereUV(vec3 dir) {
  // 经度向东（+lon）对应贴图 u 增大；星球固连系里 +lon 在 -Z 方向，所以这里取负号
  float u = 0.5 - atan(dir.z, dir.x) / (2.0 * PI);
  float v = 0.5 - asin(clamp(dir.y, -1.0, 1.0)) / PI;
  return vec2(u, v);
}

// 球面方向 → 天气图等距柱 UV；随时间 ph 缓慢东移（天气系统演变，不是整体贴图平移）
// 海陆掩膜/地表绝不能用这个带漂移的 UV，否则陆地会在云分类里随时间“滑动”
vec2 weatherUV(vec3 dir, float ph) {
  vec2 uv = sphereUV(dir);
  // H0：地面视角把天气漂移按 uWeatherDriftScale 缩放（默认远小于轨道演示，避免 58 km/s 相对地面狂飙）
  uv.x = fract(uv.x + ph * 0.18 * uWeatherDriftScale);   // uWeather 为 REPEAT 采样，fract 只是长时运行保精度
  return uv;
}

// 低层云：③ 闭胞 / ④ 开胞 / ⑤ 云街 / ⑨ 陆地热力积云
// E3-v2：门控上移 + 低层剖面收窄，各形态分别定密度，避免一整片白块盖住纹理。
// p=云内采样点，radial=单位球面法线，t=高度归一化（0云底1云顶），c=云量，W=天气图，land=海陆(1陆0海)
float lowCloudDensity(vec3 p, vec3 radial, float t, float ph, float c, vec4 W, float land) {
  // 边界层低云：只占 t≈0~0.17（云底 1.3km 上方约 3km 内），不再一路顶到中层的 0.36
  float prof = smoothstep(0.0, 0.025, t) * (1.0 - smoothstep(0.09, 0.17, t));
  if (prof <= 0.001) return 0.0;

  float shift = coverShift(c);
  float sea = 1.0 - land;
  float lowGate = smoothstep(0.20 + shift, 0.55 + shift, W.g);
  // 陆地积云用 G、B 的较大值单独过门，避免被海洋 G 通道的低值一刀切没
  float landGate = smoothstep(0.25 + shift, 0.58 + shift, max(W.g, W.b));
  if (sea * lowGate + land * landGate <= 0.002) return 0.0;

  // 一次采样拿形状 (R=fBm) 和侵蚀细节 (G/B/A=Worley 6/12/24)
  vec4 n = texture(uNoise, p * 2.0 + vec3(0.30, 0.08, 0.18) * ph);
  float f = n.r;
  float det = n.g * 0.60 + n.b * 0.30 + n.a * 0.10;

  // 局地云团斑块：低频 fBm + 中尺度 fBm 一起切，云区内部露出晴空缝隙、大云盖也不连成一整片
  float lo = 0.40 - 0.08 * c;
  float patchy = smoothstep(lo, lo + 0.28, f);
  vec4 nm = texture(uNoise, p * 3.6 + vec3(0.17, 0.24, 0.09) * ph + vec3(1.7, 2.9, 0.6));
  patchy *= 0.35 + 0.65 * smoothstep(0.38, 0.62, nm.r);

  float dens = 0.0;

  // ---------------- 海洋低云 ③④⑤ ----------------
  if (sea * lowGate > 0.002) {
    float alat = abs(radial.y);   // |sin 纬度|
    // 副热带（约 10°~50°）是层积云主场；赤道/中纬是信风云街
    float subtrop = smoothstep(0.14, 0.30, alat) * (1.0 - smoothstep(0.55, 0.72, alat));
    // 大尺度分区：缓慢变化的正弦场决定闭胞/开胞（固定权重，不做时间淡入淡出）
    float zone = 0.5 + 0.5 * sin(radial.x * 3.1 + radial.z * 2.3 + ph * 0.13);
    float zClosed = smoothstep(0.40, 0.66, zone);
    float wClosed = subtrop * zClosed;
    float wOpen = subtrop * (1.0 - zClosed);
    float wStreet = (1.0 - subtrop) * (1.0 - smoothstep(0.62, 0.82, alat));
    float lowLat = 1.0 - smoothstep(0.70, 0.88, alat);   // 极地低云压掉，避免高纬大白盖

    float pat = 0.0;

    // ③ 闭胞：细密鹅卵石云甲板，胞边界留细缝，内部保留较高密度
    if (wClosed > 0.01) {
      vec4 wl = texture(uWorley, p * 7.0 + vec3(0.18, 0.03, 0.11) * ph);
      float crack = wl.b + 0.14 * (n.g - 0.5) + 0.06 * (n.r - 0.5);
      float deck = smoothstep(0.015, 0.090, crack);
      pat += wClosed * mix(0.30, 1.0, deck) * (0.85 + 0.15 * wl.a) * 1.15;
    }
    // ④ 开胞：更大一点的蜂窝，胞壁成云环、胞心挖空露海面
    if (wOpen > 0.01) {
      vec4 wl2 = texture(uWorley, p * 5.2 + vec3(0.24, 0.02, 0.09) * ph + vec3(2.7, 4.1, 1.3));
      float ring = 1.0 - smoothstep(0.02, 0.22, wl2.b + 0.05 * (n.b - 0.5));
      ring *= 0.35 + 0.65 * smoothstep(0.22, 0.52, n.g);   // 用噪声把闭合环打断成云弧
      pat += wOpen * ring * (0.55 + 0.45 * wl2.a) * 1.05;
    }
    // ⑤ 云街：沿纬圈强拉长的细条带，密度约为闭胞的一半
    if (wStreet > 0.01) {
      vec3 qs = vec3(p.x * 2.6, p.y * 10.0, p.z * 2.6) + vec3(0.28, 0.05, 0.14) * ph;
      vec4 ns = texture(uNoise, qs);
      float streak = smoothstep(0.40, 0.64, ns.r) * (0.55 + 0.45 * ns.g);
      pat += wStreet * streak * 0.65;
    }

    float sil = patchy * pat;
    sil = remap01(sil, det * 0.25, 1.0);
    dens += sea * lowGate * (0.30 + 0.70 * lowLat) * sil * 4.8;
  }

  // ---------------- ⑨ 陆地热力/地形积云 ----------------
  if (land * landGate > 0.002) {
    float heat = smoothstep(0.08 + shift, 0.40 + shift, W.b);
    // 小团蓬松：Worley 胞心做孤立圆顶，但用噪声扭曲采样坐标、拉宽软边并压低权重，
    // 避免在轨道近景里变成一颗颗人工圆形白点（原为硬边圆顶 + 5.0 密度）
    vec4 wl3 = texture(uWorley, p * 9.0 + (n.gba - 0.5) * 0.32 + vec3(0.20, 0.05, 0.12) * ph);
    float core = 1.0 - smoothstep(0.04, 0.64, wl3.r);
    float loL = 0.42 - 0.10 * c;
    float puff = core * smoothstep(loL, loL + 0.34, f);
    puff = remap01(puff, det * 0.30, 1.0);
    puff *= 0.40 + 0.60 * smoothstep(0.30, 0.66, n.b);   // 再打碎边界，避免圆点轮廓
    dens += land * landGate * (0.35 + 0.65 * heat) * puff * (0.75 + 0.25 * wl3.a) * 1.7;
  }

  return dens * prof;
}

// 中层云：① 锋面云带 / ② 厚层状云盾
// E3-v2：门控上移到通道高值区，云带变窄、云盾变局部；剖面收窄并降低总消光。
float midCloudDensity(vec3 p, vec3 radial, float t, float ph, float c, vec4 W) {
  float shift = coverShift(c);
  float dens = 0.0;

  // ① 锋面云带：中下层，沿锋面斜向拉长，门控只用 R 的高值带
  float profFront = smoothstep(0.14, 0.24, t) * (1.0 - smoothstep(0.42, 0.56, t));
  float frontGate = smoothstep(0.22 + shift, 0.56 + shift, W.r);
  if (profFront > 0.001 && frontGate > 0.002) {
    vec3 qf = vec3(p.x * 2.4 + p.z * 0.8, p.y * 2.0, p.z * 2.4 - p.x * 0.8)
            + vec3(0.32, 0.06, 0.20) * ph;
    vec4 nf = texture(uNoise, qf);
    float lo = 0.42 - 0.06 * c;
    float band = smoothstep(lo, lo + 0.20, nf.r);
    float det = nf.g * 0.65 + nf.b * 0.35;
    float sil = remap01(band, det * 0.28, 1.0);
    float belt = 0.45 + 0.55 * smoothstep(0.16, 0.36, abs(radial.y));   // 锋面更偏中纬，热带不完全没
    dens += frontGate * belt * sil * profFront * 3.0;
  }

  // ② 厚层状云盾：中上层大块平滑云盖，用 R+A 的组合场截成少量云盾区
  float profShield = smoothstep(0.32, 0.42, t) * (1.0 - smoothstep(0.66, 0.78, t));
  float shieldField = 0.60 * W.r + 0.40 * W.a;
  float shieldGate = smoothstep(0.24 + shift, 0.58 + shift, shieldField);
  if (profShield > 0.001 && shieldGate > 0.002) {
    vec4 ns = texture(uNoise, p * 1.35 + vec3(0.22, 0.04, 0.13) * ph);
    float lo = 0.42 - 0.06 * c;
    float sheet = smoothstep(lo, lo + 0.22, ns.r);
    vec4 ns2 = texture(uNoise, p * 3.2 + vec3(0.11, 0.19, 0.27) * ph + vec3(0.9, 3.7, 2.1));
    sheet *= 0.28 + 0.72 * smoothstep(0.38, 0.62, ns2.r);   // 把大云盾切成几个中等尺度的云团
    float det = ns.g * 0.60 + ns.b * 0.40;
    float sil = remap01(sheet, det * 0.22, 1.0);
    float belt = 0.50 + 0.50 * smoothstep(0.14, 0.34, abs(radial.y));   // 云盾多在温带/高纬
    dens += shieldGate * belt * sil * profShield * 3.0;
  }

  return dens;
}

// ⑥ 深对流：低层到中层一根致密柱体，高层往四周铺成薄砧状云
// E3-v2：只在 B 高值区（少量热带/陆地爆发点）出现，柱身收窄、砧部压薄。
float deepConvectionDensity(vec3 p, vec3 radial, float t, float ph, float c, vec4 W) {
  float trunk = smoothstep(0.02, 0.08, t) * (1.0 - smoothstep(0.58, 0.72, t));
  float anvil = smoothstep(0.68, 0.78, t) * (1.0 - smoothstep(0.90, 0.97, t));
  if (trunk + anvil <= 0.001) return 0.0;

  float shift = coverShift(c);
  float gate = smoothstep(0.28 + shift, 0.60 + shift, W.b);
  float tropW = 1.0 - smoothstep(0.30, 0.55, abs(radial.y));   // 深对流集中在低纬
  gate *= 0.25 + 0.75 * tropW;
  if (gate <= 0.002) return 0.0;

  // 核心：F1 越小越贴近对流单体中心；一次 Worley + 一次噪声；用噪声扭一下胞心坐标打破正圆
  vec4 nc = texture(uNoise, p * 3.6 + vec3(0.22, 0.05, 0.12) * ph);
  vec4 wc = texture(uWorley, p * 2.6 + (nc.gba - 0.5) * 0.22 + vec3(0.18, 0.02, 0.10) * ph);
  float core = 1.0 - smoothstep(0.04, 0.58, wc.r);          // 软边核心，只有单体中心成云
  float cluster = smoothstep(0.42, 0.64, nc.r);             // 把 B 大团块截成孤立对流单体，团外直接清零
  float billow = smoothstep(0.30, 0.62, nc.r * 0.7 + nc.g * 0.4);
  float det = nc.b * 0.5 + nc.a * 0.5;

  float dens = 0.0;
  if (trunk > 0.001) {
    float body = core * cluster * (0.50 + 0.50 * billow);
    body = remap01(body, det * 0.26, 1.0);
    dens += trunk * body * 2.1;
  }
  if (anvil > 0.001) {
    // 砧：绕在对流单体周围的一圈松散薄云，密度压到半透明
    float fan = (1.0 - smoothstep(0.06, 0.58, wc.r)) * cluster * (0.45 + 0.55 * nc.b);
    fan = remap01(fan, nc.g * 0.26, 1.0);
    dens += anvil * fan * 0.55;
  }
  return gate * dens;
}

// 高层云：⑦ 高空卷云 + ⑧ 薄层状云幕
// E3-v2：体积密度压到半透明量级，卷云是细丝、薄幕是零散薄纱，不能变成厚白幕。
float highCloudDensity(vec3 p, vec3 radial, float t, float ph, float c, vec4 W) {
  float prof = smoothstep(0.64, 0.76, t) * (1.0 - smoothstep(0.92, 1.0, t));
  if (prof <= 0.001) return 0.0;

  float shift = coverShift(c);
  float hfield = 0.75 * W.a + 0.25 * W.r;
  float gate = smoothstep(0.24 + shift, 0.54 + shift, hfield);
  if (gate <= 0.002) return 0.0;

  // ⑦ 卷云：高频各向异性 fBm 拉出半透明细丝
  vec3 qf = vec3(p.x * 5.6 + p.z * 1.8, p.y * 1.5, p.z * 5.6 - p.x * 1.8)
          + vec3(0.42, 0.06, 0.22) * ph;
  vec4 nf = texture(uNoise, qf);
  float lo = 0.40 - 0.05 * c;
  float fiber = smoothstep(lo, lo + 0.18, nf.r) * (0.40 + 0.60 * nf.g);
  float wisp = remap01(fiber, nf.b * 0.20, 1.0);

  // ⑧ 薄幕：低频平滑薄云，阈值抬高成零散小块
  vec4 nv = texture(uNoise, p * 1.1 + vec3(0.30, 0.05, 0.12) * ph + vec3(3.1, 1.7, 2.3));
  float veil = smoothstep(0.44, 0.72, nv.r) * 0.48;

  float dens = wisp * 2.6 + veil * 0.60;
  return gate * prof * dens;
}

// 旧的单层单形态云密度：火星 / 土卫六继续用它，保证两颗星球原有观感不被 E3 改坏
float cloudDensityLegacy(vec3 p, float r, float t, float ph) {
  float lift = P_EVO_LIFT * (0.6 * sin(ph * P_EVO_LIFT_FREQ)
                           + 0.4 * sin(ph * P_EVO_LIFT_FREQ * 0.4187 + 1.7));
  float tt = clamp(t + lift, 0.0, 1.0);

  float profile = smoothstep(0.0, P_CLOUD_PROFILE_BOTTOM, tt) * pow(1.0 - tt, P_CLOUD_PROFILE_EXP);

  vec3 radial = p / r;
  vec3 wind = curlNoise(p * P_ADVECT_FREQ + P_ADVECT_DRIFT * ph, P_ADVECT_EPS) * P_ADVECT_AMP;
  wind -= radial * dot(wind, radial);
  wind += radial * P_ADVECT_UP;
  vec3 pp = p + wind * P_ADVECT_DT;

  vec3 advA = P_EVO_DRIFT * ph;
  vec3 advB = P_EVO_DRIFT_B * ph;
  vec4 n1a = texture(uNoise, pp * P_FBM_FREQ.x + advA);
  vec4 n1b = texture(uNoise, pp * P_FBM_FREQ.x * 1.17 + advB + vec3(0.37, 0.11, 0.53));
  vec4 n1 = mix(n1a, n1b, P_EVO_SHEAR);
  vec4 n2 = texture(uNoise, pp * P_FBM_FREQ.y + advA * 1.3);
  vec4 n3 = texture(uNoise, pp * P_FBM_FREQ.z + advA * 1.6);
  float fbm = n1.r * P_FBM_W.x + n2.r * P_FBM_W.y + n3.r * P_FBM_W.z;
  fbm /= (P_FBM_W.x + P_FBM_W.y + P_FBM_W.z);

  float c = clamp(uCloudCover, 0.0, 1.0);
  float lo = 0.87 - 0.54 * c;
  float shape = pow(remap01(fbm, lo, lo + max(1.0 - lo, 0.02)), 0.75);

  float base = shape * profile;
  float detail = n1.g * 0.625 + n1.b * 0.25 + n1.a * 0.125;
  float strength = mix(P_EROSION_STRENGTH.x, P_EROSION_STRENGTH.y, base);
  float eroded = remap01(base, detail * strength, 1.0);
  return eroded * cloudTypeMix(tt).x;
}

// H3/H4：异星云形态（数据驱动 PlanetProfile.cloudStyle）
//   1 = 火星水冰卷云/沙尘条带（条带状薄云，受天气图调制）
//   2 = 土卫六甲烷对流积云（团块状、边界较清晰）
//   3 = 金星硫酸云盖（全球连续厚云盖 + 大尺度起伏）
//   4 = 自定义/金属云（更紧的穹顶积云，可配合金属色 tint 使用）
float cloudDensityAlien(vec3 bp, float r, float t, float ph, int style) {
  float c = clamp(uCloudCover, 0.0, 1.0);
  if (c <= 0.001) return 0.0;
  if (t <= 0.0 || t >= 1.0) return 0.0;
  vec3 slow = vec3(0.006, 0.002, 0.004) * ph;
  vec4 W = texture(uWeather, weatherUV(normalize(bp), ph));
  float dens = 0.0;

  if (style == 1) {
    // 火星（第 9 轮重做）：稀薄水冰云丝，集中在中上层；阈值高、门控严，绝大部分天空留白给黄白尘霾
    // 旧版 3 层 2400 级高频 + 低阈值 + 3.2 倍率 → 满天放射状噪点，从轨道看像土卫六积云
    float prof = smoothstep(0.0, 0.25, t) * pow(max(1.0 - t, 0.0), 0.70);
    vec4 n1 = texture(uNoise, bp * vec3(260.0, 420.0, 95.0) + slow * 2.0);
    vec4 n2 = texture(uNoise, bp * vec3(590.0, 710.0, 215.0) - slow * 3.1 + vec3(1.7, 0.3, 2.1));
    float f = n1.r * 0.62 + n2.r * 0.38;
    float lo = 1.02 - 0.55 * c;                                   // c=0.09 → lo≈0.97，c=0.51(面板满一半)才明显成片
    float shape = pow(remap01(f, lo, lo + 0.14), 1.25);
    float gate = smoothstep(0.42, 0.80, W.g * 0.7 + W.a * 0.3);   // 只有天气图上的冰云带才长云
    dens = prof * shape * (0.08 + 0.92 * gate) * 1.4;
  } else if (style == 2) {
    // 土卫六甲烷云：孤立对流团 + 圆顶，天气图决定云团分布
    float lift = P_EVO_LIFT * 0.5 * (0.6 * sin(ph * P_EVO_LIFT_FREQ) + 0.4 * sin(ph * P_EVO_LIFT_FREQ * 0.4187 + 1.7));
    float tt = clamp(t + lift, 0.0, 1.0);
    float prof = smoothstep(0.0, 0.18, tt) * pow(max(1.0 - tt, 0.0), 0.62);
    vec4 n1 = texture(uNoise, bp * 360.0 + slow * 2.2);
    vec4 n2 = texture(uNoise, bp * 760.0 - slow * 3.0 + vec3(0.7, 1.3, 2.2));
    vec4 w = texture(uWorley, bp * 680.0 + slow * 2.6);
    vec4 n3 = texture(uNoise, bp * 1520.0 + slow * 4.6 + vec3(2.4, 0.8, 1.1));
    float f = n1.r * 0.42 + n2.r * 0.26 + n3.r * 0.16 + (1.0 - w.r) * 0.16;
    float lo = 0.70 - 0.44 * c;
    float shape = pow(remap01(f, lo, lo + 0.28), 1.0);
    float cluster = smoothstep(0.16, 0.60, W.g);
    dens = prof * shape * (0.35 + 0.95 * cluster) * 3.0;
  } else if (style == 3) {
    // 金星：近乎全球连续的硫酸云盖，大尺度柔和起伏，几乎不留蓝天缝
    float prof = smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.86, 1.0, t)) * (0.70 + 0.30 * sin(t * PI));
    vec4 n1 = texture(uNoise, bp * vec3(55.0, 120.0, 42.0) + slow);
    vec4 n2 = texture(uNoise, bp * vec3(150.0, 290.0, 115.0) - slow * 1.7 + vec3(0.4, 1.1, 2.3));
    vec4 n3 = texture(uNoise, bp * vec3(390.0, 760.0, 300.0) + slow * 3.1 + vec3(2.0, 0.2, 1.4));
    vec4 wb = texture(uWorley, bp * vec3(210.0, 420.0, 170.0) - slow * 2.0);
    float f = n1.r * 0.46 + n2.r * 0.28 + n3.r * 0.16 + (1.0 - wb.r) * 0.10;
    float coverW = smoothstep(0.10, 0.82, c);
    float shape = mix(0.35, 1.0, coverW) * (0.30 + 1.15 * f);
    dens = clamp(prof * shape * 2.6, 0.0, 8.0);
  } else {
    // style 4：自定义 / 金属蒸气云，致密穹顶积云（tint 决定金属色泽）
    float lift = P_EVO_LIFT * 0.5 * sin(ph * P_EVO_LIFT_FREQ);
    float tt = clamp(t + lift, 0.0, 1.0);
    float prof = smoothstep(0.0, 0.16, tt) * pow(max(1.0 - tt, 0.0), 0.55);
    vec4 n1 = texture(uNoise, bp * 430.0 + slow * 2.4);
    vec4 n2 = texture(uNoise, bp * 900.0 - slow * 3.2 + vec3(1.1, 2.4, 0.5));
    vec4 w = texture(uWorley, bp * 820.0 + slow * 2.8);
    vec4 n3 = texture(uNoise, bp * 1750.0 + slow * 5.2 + vec3(0.4, 1.9, 2.7));
    float f = n1.r * 0.40 + n2.r * 0.26 + n3.r * 0.14 + (1.0 - w.r) * 0.20;
    float lo = 0.68 - 0.44 * c;
    float shape = pow(remap01(f, lo, lo + 0.28), 0.95);
    float cluster = 0.45 + 0.55 * smoothstep(0.24, 0.70, W.b * 0.5 + W.g * 0.5);
    dens = prof * shape * cluster * 2.8;
  }
  return clamp(dens, 0.0, 8.0);
}

// P1：云密度改以「星球固连坐标 bp + 半径 r」为输入，供近地局部路径直接构造，
// 不再经过 worldToPlanet(ro + rd*t) 的 1.0+米 浮点抵消。
float cloudDensityPlanet(vec3 bp, float r, float time) {
  // 云层内归一化高度 t：0 = 云底，1 = 云顶
  float t = (r - profCloudBottom()) / (profCloudTop() - profCloudBottom());

  // 真实秒数换算出的演化时钟：调用方传 uTime * P_EVO_SPEED，交互不会重置
  float ph = time;

  // H3：非地球走数据驱动异星云形态；地球 E3 风格保持逐位不变
  int style = profCloudStyle();
  if (style > 0) return cloudDensityAlien(bp, r, t, ph, style);

  // 地球 E3：多形态同步模拟（E3-v2 稀疏门控/分级消光）
  float c = clamp(uCloudCover, 0.0, 1.0);
  float coverGain = smoothstep(0.0, 0.80, c);   // 云量 0 时彻底晴空，0.5 约 0.68
  if (coverGain <= 0.001) return 0.0;

  // 云量滑块轻微改变云层厚度感（lift 很小，保持底平顶蓬）
  float lift = P_EVO_LIFT * 0.5 * (0.6 * sin(ph * P_EVO_LIFT_FREQ)
                                 + 0.4 * sin(ph * P_EVO_LIFT_FREQ * 0.4187 + 1.7));
  float tt = clamp(t + lift, 0.0, 1.0);

  vec3 radial = bp / r;
  vec2 wuv = weatherUV(radial, ph);
  vec4 W = texture(uWeather, wuv);
  // 海陆掩膜是固连地理，必须用不漂移的球面 UV（此前误用 wuv 导致陆地随时间滑动）
  float land = smoothstep(0.25, 0.75, textureLod(uLandMask, sphereUV(radial), 2.0).r);

  float dens = 0.0;
  if (tt < 0.22) dens += lowCloudDensity(bp, radial, tt, ph, c, W, land);
  if (tt > 0.12 && tt < 0.82) dens += midCloudDensity(bp, radial, tt, ph, c, W);
  if (tt > 0.62) dens += highCloudDensity(bp, radial, tt, ph, c, W);
  if (tt > 0.02 && tt < 0.98) dens += deepConvectionDensity(bp, radial, tt, ph, c, W);

  return clamp(dens * coverGain, 0.0, 8.0);
}

float cloudDensity(vec3 p, float time) {
  // 注意 CLOUD_BOTTOM/TOP 是绝对半径（1.0002～1.0030），不是离地高度。
  // 用半径比，不要用 p.y —— 行星是圆的，赤道和两极得一样高
  float r = length(p);
  if (r < profCloudBottom() || r > profCloudTop()) return 0.0;

  // 星球自转：把世界采样点转成星球固连坐标，云和天气图跟着地表一起转
  vec3 bp = worldToPlanet(p);
  return cloudDensityPlanet(bp, r, time);
}
// [/CLOUD_DENSITY]

// P2 近地三层局部云细节（全部按行星固连坐标 bp 采样，随地表/云系一起转）：
//   ① 大团层：uNoise 72/155 的 Perlin fBm 切出 10~50 km 级云团和团间蓝天缝；
//   ② billow 层：uWorley 310/620/1240 的 F1 胞心做三级圆顶（2.6/1.3/0.6 km 级），负责蓬松花椰菜轮廓与云顶起伏；
//   ③ 边缘侵蚀：uNoise 920/1400 的 fBm（远处 20~55 km 淡出）+ 贴脸 5200 高频层（4~14 km 淡出），
//      只用 fBm 的 R 通道做不规则碎边，避免 Worley 圆形胞格在云边切出圆盘。
// 同时用大团/billow 噪声抬降“有效云顶高度”，打破球形云壳；远处 80~180 km 淡出回 E3 基础密度。
float cloudDensityNear(vec3 bp, float r, float time, float distKm) {
  // 第 9 轮：异星（火星/土卫六/金星/自定义）不套地球积云的 billow 团块和碎边细节，直接用自身形态密度
  if (profCloudStyle() != 0) return cloudDensityPlanet(bp, r, time);
  float bottom = profCloudBottom();
  float top = profCloudTop();
  float H = max(top - bottom, 1e-5);
  if (r < bottom - H * 0.08 || r > top + H * 0.08) return 0.0;
  float t0 = (r - bottom) / H;
  vec3 slow = vec3(0.008, 0.003, 0.010) * time;

  // ① 大团场（约 15~50 km 团块）
  vec4 bA = texture(uNoise, bp * 72.0 + slow);
  vec4 bB = texture(uNoise, bp * 155.0 - slow * 1.6 + vec3(1.3, 2.1, 0.7));
  float bigF = bA.r * 0.58 + bB.r * 0.42;

  // ② billow：胞心 (F1 小) 圆顶 1，胞壁 0（约 1.3~2.6 km 蓬松团）
  vec3 warpA = (bA.gbr - 0.5) * 0.38;
  vec3 warpB = (bB.gbr - 0.5) * 0.55;
  vec4 wA = texture(uWorley, bp * 310.0 + warpA + slow * 2.0);
  vec4 wB = texture(uWorley, bp * 620.0 + warpB + vec3(1.9, 0.3, 2.7) - slow * 1.4);
  vec4 wC = texture(uWorley, bp * 1240.0 + warpB * 0.7 + vec3(0.8, 2.4, 1.1) + slow * 3.0);
  float domeA = 1.0 - smoothstep(0.08, 0.42, wA.r);
  float domeB = 1.0 - smoothstep(0.10, 0.42, wB.r);
  float domeC = 1.0 - smoothstep(0.10, 0.42, wC.r);
  float billow = (domeA * 0.42 + domeB * 0.33 + domeC * 0.25) * mix(0.65, 1.05, bA.g);

  // 云顶起伏：底部保持近似平，越往上起伏越大；有效高度偏移约 ±0.8~1 km
  float topW = smoothstep(0.06, 0.16, t0);
  float topVar = ((bA.g - 0.5) * 1.05 + (bB.g - 0.5) * 0.40) * 0.032
               + (billow - 0.24) * 0.065 + (domeC - 0.28) * 0.022;
  float tEff = t0 + topVar * topW;
  if (tEff <= 0.0 || tEff >= 1.03) return 0.0;
  float rEff = bottom + tEff * H;
  float base = cloudDensityPlanet(bp, rEff, time);
  if (base <= 0.001) return 0.0;

  // ③ 边缘侵蚀高频层（远处 20~55 km 淡出，淡出后省掉纹理采样）
  float wBig = 1.0 - smoothstep(80.0, 180.0, distKm);
  float wBillow = 1.0 - smoothstep(55.0, 140.0, distKm);
  float wEdge = 1.0 - smoothstep(20.0, 55.0, distKm);
  float edgeF = 0.5;
  float edgeHi = 0.5;
  float wEdgeHi = 1.0 - smoothstep(4.0, 14.0, distKm);
  if (wEdge > 0.001) {
    vec4 eA = texture(uNoise, bp * 920.0 + slow * 3.0 + vec3(3.7, 1.1, 2.2));
    vec4 eB = texture(uNoise, bp * 1400.0 - slow * 2.2 + vec3(0.4, 2.8, 1.6));
    // 只用 fBm 通道（.r）做不规则侵蚀，不能拿 Worley 通道（.g）——那会在云边切出一块块圆盘；
    // 128³ fBm 值域被压到 0.35~0.65，必须重新拉开对比，否则云边会软成一片雾
    edgeF = clamp((eA.r * 0.55 + eB.r * 0.45 - 0.34) / 0.32, 0.0, 1.0);
    // 贴脸（<10 km）再加一层 ~50~400 m 的细侵蚀，让近景云边不是百像素大软团
    if (wEdgeHi > 0.001) {
      vec4 eC = texture(uNoise, bp * 5200.0 - slow * 4.0 + vec3(2.1, 3.3, 0.9));
      edgeHi = clamp((eC.r - 0.34) / 0.30, 0.0, 1.0);
      edgeF = mix(edgeF, edgeHi, wEdgeHi * 0.60);
    }
  }
  float bigRF = clamp((bigF - 0.34) / 0.32, 0.0, 1.0);

  // 大团 + 高频 fBm 合成窄阈值场：边缘不规则碎裂；billow 只负责云顶起伏与疏密，不进边界阈值，
  // 否则从云下仰视时 Worley 圆形胞格会在云底切出一圈圈圆环。
  float outerField = bigRF * 0.62 + edgeF * 0.38;
  float outer = smoothstep(0.44, 0.50, outerField);
  float nearW = max(wBig, wBillow);
  float d = base * mix(1.0, mix(0.04, 1.0, outer) * 8.0, nearW);
  d *= mix(0.72, 1.25, clamp(billow, 0.0, 1.0));
  d *= mix(1.0, mix(0.70, 1.26, edgeHi), wEdgeHi * 0.75);
  return clamp(d, 0.0, 12.0);
}

const int NEAR_BASE_K = 16;
float gNearBaseTab[NEAR_BASE_K];
// 本帧射线累计的云密度路径积分（归一化半径单位）：用于星空被云遮挡时给出更接近真实厚云的不透明度
float gNearCloudTau = 0.0;
// 与 cloudDensityNear 相同，但 E3 基础密度按射线粗采样表 gNearBaseTab 线性插值；
// 云顶起伏 tEff 改变有效高度后，把采样位置换算回射线上的对应点再查表，保持原高度剖面。
float cloudDensityNearCached(vec3 bp, float r, float time, float distKm,
                             float fracRay, float rSpan, float stepKm) {
  float bottom = profCloudBottom();
  float top = profCloudTop();
  float H = max(top - bottom, 1e-5);
  if (r < bottom - H * 0.08 || r > top + H * 0.08) return 0.0;
  float t0 = (r - bottom) / H;

  float bf0 = clamp(fracRay, 0.0, 1.0) * float(NEAR_BASE_K - 1);
  int i0 = int(floor(bf0));
  int i1 = min(i0 + 1, NEAR_BASE_K - 1);
  if (mix(gNearBaseTab[i0], gNearBaseTab[i1], bf0 - float(i0)) <= 0.001) return 0.0;

  vec3 slow = vec3(0.008, 0.003, 0.010) * time;
  // 第 9 轮：异星关闭地球积云的 billow 团块 / 大团阈值 / 高频碎边（之前火星薄云被套上这套细节 → 满天噪点）
  float alienOff = (profCloudStyle() == 0) ? 1.0 : 0.0;

  float wBig = (1.0 - smoothstep(80.0, 180.0, distKm)) * alienOff;
  float wBillow = (1.0 - smoothstep(55.0, 140.0, distKm)) * alienOff;
  float wEdge = (1.0 - smoothstep(20.0, 55.0, distKm)) * alienOff;
  float wEdgeHi = (1.0 - smoothstep(4.0, 14.0, distKm)) * alienOff;
  // 第 8 轮：按「当前步长」做细节 LOD——步长超过该层特征尺度时就淡出这层噪声（配合减少步数，防粗步长走样成白点）
  // 只对掠云生效；Surface/Cine 非掠云路径保持第 7 轮行为（lodEdge = lodBillow = 1）
  float lodEdge = uSkimOn ? (1.0 - smoothstep(0.03, 0.12, stepKm)) : 1.0;     // 边缘细节（35~100 m 尺度）
  float lodBillow = uSkimOn ? (1.0 - smoothstep(0.02, 0.08, stepKm)) : 1.0;   // billow 团块（10~40 m 尺度）
  float nearW = max(wBig, wBillow) * lodBillow;
  float billowFade = (1.0 - smoothstep(45.0, 120.0, distKm)) * lodBillow * alienOff;
  float wEdgeEff = wEdge * lodEdge;

  vec4 bA = texture(uNoise, bp * 72.0 + slow);
  vec4 bB = texture(uNoise, bp * 155.0 - slow * 1.6 + vec3(1.3, 2.1, 0.7));
  float billow = 0.25;
  float domeC = 0.28;
  // 第 7 轮：>120 km 外 billow/outer 权重都为 0，跳过 3 次 Worley 采样（省 3 次纹理取样/步，抵消加密步数的开销）
  if (nearW > 0.001 || billowFade > 0.001) {
    vec3 warpA = (bA.gbr - 0.5) * 0.38;
    vec3 warpB = (bB.gbr - 0.5) * 0.55;
    vec4 wA = texture(uWorley, bp * 310.0 + warpA + slow * 2.0);
    vec4 wB = texture(uWorley, bp * 620.0 + warpB + vec3(1.9, 0.3, 2.7) - slow * 1.4);
    vec4 wC = texture(uWorley, bp * 1240.0 + warpB * 0.7 + vec3(0.8, 2.4, 1.1) + slow * 3.0);
    float domeA = 1.0 - smoothstep(0.08, 0.42, wA.r);
    float domeB = 1.0 - smoothstep(0.10, 0.42, wB.r);
    domeC = 1.0 - smoothstep(0.10, 0.42, wC.r);
    billow = (domeA * 0.42 + domeB * 0.33 + domeC * 0.25) * mix(0.65, 1.05, bA.g);
  }

  float topW = smoothstep(0.06, 0.16, t0);
  float topVar = ((bA.g - 0.5) * 1.05 + (bB.g - 0.5) * 0.40) * 0.032
               + (billow - 0.24) * 0.065 + (domeC - 0.28) * 0.022;
  float tEff = t0 + topVar * topW;
  if (tEff <= 0.0 || tEff >= 1.03) return 0.0;

  float fracBase = fracRay;
  if (abs(rSpan) > 1e-5) fracBase = clamp(fracRay + (tEff - t0) * H / rSpan, 0.0, 1.0);
  float bf = fracBase * float(NEAR_BASE_K - 1);
  int b0 = int(floor(bf));
  int b1 = min(b0 + 1, NEAR_BASE_K - 1);
  float base = mix(gNearBaseTab[b0], gNearBaseTab[b1], bf - float(b0));
  if (base <= 0.001) return 0.0;

  float edgeF = 0.5;
  float edgeHi = 0.5;
  if (wEdgeEff > 0.001) {
    vec4 eA = texture(uNoise, bp * 920.0 + slow * 3.0 + vec3(3.7, 1.1, 2.2));
    vec4 eB = texture(uNoise, bp * 1400.0 - slow * 2.2 + vec3(0.4, 2.8, 1.6));
    edgeF = clamp((eA.r * 0.55 + eB.r * 0.45 - 0.34) / 0.32, 0.0, 1.0);
    if (wEdgeHi > 0.001) {
      vec4 eC = texture(uNoise, bp * 5200.0 - slow * 4.0 + vec3(2.1, 3.3, 0.9));
      edgeHi = clamp((eC.r - 0.34) / 0.30, 0.0, 1.0);
      edgeF = mix(edgeF, edgeHi, wEdgeHi * 0.60);
    }
    edgeF = mix(0.5, edgeF, lodEdge);   // 步长过大时边缘细节淡回中值（只保留大团轮廓）
  }
  float bigF = bA.r * 0.58 + bB.r * 0.42;
  float bigRF = clamp((bigF - 0.34) / 0.32, 0.0, 1.0);
  float outerField = bigRF * 0.62 + edgeF * 0.38;
  float outer = smoothstep(0.44, 0.50, outerField);
  float d = base * mix(1.0, mix(0.04, 1.0, outer) * 8.0, nearW);
  // 第 7 轮：billow 是 10~40 m 级高频细节，距离 >45 km 后单步已到 km 级，继续调制只会走样成闪烁颗粒；
  // 按距离淡出到 1（远处只剩平滑 base），近处细节保留，抹掉地平线白噪带。
  d *= mix(1.0, mix(0.72, 1.25, clamp(billow, 0.0, 1.0)), billowFade);
  d *= mix(1.0, mix(0.70, 1.26, edgeHi), wEdgeHi * 0.75 * lodEdge);
  return clamp(d, 0.0, 12.0);
}

// P2 近场太阳阴影用的廉价密度代理：取大团场 + 一层 billow + 相同的云顶起伏，
// 供 cloudNearShadowTau 在 32 km 内沿太阳方向做 5 段分层积分，得到比粗 LUT 更细的近场明暗。
float cloudDensityNearProxy(vec3 p, float r, float time) {
  if (profCloudStyle() != 0) return cloudDensityPlanet(worldToPlanet(p), r, time);   // 第 9 轮：异星代理 = 自身密度
  float bottom = profCloudBottom();
  float top = profCloudTop();
  float H = max(top - bottom, 1e-5);
  if (r < bottom - H * 0.08 || r > top + H * 0.08) return 0.0;
  float t = (r - bottom) / H;
  vec3 slow = vec3(0.008, 0.003, 0.010) * time;
  vec4 bA = texture(uNoise, p * 72.0 + slow);
  vec4 bB = texture(uNoise, p * 155.0 - slow * 1.6 + vec3(1.3, 2.1, 0.7));
  float bigF = bA.r * 0.58 + bB.r * 0.42;
  vec3 warpA = (bA.gbr - 0.5) * 0.38;
  vec4 wA = texture(uWorley, p * 310.0 + warpA + slow * 2.0);
  float billow = (1.0 - smoothstep(0.08, 0.42, wA.r)) * mix(0.65, 1.05, bA.g);
  // 与 cloudDensityNear 同一套云顶起伏：让代理也能看到一团团云顶的凸起和相互投影
  float topW = smoothstep(0.06, 0.16, t);
  float topVar = ((bA.g - 0.5) * 1.05 + (bB.g - 0.5) * 0.40) * 0.032
               + (billow - 0.24) * 0.065;
  float tEff = t + topVar * topW;
  if (tEff <= 0.0 || tEff >= 1.0) return 0.0;
  float bigRF = clamp((bigF - 0.34) / 0.32, 0.0, 1.0);
  float shape = mix(0.08, 1.0, smoothstep(0.40, 0.54, bigRF * 0.68 + billow * 0.32));
  float profLow = smoothstep(0.015, 0.070, tEff) * (1.0 - smoothstep(0.13, 0.20, tEff));
  float profMid = smoothstep(0.16, 0.30, tEff) * (1.0 - smoothstep(0.55, 0.75, tEff)) * 0.45;
  return (profLow + profMid) * shape * 3.6;
}

// 阴影专用更廉价代理：只取一层 uNoise，大团场/billow 借用其自带的多频 fBm+Worley 通道，
// 每段由 3 次纹理采样降到 1 次；仅 cloudNearShadowTau 使用，粗扫仍用原代理保持取景一致。
float cloudDensityNearShadowProxy(vec3 p, float r, float time) {
  float bottom = profCloudBottom();
  float top = profCloudTop();
  float H = max(top - bottom, 1e-5);
  if (r < bottom - H * 0.08 || r > top + H * 0.08) return 0.0;
  float t = (r - bottom) / H;
  vec3 slow = vec3(0.008, 0.003, 0.010) * time;
  vec4 bA = texture(uNoise, p * 72.0 + slow);
  // bA.r 是 fBm；G/B/A 是 Worley 6/12/24 的 1-F1（越接近胞心越大），直接当三级 billow 云顶
  float bigF = 0.5 + (bA.r - 0.5) * 0.72;
  float b6 = smoothstep(0.35, 0.85, bA.g);
  float b12 = smoothstep(0.35, 0.85, bA.b);
  float b24 = smoothstep(0.35, 0.85, bA.a);
  float billow = (b6 * 0.42 + b12 * 0.33 + b24 * 0.25) * mix(0.65, 1.05, bA.g);
  float topW = smoothstep(0.06, 0.16, t);
  float topVar = ((bA.g - 0.5) * 1.05 + (bA.a - 0.5) * 0.40) * 0.032
               + (billow - 0.24) * 0.065;
  float tEff = t + topVar * topW;
  if (tEff <= 0.0 || tEff >= 1.0) return 0.0;
  float bigRF = clamp((bigF - 0.34) / 0.32, 0.0, 1.0);
  float shape = mix(0.08, 1.0, smoothstep(0.40, 0.54, bigRF * 0.68 + billow * 0.32));
  float profLow = smoothstep(0.015, 0.070, tEff) * (1.0 - smoothstep(0.13, 0.20, tEff));
  float profMid = smoothstep(0.16, 0.30, tEff) * (1.0 - smoothstep(0.55, 0.75, tEff)) * 0.45;
  return (profLow + profMid) * shape * 3.6;
}

// [MULTI]
// P2-1-A 多散射查表。签名按契约 §4.5 固定：multScatter(h, cosSunAngle) -> vec3
//   h            ：采样点离地高度（行星半径单位）
//   cosSunAngle  ：dot(normalize(p), uSunDir)，-1 天底、+1 天顶
// 返回值是"多散射额外照亮系数"（三维色偏，地球偏蓝），主循环把它乘在
// 0.6/0.3 那套各向同性能量上 —— 也就是 LUT 负责"真实的多散射颜色/强度"，
// 兜底时给 1.0，画面与改前逐像素一致，方便单独验收 LUT 上线前后的差别。
vec3 multScatter(float h, float cosSunAngle) {
  // D1：uScatterLUT 现在存的是太阳透过率（RGB）+ 散射损失（A），不再当旧的
  // "多散射增益"纹理用。云里的二、三次散射继续走原来的 0.6/0.3 能量近似
  // （等价于这里的增益 = 1），保持 E3-v2 已验收的云观感不变。
  return vec3(1.0);
}
// [/MULTI]

// [CLOUD_SCATTER]
// 云散射。这一版只做"叠加"：把云的贡献加大气上，不做遮挡（A3.1 再改成正确的穿云顺序）

// 双 lobe 相位：前向 HG 尖峰（阳光穿过云滴的强前向散射）+ 0.25 各向同性（多次散射的近似）
// 银边：视线朝着太阳看（cosT → +1）时，光要穿过云才进眼睛，边缘比中心透光 —— 这时把前向瓣按角度窗口抬起来
// 注意不是 cosT → -1：那是从背光面看，光根本到不了相机
float cloudPhase(float cosT, float t) {
  // 银边窗口：视线朝着太阳（cosT→+1）时把前向瓣抬起来，只作用在前向 lobe 上
  float silver = pow(max(cosT, 0.0), P_SILVER_POW);
  // P1-2 双 lobe：前向 HG（强前向）+ 后向 HG（弱后向）+ 各向同性
  // P1-3：前向 g 按云层高度分三段（卷云强前向、层云弱前向）
  float gf = (profCloudStyle() == 0) ? cloudTypeMix(t).y : profCloudG();
  float fwd = hgPhase(cosT, gf * uCloudPhaseG) * (1.0 + P_SILVER_GAIN * uSilverGain * silver);
  float back = hgPhase(cosT, P_CLOUD_GB);
  return P_CLOUD_WF * fwd + P_CLOUD_WB * back + P_CLOUD_WI / (4.0 * PI);
}

// 云里朝太阳的光学厚度（只有密度积分，σ 在外面乘）：只在本层内累加，出了云层就不算了
// 步长 = 大气段步长的 1/4。云层只有 0.0025 个行星半径厚，若和 0.018 的大气段共用一个步长，
// 一层云只会落到 0~1 个采样点上，影子就成了硬边色块

// P1-1 软阴影：把任意 3D 坐标打成 0~1 的伪随机数（白噪声）。
// 同一个点每次结果都一样，画面稳定；不同点几乎不相关，用来给采样点做微小抖动。
float hash13(vec3 p) {
  p = fract(p * 0.1031);
  p += dot(p, p.zyx + 31.32);
  return fract((p.x + p.y) * p.z);
}

// A2 蓝噪声抖动：从 128×128 蓝噪声 LUT 里按屏幕像素取一个 0~1 的值。
// 同一像素取值固定（画面稳），相邻像素的值在空间上分散得很均匀（蓝噪声，不像白噪声那样扎堆），
// 抖动后残留的颗粒更细、更不显条纹。pix 传 ivec2(gl_FragCoord.xy)，k 是采样序号：
// 用 k 错开偏移（每次跳 37/23 像素）并轮换 RGBA 4 个独立通道，避免同一像素的多个采样点取到同一个数。
float blueNoiseDither(ivec2 pix, int k) {
  ivec2 off = ivec2(k * 37 + (k / 4) * 17, k * 23 + (k / 4) * 29);
  ivec2 q = (pix + off) & ivec2(127);
  vec4 v = texelFetch(uBlueNoise, q, 0);
  return v[k & 3];
}

float cloudSunTauDirect(vec3 p) {
  float t0, t1;
  if (!raySphere(p, uSunDir, profCloudTop(), t0, t1)) return 0.0;

  float a = max(t0, 0.0);
  float b = t1;
  float g0, g1;
  if (raySphere(p, uSunDir, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);
  float len = max(b - a, 0.0);
  if (len <= 0.0 || uStepsLight < 1) return 0.0;

  // 大气段的参考步长：p 到大气顶，由 uStepsLight 平分
  float a0, a1;
  float atmLen = raySphere(p, uSunDir, profAtmoTop(), a0, a1) ? max(a1, 0.0) : 0.0;
  float dsAtm = atmLen / float(uStepsLight);

  // 加密到 1/4；掠射时弦很长，最多只走 2*uStepsLight 步，步长退化成"刚好铺满"
  float lstep = max(dsAtm * 0.25, len / float(2 * uStepsLight));
  int nStep = int(ceil(len / lstep));

  float tau = 0.0;
  for (int i = 0; i < 2 * uStepsLight; i++) {
    if (i >= nStep) break;
    // P1-1 软阴影：每个采样点沿太阳方向加一个噪声抖动，把一刀切的硬边糊成半影。
    // 抖动里再叠 uFrame 的黄金比步进（√5 那套低差异序列）：同一像素每帧落在不同偏移上，
    // 累积缓冲一平均就等于"多采几个偏移点平均"，云影边界才会真的连续、不带固定颗粒。
    float gr = (sqrt(5.0) - 1.0) * 0.5;
    float phJ = fract(float(uFrame) * gr);       // 先取小数，帧号再大也不会丢精度
    // A2：随机源从 hash13 白噪声换成蓝噪声 LUT（按屏幕像素 + 采样序号取）
    float hsh = fract(blueNoiseDither(ivec2(gl_FragCoord.xy), i) + phJ);
    vec3 q = p + uSunDir * (a + lstep * (float(i) + 0.5) + (hsh - 0.5) * P_SHADOW_JITTER);
    tau += cloudDensity(q, uTime * P_EVO_SPEED) * lstep;
    // 光学厚度已经厚到太阳透过率 < e^-12，后面几步再采也只会加 0，直接截断
    if (tau * profCloudSigma().r * uCloudSigmaScale > 12.0) break;
  }
  return tau;
}

// D1 附加：compute 烘焙的 3D 云影 LUT 采样；compute 不可用时回退到上面的逐步积分
float cloudSunTau(vec3 p) {
  if (uCloudShadowReady != 0) {
    float r = length(p);
    vec3 bp = worldToPlanet(p);
    vec3 dir = bp / max(r, 1e-6);
    float u = atan(dir.z, dir.x) / (2.0 * PI) + 0.5;
    float v = asin(clamp(dir.y, -1.0, 1.0)) / PI + 0.5;
    float bottom = profCloudBottom();
    float top = profCloudTop();
    float w = clamp((r - bottom) / (top - bottom), 0.0, 1.0);
    return max(texture(uCloudShadow, vec3(u, v, w)).r, 0.0);
  }
  return cloudSunTauDirect(p);
}

vec3 cloudScatter(vec3 ro, vec3 rd, float tEnter, float tExit) {
  // 先用云层外壳剪一次区间：区间外一步都不走
  float t0, t1;
  if (!raySphere(ro, rd, profCloudTop(), t0, t1)) return vec3(0.0);

  float a = max(max(t0, 0.0), tEnter);
  float b = min(t1, tExit);
  float g0, g1;
  if (raySphere(ro, rd, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);

  float span = b - a;
  if (span <= 0.0 || uStepsView < 1) return vec3(0.0);

  float cosT = dot(uSunDir, rd);
  float phase = cloudPhase(cosT, 0.5);   // 废弃函数，云型固定用中层

  float t = a;
  vec3 L = vec3(0.0);
  float T = 1.0;

  for (int i = 0; i < uStepsView; i++) {
    // 自适应步长：近处细、远处粗，总步数仍然是 uStepsView
    float f = float(i) / float(uStepsView);
    float ds = span * (0.5 + 1.5 * f) / (1.25 * float(uStepsView));
    vec3 p = ro + rd * (t + 0.5 * ds);
    t += ds;

    float d = cloudDensity(p, uTime * P_EVO_SPEED);
    if (d < 0.002) continue;          // 这一步是空气，直接跳过

    vec3 sigma = profCloudSigma() * uCloudSigmaScale * d;
    // 行星和大气对太阳光的遮挡（夜面云必须全黑）
    vec3 planetT = transmittanceToSun(p);
    float tauCloud = cloudSunTau(p);

    // powder：密度小的地方压暗，云的边缘才不是一层死白纱。
    // 系数为 0 时这一项必须"消失"而不是把云乘成 0（1-exp(0)=0 会把整朵云抹掉）
    float powder = (P_POWDER_K * uPowderK > 0.0) ? (1.0 - exp(-P_POWDER_K * uPowderK * d)) : 1.0;

    // 第一次：带银边前向瓣的单次散射
    vec3 Tsun1 = exp(-profCloudSigma() * uCloudSigmaScale * tauCloud) * planetT;
    L += T * sigma * powder * phase * Tsun1 * uSunIllum * profCloudTint() * ds;

    // 第二、三次：各向同性，能量按 0.6 / 0.3 衰减。
    // 光学厚度逐次打 P_MS_FALLOFF 的折 —— 等效于"光在云里多弹几次，能绕到更深的暗部"
    float iso = 1.0 / (4.0 * PI);
    vec3 Tsun2 = exp(-profCloudSigma() * uCloudSigmaScale * tauCloud * P_MS_FALLOFF) * planetT;
    vec3 Tsun3 = exp(-profCloudSigma() * uCloudSigmaScale * tauCloud * P_MS_FALLOFF * P_MS_FALLOFF) * planetT;
    float rpC = length(p);
    vec3 msK = multScatter(max(rpC - P_PLANET_R, 0.0), dot(p / rpC, uSunDir));
    L += T * sigma * powder * iso
       * (Tsun2 * P_MS_ENERGY2 + Tsun3 * P_MS_ENERGY3) * msK * uSunIllum * profCloudTint() * ds;

    T *= exp(-sigma * ds);
  }

  return L;
}
// [/CLOUD_SCATTER]

// [TRACE]
// 唯一入口：一条光线进来，线性 HDR 辐射亮度出去。
// A3.1：大气和云合成一个循环 —— 先积到云底，进云层累加云散射并继续衰减，出云层再积大气到顶。

// 大气 + 云 对太阳光的联合遮挡。
// p 在云层下方时，太阳得先穿过上面的云才照得到它；不算这一项，云底就会撒谎地发亮。
vec3 sunTransmittanceCombined(vec3 p) {
  vec3 ta = transmittanceToSun(p);
  if (ta.r <= 0.0) return vec3(0.0);        // 行星挡住太阳，云也救不回来
  return ta * exp(-profCloudSigma() * uCloudSigmaScale * cloudSunTau(p));
}

// [B] 步进次数的伪彩：蓝 → 青 → 黄 → 红（与通道 6 的距离伪彩同风格）
vec3 debugStepRamp(float t) {
  t = clamp(t, 0.0, 1.0);
  vec3 c0 = vec3(0.03, 0.08, 0.40);
  vec3 c1 = vec3(0.10, 0.60, 0.95);
  vec3 c2 = vec3(0.95, 0.85, 0.20);
  vec3 c3 = vec3(0.85, 0.12, 0.08);
  if (t < 0.33) return mix(c0, c1, t / 0.33);
  if (t < 0.66) return mix(c1, c2, (t - 0.33) / 0.33);
  return mix(c2, c3, (t - 0.66) / 0.34);
}

// A3 星空背景：没打中星球 / 大气的视线才采样这里。
// 把视线方向按经纬度切成 0.25° 的小格，每格用 hash 决定有没有星（密度 ∝ cos(纬度)，
// 高纬格子变小所以按面积补偿，免得极点附近扎堆）；星的圆心在格内随机偏移，
// 亮度按幂律分布（绝大多数很暗、极少数很亮），颜色在冷白↔暖黄之间随机。
// 查询时连周围 3×3 格一起算高斯光斑，星点跨格边界也不会被切成半个。
vec3 starfield(vec3 rd) {
  const float CELL = 0.25 * PI / 180.0;      // 每格 0.25°（屏幕一像素约 0.06°，星点约 2~4 像素）
  const float DENS = 0.03;                   // 星星出现概率（约 3% 的格子有星）
  int ncols = int(round(2.0 * PI / CELL));
  int nrows = int(round(PI / CELL));
  float lon = atan(rd.z, rd.x);                  // -π..π
  float lat = asin(clamp(rd.y, -1.0, 1.0));      // -π/2..π/2
  // 经度 -π..π → 0..2π、纬度 -π/2..π/2 → 0..π，再除以格宽得到格子下标（都先加偏移变非负，
  // 免得负数取模/负数下标出问题：南半球 lat<0 若不偏移就会被 floor 成负行号）
  int bx = int(floor((lon + PI) / CELL));
  int by = int(floor((lat + 0.5 * PI) / CELL));
  if (bx >= ncols) bx -= ncols;                  // lon 正好 = π 时落到最后一格外面，折回 0
  if (by >= nrows) by = nrows - 1;
  vec3 acc = vec3(0.0);
  for (int j = -1; j <= 1; j++) {
    int ry = by + j;
    if (ry < 0 || ry >= nrows) continue;
    float latC = ((float(ry) + 0.5) * CELL) - 0.5 * PI;
    float pres = DENS * max(cos(latC), 0.05);
    for (int i = -1; i <= 1; i++) {
      int rx = bx + i;
      if (rx < 0) rx += ncols;                   // 经度方向首尾相接
      else if (rx >= ncols) rx -= ncols;
      vec3 seed = vec3(float(rx) * 0.137 + 3.7, float(ry) * 0.291 + 1.3, 5.9);
      if (hash13(seed) >= pres) continue;

      float h1 = hash13(seed + vec3(1.7, 9.2, 3.3));
      float h2 = hash13(seed + vec3(4.1, 2.8, 8.6));
      float h3 = hash13(seed + vec3(7.9, 1.3, 5.2));
      float h4 = hash13(seed + vec3(2.2, 6.4, 9.8));
      float h5 = hash13(seed + vec3(5.5, 3.6, 1.9));

      float slon = (float(rx) + 0.15 + 0.7 * h1) * CELL - PI;
      float slat = clamp((float(ry) + 0.15 + 0.7 * h2) * CELL - 0.5 * PI, -0.5 * PI, 0.5 * PI);
      vec3 sdir = vec3(cos(slat) * cos(slon), sin(slat), cos(slat) * sin(slon));

      float d = length(rd - sdir);                    // 小角度下弦长 ≈ 夹角
      float sigma = CELL * (0.10 + 0.22 * h3);        // 星的角半径
      float b = 0.04 + 4.0 * pow(h4, 14.0);           // 亮度：幂律，大部分暗星
      vec3 tint = mix(vec3(0.80, 0.88, 1.00), vec3(1.00, 0.92, 0.80), h5);  // 冷白 ↔ 暖黄
      acc += tint * b * exp(-0.5 * d * d / (sigma * sigma));
    }
  }
  return acc;
}

// ================= P1：近地局部坐标路径 =================
// 局部原点 = 相机脚下地表点，单位 km，右手系 x=屏幕右向 / y=径向向上 / z=-北向（后方）。
// 球心在局部坐标 (0, -(R+alt), 0)；求交用 double，避免 float32 下 (R+alt)^2 - R^2 抵消。

bool nearRaySphereKm(dvec3 rd, float radiusScale, out double t0, out double t1) {
  double R = double(uNearRkm) * double(radiusScale);
  double a = double(uNearRkm) + double(uNearAltKm);
  double b = a * rd.y;
  double c = a * a - R * R;
  double h = b * b - c;
  if (h < 0.0) { t0 = -1.0; t1 = -1.0; return false; }
  double sq = sqrt(h);
  t0 = -b - sq;
  t1 = -b + sq;
  return t1 > 0.0;
}

void nearAtmosphereRange(dvec3 rd, out float tEnter, out float tExit, out bool hitGround) {
  double a0, a1;
  hitGround = false;
  if (!nearRaySphereKm(rd, profAtmoTop(), a0, a1)) {
    tEnter = 0.0; tExit = 0.0;
    return;
  }
  tEnter = float(max(a0, 0.0));
  tExit = float(a1);
  double g0, g1;
  if (nearRaySphereKm(rd, P_PLANET_R, g0, g1) && g0 > 0.0) {
    hitGround = true;
    tExit = min(tExit, float(g0));
  }
}

struct NearSample {
  vec3 bp;        // 星球固连坐标（km）
  vec3 radialP;   // 星球固连单位径向
  float rKm;
  float rNorm;    // r / R
  float hNorm;    // 离地高度 / R（归一化，喂大气密度函数）
};

NearSample nearSampleAt(vec3 rd, float t) {
  vec3 q = rd * t;
  vec3 pw = uNearUp * (uNearRkm + uNearAltKm + q.y) + uNearRight * q.x + uNearSouth * q.z;
  vec3 bp = rotateY(pw, -uPlanetRot);
  float rKm = length(bp);
  float rNorm = rKm / max(uNearRkm, 1e-3);
  NearSample s;
  s.bp = bp;
  s.radialP = bp / max(rKm, 1e-3);
  s.rKm = rKm;
  s.rNorm = rNorm;
  s.hNorm = max(rNorm - P_PLANET_R, 0.0);
  return s;
}

float cloudSunTauLocal(vec3 radialP, float rNorm) {
  if (uCloudShadowReady == 0) return 0.0;
  float u = atan(radialP.z, radialP.x) / (2.0 * PI) + 0.5;
  float v = asin(clamp(radialP.y, -1.0, 1.0)) / PI + 0.5;
  float bottom = profCloudBottom();
  float top = profCloudTop();
  float w = clamp((rNorm - bottom) / (top - bottom), 0.0, 1.0);
  return max(texture(uCloudShadow, vec3(u, v, w)).r, 0.0);
}

// 近地大气段积分：pow(u, 1.8) 高度/距离幂律加密相机附近采样（贴地天空 144 步，有云 112 步）
void integrateNearAtmo(vec3 rd, vec3 rdWorld, float t0, float t1, int steps,
                       vec3 sunP, float phaseR, float phaseM,
                       inout vec3 L, inout vec3 T) {
  if (t1 <= t0 || steps < 1) return;
  float span = t1 - t0;
  float isoC = 1.0 / (4.0 * PI);
  float phaseH = hgPhase(dot(rdWorld, uSunDir), profHazeG());
  for (int i = 0; i < 192; i++) {
    if (i >= steps) break;
    float u0 = float(i) / float(steps);
    float u1 = float(i + 1) / float(steps);
    float ta = t0 + span * pow(u0, 1.8);
    float tb = t0 + span * pow(u1, 1.8);
    float ds = tb - ta;
    float dsN = ds / max(uNearRkm, 1e-3);        // 光学系数按行星半径单位
    if (ds <= 1e-7) continue;
    NearSample s = nearSampleAt(rd, 0.5 * (ta + tb));

    float dR = atmosphereDensityR(s.hNorm);
    float dM = atmosphereDensityM(s.hNorm);
    vec3 extA = betaR() * dR + betaMExt() * uAtmoMieScale * dM
              + vec3(P_BETA_O * atmosphereDensityO(s.hNorm))
              + ch4Beta() * ch4Density(s.hNorm)
              + profHazeExt(s.hNorm);
    vec3 scaR = betaR() * dR;
    vec3 scaM = betaMSca() * uAtmoMieScale * dM;
    vec3 scaH = profHazeExt(s.hNorm) * phaseH;
    vec3 scaA = scaR * phaseR + scaM * phaseM + scaH;

    vec3 Ta = transmittanceToSunLocal(s.hNorm, s.radialP, sunP);
    vec3 Ts = Ta;
    if (s.rNorm < profCloudTop() && max(Ta.r, max(Ta.g, Ta.b)) > 0.001)
      Ts = Ta * exp(-profCloudSigma() * uCloudSigmaScale * cloudSunTauLocal(s.radialP, s.rNorm));
    vec3 msSca = (scaR + scaM + profHazeExt(s.hNorm)) * atmoMultiScatterIso(Ta) * isoC;
    float glowMask = (max(Ts.r, max(Ts.g, Ts.b)) < 0.001) ? 1.0 : 0.0;
    L += T * ((scaA + msSca) * Ts * uSunIllum + airglow(s.hNorm) * glowMask) * dsN;
    T *= exp(-extA * dsN);
    if (max(T.r, max(T.g, T.b)) < 0.0015) break;
  }
}

// P2 近场直接阴影：沿太阳方向走 5 段非均匀分层、每段取中点（1/2/4/8/17 km，共 32 km）。
// 早先尝试逐帧蓝噪声抖动 + TAA，但云影边缘的单步跳变在 64 帧后仍有可见残余颗粒；改为确定性中点后
// 云顶顺滑且无噪点，粗云影 LUT 仅在 >32 km 之外使用（32→50 km 平滑混回）。
float cloudNearShadowTau(vec3 bpUnit, float rNorm, vec3 sunP, float time, ivec2 pix, int salt) {
  // 非均匀 5 段：1 / 2 / 4 / 8 / 17 km，共 32 km。贴近采样点的自阴影用 1~2 km 细步，
  // 低太阳高度下的长阴影用 17 km 粗步；固定取每段中点，输出稳定无颗粒。
  float invR = 1.0 / max(uNearRkm, 1.0);
  float tau = 0.0;
  float off = 0.0;
  for (int j = 0; j < 5; j++) {
    float seg = (j == 0) ? 1.0 : ((j == 1) ? 2.0 : ((j == 2) ? 4.0 : ((j == 3) ? 8.0 : 17.0)));
    float sKm = off + seg * 0.5;
    vec3 q = bpUnit + sunP * (sKm * invR);
    float rq = length(q);
    tau += cloudDensityNearShadowProxy(q, rq, time) * (seg * invR);
    off += seg;
    if (tau * profCloudSigma().r * uCloudSigmaScale > 10.0) break;
  }
  return tau;
}

// 近地云段积分：先用 16 点廉价代理粗扫定位真正有云的子区间（跳过整层 17 km 里的空段），
// 再在子区间内做 112 步细积分，近景云边从 ~125 m/步细化到 ~30~40 m/步；空段用近地大气积分补齐。
// 步进相位用蓝噪声+帧号抖动交给 TAA 平滑；太阳阴影固定用 5 段分层中点，避免逐帧阴影抖动噪点。
void integrateNearCloud(vec3 rd, vec3 rdWorld, float cA, float cB, int steps,
                        vec3 sunP, float phaseR, float phaseM, float phaseC, float isoC,
                        inout vec3 L, inout vec3 T) {
  if (cB <= cA || steps < 1) return;
  float spanFull = cB - cA;
  float aAct = cA, bAct = cB;

  // 只在云是地球 E3 形态时做子区间粗扫；火星/土卫六保持整段积分
  if (profCloudStyle() == 0 && spanFull > 1e-4) {
    int M = uSkimOn ? 8 : 16;     // 第 8 轮：掠云粗扫 16→8 点（省一半代理采样）
    float firstT = -1.0, lastT = -1.0;
    for (int j = 0; j < M; j++) {
      float tm = cA + spanFull * (float(j) + 0.5) / float(M);
      NearSample s = nearSampleAt(rd, tm);
      vec3 bp = s.radialP * s.rNorm;
      float dp = cloudDensityNearProxy(bp, s.rNorm, uTime * P_EVO_SPEED);
      if (dp > 0.02) {
        if (firstT < 0.0) firstT = tm;
        lastT = tm;
      }
    }
    if (firstT >= 0.0) {
      float pad = spanFull / float(M) * 3.0;
      aAct = max(cA, firstT - pad);
      bAct = min(cB, lastT + pad);
      if (aAct > cA + 1e-4) integrateNearAtmo(rd, rdWorld, cA, aAct, 20, sunP, phaseR, phaseM, L, T);
    }
  }

  float span = bAct - aAct;
  vec3 sigmaC = profCloudSigma() * uCloudSigmaScale;
  float phaseH = hgPhase(dot(rdWorld, uSunDir), profHazeG());
  ivec2 pix = ivec2(gl_FragCoord.xy);
  float rayJit = fract(blueNoiseDither(pix, 5) + float(uFrame) * 0.61803398875);
  // 第 7 轮：近密远疏步长（累积比例 C(f) = kA·f + 0.5·kB·f²，kA+0.5·kB=1，f=1 铺满 span）。
  // 第 8 轮（性能）：掠云用更小的 kA（0.08→0.05）把步数集中到近处，远端交给 LOD 后的平滑 base；
  // 掠云云步数在 traceRadianceNear 里固定为 40（非掠云保持 64~160 不变）。
  float kA = uSkimOn ? 0.05 : 0.16;
  float kB = 2.0 * (1.0 - kA);
  float dsN = 0.0;
  float tauNearCache = -1.0;
  int tauNearIdx = -99;
  // 第 8 轮（性能）：近地大气项沿射线变化很慢（标高 8 km，步长 km 级），定期算一次复用；
  // 省掉每步 2 次 LUT + 3 次 exp + 散射组合（非掠云每 4 步，掠云每 8 步）。
  vec3 cExtA = vec3(0.0), cScaA = vec3(0.0), cMsSca = vec3(0.0), cPlanetT = vec3(1.0);

  // 射线级 E3 基础密度缓存：16 点粗采样 + 线性插值，细循环里不再重复跑天气图/多层云
  for (int k = 0; k < NEAR_BASE_K; k++) {
    float tb = aAct + span * (float(k) / float(NEAR_BASE_K - 1));
    NearSample sb = nearSampleAt(rd, tb);
    gNearBaseTab[k] = cloudDensityPlanet(sb.radialP * sb.rNorm, sb.rNorm, uTime * P_EVO_SPEED);
  }
  float rSpanRay = nearSampleAt(rd, bAct).rNorm - nearSampleAt(rd, aAct).rNorm;

  // 整段都是晴空：跳过 64 步云积分，直接按近地大气积分（比逐步空采样快一倍以上）
  bool anyBase = false;
  for (int k = 0; k < NEAR_BASE_K; k++) if (gNearBaseTab[k] > 0.001) anyBase = true;
  if (!anyBase) {
    integrateNearAtmo(rd, rdWorld, aAct, bAct, 32, sunP, phaseR, phaseM, L, T);
    if (bAct < cB - 1e-4) integrateNearAtmo(rd, rdWorld, bAct, cB, 20, sunP, phaseR, phaseM, L, T);
    return;
  }

  if (span > 1e-7) {
    for (int i = 0; i < 224; i++) {
      if (i >= steps) break;
      if (max(T.r, max(T.g, T.b)) < 0.0015) break;
      float frac = (float(i) + rayJit) / float(steps);
      if (frac >= 1.0) break;
      float fc = clamp(frac, 0.0, 1.0);
      float cm = kA * fc + 0.5 * kB * fc * fc;                     // 采样点在云层弦上的累积比例
      float tm = aAct + span * cm;
      if (tm >= bAct) break;
      float dsKm = span * (kA + kB * fc) / float(steps);
      dsN = dsKm / max(uNearRkm, 1e-3);
      NearSample s = nearSampleAt(rd, tm);
      vec3 bpUnit = s.radialP * s.rNorm;

      if (((i & (uSkimOn ? 7 : 3)) == 0) || i == steps - 1) {
        float dR = atmosphereDensityR(s.hNorm);
        float dM = atmosphereDensityM(s.hNorm);
        cExtA = betaR() * dR + betaMExt() * uAtmoMieScale * dM
              + vec3(P_BETA_O * atmosphereDensityO(s.hNorm))
              + ch4Beta() * ch4Density(s.hNorm)
              + profHazeExt(s.hNorm);
        vec3 scaR = betaR() * dR;
        vec3 scaM = betaMSca() * uAtmoMieScale * dM;
        vec3 scaH = profHazeExt(s.hNorm) * phaseH;
        cScaA = scaR * phaseR + scaM * phaseM + scaH;
        cPlanetT = transmittanceToSunLocal(s.hNorm, s.radialP, sunP);
        cMsSca = (scaR + scaM + profHazeExt(s.hNorm)) * atmoMultiScatterIso(cPlanetT) * isoC;
      }

      float dc = cloudDensityNearCached(bpUnit, s.rNorm, uTime * P_EVO_SPEED, tm,
                                        cm, rSpanRay, dsKm);
      if (dc >= 0.002) {
        gNearCloudTau += dc * dsN;
        float tauLut = cloudSunTauLocal(s.radialP, s.rNorm);
        float nearW = 1.0 - smoothstep(32.0, 50.0, tm);
        float tauC = tauLut;
        if (nearW > 0.001) {
          // 近场阴影沿视线每 4（掠云 12）个 marching 步重算一次，中间复用（阴影随距离缓变）
          int scInt = uSkimOn ? 12 : 4;
          if (tauNearCache < 0.0 || i - tauNearIdx >= scInt) {
            tauNearCache = cloudNearShadowTau(bpUnit, s.rNorm, sunP, uTime * P_EVO_SPEED, pix, i);
            tauNearIdx = i;
          }
          tauC = mix(tauLut, tauNearCache, nearW);
        }
        float powder = (P_POWDER_K * uPowderK > 0.0) ? (1.0 - exp(-P_POWDER_K * uPowderK * dc)) : 1.0;
        vec3 Ts1 = exp(-sigmaC * tauC) * cPlanetT;
        L += T * (sigmaC * dc * powder * phaseC) * Ts1 * uSunIllum * profCloudTint() * dsN;
        vec3 Ts2 = exp(-sigmaC * tauC * P_MS_FALLOFF) * cPlanetT;
        vec3 Ts3 = exp(-sigmaC * tauC * P_MS_FALLOFF * P_MS_FALLOFF) * cPlanetT;
        L += T * (sigmaC * dc * powder * isoC)
           * (Ts2 * P_MS_ENERGY2 + Ts3 * P_MS_ENERGY3) * uSunIllum * profCloudTint() * dsN;
        L += T * (cScaA + cMsSca) * Ts1 * uSunIllum * dsN;
        T *= exp(-sigmaC * dc * dsN);
        T *= exp(-cExtA * dsN);
      } else {
        vec3 Ts = cPlanetT;
        if (s.rNorm < profCloudTop() && max(cPlanetT.r, max(cPlanetT.g, cPlanetT.b)) > 0.001)
          Ts = cPlanetT * exp(-sigmaC * cloudSunTauLocal(s.radialP, s.rNorm));
        float glowMask = (max(Ts.r, max(Ts.g, Ts.b)) < 0.001) ? 1.0 : 0.0;
        L += T * ((cScaA + cMsSca) * Ts * uSunIllum + airglow(s.hNorm) * glowMask) * dsN;
        T *= exp(-cExtA * dsN);
      }
    }
  }

  if (bAct < cB - 1e-4) integrateNearAtmo(rd, rdWorld, bAct, cB, 20, sunP, phaseR, phaseM, L, T);
}

// P3：局部地表程序化细节用的 3D 值噪声与多尺度高度场（星球固连公里坐标）
float gValueNoise(vec3 x) {
  vec3 i = floor(x), f = fract(x);
  f = f * f * (3.0 - 2.0 * f);
  float a = mix(hash13(i + vec3(0.0, 0.0, 0.0)), hash13(i + vec3(1.0, 0.0, 0.0)), f.x);
  float b = mix(hash13(i + vec3(0.0, 1.0, 0.0)), hash13(i + vec3(1.0, 1.0, 0.0)), f.x);
  float c = mix(hash13(i + vec3(0.0, 0.0, 1.0)), hash13(i + vec3(1.0, 0.0, 1.0)), f.x);
  float d = mix(hash13(i + vec3(0.0, 1.0, 1.0)), hash13(i + vec3(1.0, 1.0, 1.0)), f.x);
  return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}

float gFbmGround(vec3 p) {
  return 0.55 * gValueNoise(p)
       + 0.30 * gValueNoise(p * 2.03 + vec3(1.7, 9.2, 3.1))
       + 0.15 * gValueNoise(p * 4.11 + vec3(5.3, 2.1, 8.4));
}

float gLandH(vec3 p) {
  return 0.50 * gValueNoise(p * 0.95)
       + 0.27 * gValueNoise(p * 2.90 + vec3(7.1, 2.3, 4.7))
       + 0.15 * gValueNoise(p * 8.50 + vec3(1.9, 5.2, 8.3))
       + 0.08 * gValueNoise(p * 24.0 + vec3(5.5, 0.7, 2.6));
}

// 近地地面 PBR：与旧路径同套材质/贴图，只是输入改为近地局部采样得到的星球固连点；
// P3 在贴图基础上叠加近景程序化颜色 / 法线 / 粗糙度，海面另加多方向波浪法线。
vec3 shadeGroundNear(vec3 bpUnit, vec3 radialP, float rNorm, vec3 rdWorld, vec3 sunP, float distKm) {
  vec3 bnrm = radialP;
  float gu = 0.5 - atan(bnrm.z, bnrm.x) / (2.0 * PI);
  float gv = 0.5 - asin(clamp(bnrm.y, -1.0, 1.0)) / PI;
  if (profTexPreset() == 2) gu += 0.5;
  vec2 gUV = vec2(gu, gv);
  float texel = 1.0 / 4096.0;
  float gr2 = max(bnrm.x * bnrm.x + bnrm.z * bnrm.z, 1e-5);
  vec3 gradU = vec3(bnrm.z, 0.0, -bnrm.x) / (2.0 * PI * gr2);
  vec3 gradV = vec3(0.0, -1.0 / (PI * sqrt(gr2)), 0.0);
  vec2 gDDx = vec2(dot(gradU, dFdx(bnrm)), dot(gradV, dFdx(bnrm)));
  vec2 gDDy = vec2(dot(gradU, dFdy(bnrm)), dot(gradV, dFdy(bnrm)));

  vec3 gCol; float hC, hU, hV, gMask;
  if (profTexPreset() == 1) {
    gCol = textureGrad(uGroundTexMars, gUV, gDDx, gDDy).rgb;
    hC = textureGrad(uTopoTexMars, gUV, gDDx, gDDy).r;
    hU = textureGrad(uTopoTexMars, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
    hV = textureGrad(uTopoTexMars, gUV + vec2(0.0, texel), gDDx, gDDy).r;
    gMask = textureGrad(uLandMaskMars, gUV, gDDx, gDDy).r;
  } else if (profTexPreset() == 2) {
    gCol = textureGrad(uGroundTexTitan, gUV, gDDx, gDDy).rgb;
    hC = textureGrad(uTopoTexTitan, gUV, gDDx, gDDy).r;
    hU = textureGrad(uTopoTexTitan, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
    hV = textureGrad(uTopoTexTitan, gUV + vec2(0.0, texel), gDDx, gDDy).r;
    gMask = textureGrad(uLandMaskTitan, gUV, gDDx, gDDy).r;
  } else {
    gCol = textureGrad(uGroundTex, gUV, gDDx, gDDy).rgb;
    hC = textureGrad(uTopoTex, gUV, gDDx, gDDy).r;
    hU = textureGrad(uTopoTex, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
    hV = textureGrad(uTopoTex, gUV + vec2(0.0, texel), gDDx, gDDy).r;
    gMask = textureGrad(uLandMask, gUV, gDDx, gDDy).r;
  }
  vec3 albedo = gCol * groundAlbedo() * uGroundAlbedoScale;

  float landW = smoothstep(0.25, 0.75, gMask);
  if (profTexPreset() == 1) landW = 1.0;
  float seaW = 1.0 - landW;
  float lumaG = dot(gCol, vec3(0.2126, 0.7152, 0.0722));
  float satG = max(max(gCol.r, gCol.g), gCol.b) - min(min(gCol.r, gCol.g), gCol.b);
  float snowCol = smoothstep(0.68, 0.90, lumaG) * (1.0 - smoothstep(0.06, 0.18, satG));
  float iceRaw = 0.0;
  if (uPlanetPreset == 0) iceRaw = max(snowCol, smoothstep(0.96, 0.985, abs(bnrm.y)));
  else if (profTexPreset() == 1) iceRaw = max(1.0 - clamp(gMask, 0.0, 1.0), snowCol);
  float iceW = clamp(landW * iceRaw, 0.0, 1.0);
  float landNoIceW = landW - iceW;
  float rough = 0.85 * landNoIceW + 0.28 * iceW + 0.30 * seaW;
  float specGain = mix(1.0, 0.06, seaW);

  // P3：观景台局部坐标系（以固定锚点为中心的切平面，公里；e=东，n=北）
  vec3 A = uAnchorP;
  vec3 Ae = normalize(cross(vec3(0.0, 1.0, 0.0), A));
  vec3 An = normalize(cross(A, Ae));
  float le = dot(bnrm, Ae) * uNearRkm;
  float ln = dot(bnrm, An) * uNearRkm;
  float lr = sqrt(le * le + ln * ln);
  float localW = (uAnchorOn && uPlanetPreset == 0) ? 1.0 - smoothstep(16.0, 24.0, lr) : 0.0;
  vec3 lp = vec3(le, 0.0, ln);
  vec3 tE = normalize(Ae - bnrm * dot(bnrm, Ae));
  vec3 tN = normalize(An - bnrm * dot(bnrm, An));

  float detailFade = 1.0 - smoothstep(28.0, 70.0, distKm);
  float hfFade = 1.0 - smoothstep(4.0, 22.0, distKm);
  float nBig = gFbmGround(lp * 0.22 + vec3(11.3, 0.0, 4.7));
  float nMid = gFbmGround(lp * 0.80 + vec3(4.3, 0.0, 7.9));
  float nFine = gValueNoise(lp * 5.20 + vec3(2.2, 0.0, 8.0));
  float nGrain = gValueNoise(lp * 16.0 + vec3(9.1, 0.0, 3.0));
  float nMicro = gValueNoise(lp * 42.0 + vec3(1.3, 0.0, 6.4));
  float nNear = gValueNoise(lp * 95.0 + vec3(4.4, 0.0, 7.7));
  float nUltra = gValueNoise(lp * 260.0 + vec3(2.7, 0.0, 8.1));
  float nUltra2 = gValueNoise(lp * 680.0 + vec3(6.2, 0.0, 1.9));
  float nearFade = 1.0 - smoothstep(0.8, 5.0, distKm);
  float nearFade2 = 1.0 - smoothstep(0.20, 1.0, distKm);
  float seaWaveFade = 1.0 - smoothstep(1.2, 5.5, distKm);    // 高空俯视淡出 850m 级规则波纹，避免条纹

  // 锚点 24 km 内用解析海岸线覆盖 10 km/texel 的模糊海陆掩膜：西侧海、东侧陆、近岸沙滩与礁石
  float coastE = -0.95 + 0.42 * sin(ln * 0.33 + 0.35) + 0.22 * sin(ln * 0.78 + 1.20)
               + 0.07 * sin(ln * 1.90 + 0.40) + (nMid - 0.5) * 0.40;
  float coastN = gValueNoise(vec3(ln * 2.4, 0.0, 3.7)) - 0.5;
  float dCoast = le - coastE + coastN * 0.18;
  float localSea = 1.0 - smoothstep(-0.035, 0.035, dCoast);
  float localLand = 1.0 - localSea;
  float iceKeep = iceW * (1.0 - localW);
  landW = mix(landW, localLand, localW);
  seaW = 1.0 - landW;
  landNoIceW = max(landW - iceKeep, 0.0);

  float beach = localLand * (1.0 - smoothstep(0.07, 0.22, dCoast + (nFine - 0.5) * 0.10));
  float cliff = localLand * smoothstep(0.05, 0.13, dCoast) * (1.0 - smoothstep(0.14, 0.46, dCoast));
  cliff *= 0.55 + 0.45 * nFine;
  float shallow = localSea * smoothstep(-0.60, -0.02, dCoast);
  float foam = localSea * exp(-abs(dCoast + 0.020) / 0.028) * (0.50 + 0.50 * nFine);

  // 陆地：干草 / 灌丛 / 岩石 / 沙滩，区域外退回贴图底色加细噪声
  float nFineC = clamp((nFine - 0.5) * 2.4 + 0.5, 0.0, 1.0);
  float nGrainC = clamp((nGrain - 0.5) * 3.0 + 0.5, 0.0, 1.0);
  float nMicroC = clamp((nMicro - 0.5) * 3.0 + 0.5, 0.0, 1.0);
  float nFarC = clamp((nNear - 0.5) * 3.2 + 0.5, 0.0, 1.0);
  float nNearC = clamp((nUltra - 0.5) * 3.4 + 0.5, 0.0, 1.0);
  float nUltraC = clamp((nUltra2 - 0.5) * 3.4 + 0.5, 0.0, 1.0);
  float nMidC = clamp((nMid - 0.5) * 2.2 + 0.5, 0.0, 1.0);
  float grainMix = mix(0.50, nGrain * 0.55 + nMicro * 0.45, hfFade);
  float grainC = clamp((grainMix - 0.5) * 3.2 + 0.5, 0.0, 1.0);
  float veg = smoothstep(0.36, 0.64, nMidC * 0.42 + nFineC * 0.36 + nGrainC * 0.22);
  vec3 dryCol = vec3(0.105, 0.094, 0.066);
  vec3 vegCol = vec3(0.028, 0.052, 0.022);
  vec3 rockCol = vec3(0.086, 0.080, 0.073);
  vec3 sandCol = vec3(0.205, 0.174, 0.124);
  vec3 procLand = mix(dryCol, vegCol, veg * (0.55 + 0.40 * nFineC));
  procLand = mix(procLand, rockCol, clamp(cliff * 0.85 + smoothstep(0.58, 0.78, nFineC * 0.55 + nGrainC * 0.45) * 0.42, 0.0, 1.0));
  procLand = mix(procLand, sandCol, beach * 0.78);
  float fineMix = (nNearC * 0.42 + nUltraC * 0.34 * nearFade2 + nFarC * 0.24 - 0.5);
  procLand *= 0.64 + 0.28 * nFineC + 0.26 * (grainC - 0.5) + 0.46 * fineMix * mix(0.35, 1.0, nearFade) + 0.10 * (nMidC - 0.5);
  vec3 texLand = albedo * (0.72 + 0.28 * nMidC + 0.24 * (nFineC - 0.5));
  vec3 targetLand = mix(texLand, procLand, localW);

  // 海面：浅水 / 深水 / 岸线浪花
  float swell = smoothstep(0.35, 0.70, nMid * 0.60 + nBig * 0.40);
  vec3 deepSea = vec3(0.006, 0.024, 0.055);
  vec3 shalSea = vec3(0.024, 0.092, 0.105);
  vec3 procSea = mix(deepSea, shalSea, shallow * (0.55 + 0.40 * swell) + 0.08 * swell);
  procSea = mix(procSea, vec3(0.46, 0.52, 0.56), clamp(foam * 0.65, 0.0, 0.60));
  procSea *= 0.82 + 0.18 * nMidC + 0.18 * (nFineC - 0.5) + 0.26 * (grainC - 0.5) + 0.30 * fineMix * mix(0.35, 1.0, nearFade);
  vec3 texSea = albedo * (0.90 + 0.20 * nMidC);
  vec3 targetSea = mix(texSea, procSea, localW);

  albedo = albedo
      + (targetLand - albedo) * detailFade * landNoIceW
      + (targetSea - albedo) * detailFade * seaW;

  // H3：异星地表局部程序化细节（火星砂砾/风纹、土卫六冰砾与甲烷岸、金星硫酸盐岩壳、自定义星球）
  float alienW = (uAnchorOn && uPlanetPreset != 0) ? (1.0 - smoothstep(16.0, 24.0, lr)) * detailFade : 0.0;
  if (alienW > 0.001) {
    float aBig = gFbmGround(lp * 0.45 + vec3(2.7, 0.0, 5.1));
    float aMid = gFbmGround(lp * 2.3 + vec3(6.1, 0.0, 1.3));
    float aFine = gValueNoise(lp * 18.0 + vec3(4.3, 0.0, 9.2));
    float aMicro = gValueNoise(lp * 72.0 + vec3(2.2, 0.0, 6.8));
    float aUltra = gValueNoise(lp * 240.0 + vec3(8.3, 0.0, 1.1));
    float gFine = clamp((aFine - 0.5) * 2.2 + 0.5, 0.0, 1.0);
    float gMicro = clamp((aMicro - 0.5) * 2.4 + 0.5, 0.0, 1.0);
    float gUltra = clamp((aUltra - 0.5) * 2.4 + 0.5, 0.0, 1.0);
    float grainMod = 0.78 + 0.34 * aBig + 0.26 * (aMid - 0.5)
                   + 0.22 * (gFine - 0.5) + 0.22 * (gMicro - 0.5) * hfFade
                   + 0.20 * (gUltra - 0.5) * nearFade2;
    albedo *= mix(1.0, grainMod, alienW * (1.0 - seaW));
    rough = mix(rough, clamp(0.86 + 0.08 * (aFine - 0.5) + 0.06 * (aMicro - 0.5), 0.70, 0.96), alienW * (1.0 - seaW));
    }

  float landRough = clamp(0.83 + 0.10 * (nMid - 0.5) + 0.06 * (nFine - 0.5) - 0.04 * veg - 0.06 * beach, 0.70, 0.94);
  float seaRough = clamp(0.22 + 0.08 * (nMid - 0.5) + 0.07 * swell - 0.04 * shallow + 0.16 * foam, 0.15, 0.42);
  if (profLiquidType() > 0.5) {
    // 液态甲烷/烃海：更平静的镜面，天空反射更强
    seaRough = mix(seaRough, 0.055 + 0.03 * (nFine - 0.5), max(localW, alienW) * seaW);
  }
  rough = mix(rough, landRough, detailFade * landNoIceW);
  rough = mix(rough, seaRough, detailFade * seaW);
  specGain = mix(specGain, 0.050, detailFade * seaW * (1.0 - 0.45 * foam));
  specGain = mix(specGain, 0.06, localW * localLand);   // 观景台陆地压成哑光，避免黎明像湿泥/镜面
  if (profLiquidType() > 0.5) specGain = mix(specGain, 1.25, max(localW, alienW) * seaW);

  vec3 F0 = vec3(0.03) * landNoIceW + vec3(0.04) * iceW + vec3(0.02) * seaW;
  float alpha = rough * rough;
  float a2 = alpha * alpha;

  vec3 up = abs(bnrm.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 btangent = normalize(cross(up, bnrm));
  vec3 bbitangent = normalize(cross(bnrm, btangent));
  float bumpW = (1.0 - seaW) * (1.0 - 0.65 * localW);
  vec3 bn = normalize(bnrm
      + (btangent   * ((hC - hU) * 8.0)
      +  bbitangent * ((hC - hV) * 8.0)) * bumpW);

  // 陆地细节法线：高度场在 12 m 基线上的差分，近岸再加一道向海下降的崖坡
  float hStep = 0.010;
  float hBase = gLandH(lp);
  float hE = gLandH(lp + vec3(hStep, 0.0, 0.0));
  float hN = gLandH(lp + vec3(0.0, 0.0, hStep));
  float dE = (hE - hBase) / hStep + 0.20 * cliff * localW;
  float dN = (hN - hBase) / hStep;
  if (alienW > 0.001) {
    // 异星地表法线：中尺度风成波纹/岩脊差分，叠加到 tE/tN 方向
    float ripStep = 0.018;
    float aH = gLandH(lp * 0.55 + vec3(3.7, 0.0, 1.9));
    float aHe = gLandH((lp + vec3(ripStep, 0.0, 0.0)) * 0.55 + vec3(3.7, 0.0, 1.9));
    float aHn = gLandH((lp + vec3(0.0, 0.0, ripStep)) * 0.55 + vec3(3.7, 0.0, 1.9));
    float aMidB = gFbmGround(lp * 2.3 + vec3(6.1, 0.0, 1.3));
    float ripW = alienW * (1.0 - seaW) * (0.35 + 0.65 * aMidB) * 0.025;
    dE += ((aHe - aH) / ripStep) * ripW;
    dN += ((aHn - aH) / ripStep) * ripW;
  }

  // 海面波浪法线：4 层不同方向 / 波长的深水波，远处淡出高频以避免闪烁
  float tt = uTime;
  vec2 wsl = vec2(0.0);
  vec2 wd = vec2(0.90, 0.44);
  float wph = dot(wd, lp.xz) * (6.2831853 / 0.85) - tt * 0.95;
  wsl += wd * cos(wph) * 0.075;
  wd = vec2(0.42, -0.91);
  wph = dot(wd, lp.xz) * (6.2831853 / 0.34) - tt * 1.40;
  wsl += wd * cos(wph) * 0.055;
  wd = vec2(-0.76, 0.65);
  wph = dot(wd, lp.xz) * (6.2831853 / 0.13) - tt * 2.10;
  wsl += wd * cos(wph) * 0.036 * hfFade;
  wd = vec2(0.97, -0.24);
  wph = dot(wd, lp.xz) * (6.2831853 / 0.055) - tt * 3.20;
  wsl += wd * cos(wph) * 0.020 * hfFade;
  wsl *= (0.55 + 0.75 * nMid) * (0.72 + 0.28 * swell) * (1.0 - 0.55 * foam * localW) * seaWaveFade;

  bn = normalize(bn
      + detailFade * (tE * (dE * 0.05 * landNoIceW + wsl.x * seaW)
                    + tN * (dN * 0.05 * landNoIceW + wsl.y * seaW)));
  vec3 n = normalize(planetToWorld(bn));
  float c = max(dot(n, uSunDir), 0.0);

  vec3 V = -rdWorld;
  vec3 H = normalize(V + uSunDir);
  float NdotL = c;
  float NdotV = max(dot(n, V), 1e-3);
  float NdotH = max(dot(n, H), 0.0);
  float VdotH = max(dot(V, H), 0.0);
  float dDen = NdotH * NdotH * (a2 - 1.0) + 1.0;
  float D = a2 / max(PI * dDen * dDen, 1e-6);
  float k = (rough + 1.0) * (rough + 1.0) * 0.125;
  float G1L = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
  float G1V = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
  float G = G1L * G1V;
  vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);
  vec3 specBRDF = F * (D * G / max(4.0 * NdotV * NdotL, 1e-5)) * specGain;
  float specPeakN = max(specBRDF.r, max(specBRDF.g, specBRDF.b));
  specBRDF /= 1.0 + specPeakN * 1.6;
  vec3 diffBRDF = albedo * (1.0 - F) / PI;
  vec3 ground = (diffBRDF + specBRDF) * NdotL;

  // P1 近地临时地表补偿：旧 PBR 只有太阳直射，贴地海面/暗色陆地会接近死黑。
  // 这里加一层便宜的“天空环境光 + 掠射角菲涅耳天空反射”，不改旧轨道路径（P3 再做局部地表 MVP）。
  float dayF = smoothstep(-0.18, 0.06, uNearSunSin);
  vec3 Rv = reflect(rdWorld, n);
  vec3 skyZen = profSkyZen();
  vec3 skyHor = profSkyHor();
  vec3 skyR = mix(skyHor, skyZen, smoothstep(0.0, 0.65, max(Rv.y, 0.0)));
  vec3 Fenv = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NdotV, 5.0);
  // 近地海面给了天空反射一个便宜近似，但掠射角菲涅耳接近 1，必须压低权重，否则晨昏整片海面会发白。
  vec3 env = (albedo * skyR * 0.24 + skyR * Fenv * 0.34) * dayF;
  ground = ground * 1.8;

  vec3 Tsun = transmittanceToSunLocal(0.0, radialP, sunP);
  if (rNorm < profCloudTop() && max(Tsun.r, max(Tsun.g, Tsun.b)) > 0.001)
    Tsun *= exp(-profCloudSigma() * uCloudSigmaScale * cloudSunTauLocal(radialP, rNorm));
  // 太阳直射项吃 uSunIllum；天空环境反射本身已是辐射亮度，不再乘一次太阳照度
  return ground * Tsun * uSunIllum + env;
}

vec3 traceRadiance(vec3 ro, vec3 rd) {
  float tEnter, tExit;
  bool hitGround;
  atmosphereRange(ro, rd, tEnter, tExit, hitGround);
  float span = max(tExit - tEnter, 0.0);

  // E3 调试通道 7~10（命令行 --shot N 云量 时间 通道 可用）：天气图四通道可视化
  // 7=R 锋面带 / 8=G 低层云量 / 9=B 对流潜势 / 10=A 高层云量；不着色，灰阶直出
  if (uDebugView >= 7 && uDebugView <= 10) {
    vec3 sdir = hitGround ? normalize(ro + rd * tExit) : normalize(ro + rd * (tEnter + 0.01));
    vec4 W = texture(uWeather, weatherUV(worldToPlanet(sdir), uTime * P_EVO_SPEED));
    float ch = (uDebugView == 7) ? W.r : (uDebugView == 8) ? W.g : (uDebugView == 9) ? W.b : W.a;
    return vec3(ch);
  }

  // 通道 1：光学厚度，越厚越白
  if (uDebugView == 1) {
    vec3 tau = opticalDepthSteps(ro + rd * tEnter, rd, span, uStepsView);
    return clamp(1.0 - exp(-tau), 0.0, 1e3);
  }

  // 通道 4：视线透过率，还剩多少光能穿过来
  if (uDebugView == 4) {
    return clamp(exp(-opticalDepthSteps(ro + rd * tEnter, rd, span, uStepsView)), 0.0, 1e3);
  }

  // 通道 5：朝太阳的透过率，取路径上离地心最近的一点。
  // A3.2 起这一支要含云的遮挡 —— 云投在地面/低空的暗斑就是在这里看出来
  if (uDebugView == 5) {
    float tC = clamp(-dot(ro, rd), tEnter, tExit);
    return clamp(sunTransmittanceCombined(ro + rd * tC), 0.0, 1e3);
  }

  // 通道 2：云密度。沿视线在云层区间内取最大密度，黑=无云、白=最实。
  // [B] 合并时补上（A 的 90_main 里这档还是紫色占位）
  if (uDebugView == 2) {
    float mx = 0.0;
    float e0, e1;
    if (raySphere(ro, rd, profCloudTop(), e0, e1)) {
      float a = max(e0, tEnter);
      float b = min(e1, tExit);
      float g0, g1;
      if (raySphere(ro, rd, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);
      if (b > a) {
        float ds = (b - a) / float(max(uStepsView, 1));
        for (int i = 0; i < uStepsView; i++) {
          vec3 q = ro + rd * (a + ds * (float(i) + 0.5));
          mx = max(mx, cloudDensity(q, uTime * P_EVO_SPEED));
        }
      }
    }
    return vec3(clamp(mx, 0.0, 1.0));
  }

  // E3 调试通道 11~14：分别只看 低层 / 中层 / 高层 / 深对流 的密度（灰阶，最大密度/4 归一化）。
  // 用来检查多形态云各自分布是否跟天气图对上，不参与正式画面。
  if (uDebugView >= 11 && uDebugView <= 14) {
    float mx = 0.0;
    float e0, e1;
    if (raySphere(ro, rd, profCloudTop(), e0, e1)) {
      float a = max(e0, tEnter);
      float b = min(e1, tExit);
      float g0, g1;
      if (raySphere(ro, rd, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);
      if (b > a) {
        float ds = (b - a) / float(max(uStepsView, 1));
        float c = clamp(uCloudCover, 0.0, 1.0);
        float cg = smoothstep(0.0, 0.80, c);
        float ph = uTime * P_EVO_SPEED;
        for (int i = 0; i < uStepsView; i++) {
          vec3 q = ro + rd * (a + ds * (float(i) + 0.5));
          vec3 bq = worldToPlanet(q);
          float r = length(bq);
          if (r < P_CLOUD_BOTTOM[0] || r > P_CLOUD_TOP[0]) continue;
          float t = (r - P_CLOUD_BOTTOM[0]) / (P_CLOUD_TOP[0] - P_CLOUD_BOTTOM[0]);
          vec3 radial = bq / r;
          vec2 wuv = weatherUV(radial, ph);
          vec4 W = texture(uWeather, wuv);
          float land = smoothstep(0.25, 0.75, textureLod(uLandMask, sphereUV(radial), 2.0).r);
          float d = 0.0;
          if (uDebugView == 11) d = (t < 0.22) ? lowCloudDensity(bq, radial, t, ph, c, W, land) : 0.0;
          else if (uDebugView == 12) d = (t > 0.12 && t < 0.82) ? midCloudDensity(bq, radial, t, ph, c, W) : 0.0;
          else if (uDebugView == 13) d = (t > 0.62) ? highCloudDensity(bq, radial, t, ph, c, W) : 0.0;
          else d = (t > 0.02 && t < 0.98) ? deepConvectionDensity(bq, radial, t, ph, c, W) : 0.0;
          mx = max(mx, d * cg);
        }
      }
    }
    return vec3(clamp(mx / 4.0, 0.0, 1.0));
  }

  // 通道 3：主步进实际次数 / uStepsView。复算主循环的步进骨架，只数步不积分。
  // [B] 合并时补上
  if (uDebugView == 3) {
    float t3 = tEnter;
    int steps = 0;

    float cA3 = 0.0, cB3 = 0.0;
    bool hasC3 = false;
    float e0, e1;
    if (raySphere(ro, rd, profCloudTop(), e0, e1)) {
      float a = max(e0, tEnter);
      float b = min(e1, tExit);
      float g0, g1;
      if (raySphere(ro, rd, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);
      if (b > a) { cA3 = a; cB3 = b; hasC3 = true; }
    }

    float atmSteps3 = float(hasC3 ? max(uStepsView / 2, 1) : uStepsView);
    float cloudSteps3 = float(hasC3 ? max(uStepsView - uStepsView / 2, 1) : 1);
    float dsAtm3 = span / atmSteps3;
    float dsCloud3 = hasC3 ? (cB3 - cA3) / cloudSteps3 : 0.0;

    for (int i = 0; i < uStepsView; i++) {
      if (t3 >= tExit) break;
      float tNext;
      if (hasC3 && t3 < cA3)       tNext = min(cA3, t3 + dsAtm3);
      else if (hasC3 && t3 < cB3)  tNext = min(cB3, t3 + dsCloud3);
      else                          tNext = min(tExit, t3 + dsAtm3);
      float ds = tNext - t3;
      if (ds <= 0.0) { t3 = tNext; continue; }
      t3 = tNext;
      steps++;
    }

    float ratio = clamp(float(steps) / float(max(uStepsView, 1)), 0.0, 1.0);
    return debugStepRamp(ratio);
  }

  // ---- 云层在视线上的区间：先按外壳求交，再挖掉内球 ----
  float cA = 0.0, cB = 0.0;       // 进云、出云的距离
  bool hasCloud = false;
  float e0, e1;
  if (raySphere(ro, rd, profCloudTop(), e0, e1)) {
    float a = max(e0, tEnter);
    float b = min(e1, tExit);
    float g0, g1;
    if (raySphere(ro, rd, profCloudBottom(), g0, g1) && g0 > 0.0) b = min(b, g0);
    if (b > a) { cA = a; cB = b; hasCloud = true; }
  }

  // 步数预算：有云就对半分 —— 云层很薄（0.0025 个行星半径），
  // 若和大气的 0.3 共用一个均匀步长，云只会被采到一两步，出来是色块
  float atmSteps = float(hasCloud ? max(uStepsView / 2, 1) : uStepsView);
  float cloudSteps = float(hasCloud ? max(uStepsView - uStepsView / 2, 1) : 1);
  float dsAtm = span / atmSteps;
  float dsCloud = hasCloud ? (cB - cA) / cloudSteps : 0.0;

  float cosT = dot(uSunDir, rd);
  float phaseR = 3.0 / (16.0 * PI) * (1.0 + cosT * cosT);
  float phaseM = hgPhase(cosT, mieG());
  float phaseH = hgPhase(cosT, profHazeG());
  // P1-3：用视线穿过云层的中点高度定这一像素的云型相位 g（主循环不碰）
  float tAvg = 0.5;
  if (hasCloud) {
    vec3 pMid = ro + rd * ((cA + cB) * 0.5);
    tAvg = clamp((length(pMid) - profCloudBottom()) / (profCloudTop() - profCloudBottom()), 0.0, 1.0);
  }
  float phaseC = cloudPhase(cosT, tAvg);
  float isoC = 1.0 / (4.0 * PI);

  float t = tEnter;
  vec3 L = vec3(0.0);
  vec3 T = vec3(1.0);             // 视线累积透过率：大气和云一起吃，三通道各自衰减

  for (int i = 0; i < uStepsView; i++) {
    if (t >= tExit) break;

    // 这一个 for 会走完三段：接近云 → 穿云 → 出云之后再到大气的顶
    float tNext;
    if (hasCloud && t < cA)       tNext = min(cA, t + dsAtm);
    else if (hasCloud && t < cB)  tNext = min(cB, t + dsCloud);
    else                          tNext = min(tExit, t + dsAtm);

    float ds = tNext - t;
    if (ds <= 0.0) { t = tNext; continue; }

    vec3 p = ro + rd * (t + 0.5 * ds);
    t = tNext;

    float rp = length(p);
    float h = max(rp - P_PLANET_R, 0.0);
    float dR = atmosphereDensityR(h);
    float dM = atmosphereDensityM(h);
    // P0-2 补齐：视线自身这一段的消光也要算臭氧（原来只有"看向太阳"那段算了，
    // 天空因此偏亮偏白，日落的紫红过渡被冲淡）
    vec3 extA = betaR() * dR + betaMExt() * uAtmoMieScale * dM
              + vec3(P_BETA_O * atmosphereDensityO(h))
              + ch4Beta() * ch4Density(h)
              + profHazeExt(h);
    vec3 scaR = betaR() * dR;
    vec3 scaM = betaMSca() * uAtmoMieScale * dM;
    vec3 scaH = profHazeExt(h) * phaseH;
    vec3 scaA = scaR * phaseR + scaM * phaseM + scaH;

    float dc = cloudDensity(p, uTime * P_EVO_SPEED);   // 区间外直接 0，连噪声都不采

    if (dc >= 0.002) {
      float tauC = cloudSunTau(p);
      vec3 planetT = transmittanceToSun(p);
      // B2：多散射漫射项（用不含云的 planetT 估能量，云再把整体一起衰减）
      vec3 msSca = (scaR + scaM + profHazeExt(h)) * atmoMultiScatterIso(planetT) * isoC;
      float powder = (P_POWDER_K * uPowderK > 0.0) ? (1.0 - exp(-P_POWDER_K * uPowderK * dc)) : 1.0;

      // 单次：带银边前向瓣
      vec3 Ts1 = exp(-profCloudSigma() * uCloudSigmaScale * tauC) * planetT;
      L += T * (profCloudSigma() * uCloudSigmaScale * dc * powder * phaseC) * Ts1 * uSunIllum * profCloudTint() * ds;

      // 二、三次：各向同性，能量 0.6 / 0.3，光学厚度逐次打折
      vec3 Ts2 = exp(-profCloudSigma() * uCloudSigmaScale * tauC * P_MS_FALLOFF) * planetT;
      vec3 Ts3 = exp(-profCloudSigma() * uCloudSigmaScale * tauC * P_MS_FALLOFF * P_MS_FALLOFF) * planetT;
      // P2-1-A：多散射查表（LUT 未启用时 msK=1，等价于原来的 0.6/0.3 近似）
      vec3 msK = multScatter(h, dot(p / rp, uSunDir));
      L += T * (profCloudSigma() * uCloudSigmaScale * dc * powder * isoC)
         * (Ts2 * P_MS_ENERGY2 + Ts3 * P_MS_ENERGY3) * msK * uSunIllum * profCloudTint() * ds;

      // 这一段空气也在云里，一样被同一个太阳透过率照亮（含 B2 大气多散射）
      L += T * (scaA + msSca) * Ts1 * uSunIllum * ds;

      T *= exp(-profCloudSigma() * uCloudSigmaScale * dc * ds);
    } else {
      // 不在云里，但上方可能有云挡着太阳（A3.2 的云影就是这一项）
      // B2：这里把大气自身的透过率 Ta 单独留出来给多散射近似用，云遮挡只乘在最终直射项上
      vec3 Ta = transmittanceToSun(p);
      vec3 Ts = Ta;
      // 夜侧/深昏影 Ta 已经接近 0，云影再乘一遍也看不出来，省掉这一步 cloudSunTau 的 24 次密度采样
      if (rp < profCloudTop() && max(Ta.r, max(Ta.g, Ta.b)) > 0.001)
        Ts = Ta * exp(-profCloudSigma() * uCloudSigmaScale * cloudSunTau(p));
      vec3 msSca = (scaR + scaM + profHazeExt(h)) * atmoMultiScatterIso(Ta) * isoC;
      // P4-2 夜侧气辉：太阳被挡住（Ts≈0）时加微弱蓝绿自发光，白天不动
      float glowMask = (max(Ts.r, max(Ts.g, Ts.b)) < 0.001) ? 1.0 : 0.0;
      L += T * ((scaA + msSca) * Ts * uSunIllum + airglow(h) * glowMask) * ds;
    }

    T *= exp(-extA * ds);            // 空气的消光：云前面那层要把云染色，云后面那层要被云挡住
    // 透过率已经低到 8-bit 基本看不见，后面再采样云/地面/空气只会白算
    if (max(T.r, max(T.g, T.b)) < 0.0015) break;
  }

  // A3.3 地面：撞到行星表面，最后一个采样点就是地面本身。
  // 太阳在背面（cos < 0）时地面不发光，但前面那段天空散射要留着，不能整像素清零
  if (hitGround && max(T.r, max(T.g, T.b)) > 0.001) {
    vec3 gp = ro + rd * tExit;
    vec3 nrm = normalize(gp);                 // 球面法线 = 归一化位置
    float cosSun = dot(nrm, uSunDir);
    if (cosSun >= 0.0) {
      // F1：球面经纬度 UV 采样真彩色贴图（地球 Blue Marble / 火星 Viking / 土卫六 Cassini 938nm）。
      // 星球自转：先把世界落点转回星球固连坐标，再算贴图经纬度，地表和云就一起跟着转。
      // 土卫六的 NASA 图是 0°E→360°E 从左到右（地球、火星是 -180°→180°），所以经度要多转半圈。
      // 贴图 UV 与 groundAlbedo() 的整体色调/亮度缩放配合使用。
      vec3 bp = worldToPlanet(gp);
      vec3 bnrm = normalize(bp);
      float gu = 0.5 - atan(bnrm.z, bnrm.x) / (2.0 * PI);
      float gv = 0.5 - asin(clamp(bnrm.y, -1.0, 1.0)) / PI;
      if (profTexPreset() == 2) gu += 0.5;
      vec2 gUV = vec2(gu, gv);
      float texel = 1.0 / 4096.0;
      // 球面等距柱 UV 的解析导数：直接 dFdx(gUV) 在经度 ±180° 接缝处会从 1 跳到 0，
      // 硬件按它选 mip 会在接缝上挑到最低级 mip，糊出一条竖线。用解析梯度让接缝两侧 mip 连续。
      float gr2 = max(bnrm.x * bnrm.x + bnrm.z * bnrm.z, 1e-5);
      vec3 gradU = vec3(bnrm.z, 0.0, -bnrm.x) / (2.0 * PI * gr2);
      vec3 gradV = vec3(0.0, -1.0 / (PI * sqrt(gr2)), 0.0);
      vec2 gDDx = vec2(dot(gradU, dFdx(bnrm)), dot(gradV, dFdx(bnrm)));
      vec2 gDDy = vec2(dot(gradU, dFdy(bnrm)), dot(gradV, dFdy(bnrm)));

      // 三张贴图按星球预设选：0 地球 / 1 火星 / 2 土卫六（都是 4096×2048 RGBA8）
      vec3 gCol;
      float hC, hU, hV, gMask;
      if (profTexPreset() == 1) {
        gCol = textureGrad(uGroundTexMars, gUV, gDDx, gDDy).rgb;
        hC = textureGrad(uTopoTexMars, gUV, gDDx, gDDy).r;
        hU = textureGrad(uTopoTexMars, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
        hV = textureGrad(uTopoTexMars, gUV + vec2(0.0, texel), gDDx, gDDy).r;
        gMask = textureGrad(uLandMaskMars, gUV, gDDx, gDDy).r;
      } else if (profTexPreset() == 2) {
        gCol = textureGrad(uGroundTexTitan, gUV, gDDx, gDDy).rgb;
        hC = textureGrad(uTopoTexTitan, gUV, gDDx, gDDy).r;
        hU = textureGrad(uTopoTexTitan, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
        hV = textureGrad(uTopoTexTitan, gUV + vec2(0.0, texel), gDDx, gDDy).r;
        gMask = textureGrad(uLandMaskTitan, gUV, gDDx, gDDy).r;
      } else {
        gCol = textureGrad(uGroundTex, gUV, gDDx, gDDy).rgb;
        hC = textureGrad(uTopoTex, gUV, gDDx, gDDy).r;
        hU = textureGrad(uTopoTex, gUV + vec2(texel, 0.0), gDDx, gDDy).r;
        hV = textureGrad(uTopoTex, gUV + vec2(0.0, texel), gDDx, gDDy).r;
        gMask = textureGrad(uLandMask, gUV, gDDx, gDDy).r;
      }
      vec3 albedo = gCol * groundAlbedo() * uGroundAlbedoScale;

      // F3 PBR 地面：按海陆掩膜 + 极地/雪色把地表分成海面 / 陆地 / 冰盖三类，
      // 每类给独立 F0 + roughness，统一走 Cook-Torrance GGX 高光 + 能量守恒漫反射。
      // 地球：掩膜白=陆黑=海，陆地再分出雪/冰（高亮低饱和雪色或高纬极地）；
      // 火星：没有液态海洋，掩膜黑（高纬极冠）直接算冰盖；
      // 土卫六：掩膜黑=甲烷湖，按低粗糙度镜面水面处理，不做水冰分类。
      float landW = smoothstep(0.25, 0.75, gMask);
      if (profTexPreset() == 1) landW = 1.0;
      float seaW = 1.0 - landW;

      float lumaG = dot(gCol, vec3(0.2126, 0.7152, 0.0722));
      float satG = max(max(gCol.r, gCol.g), gCol.b) - min(min(gCol.r, gCol.g), gCol.b);
      float snowCol = smoothstep(0.68, 0.90, lumaG) * (1.0 - smoothstep(0.06, 0.18, satG));
      float iceRaw = 0.0;
      if (uPlanetPreset == 0) {
        iceRaw = max(snowCol, smoothstep(0.96, 0.985, abs(bnrm.y)));
      } else if (profTexPreset() == 1) {
        iceRaw = max(1.0 - clamp(gMask, 0.0, 1.0), snowCol);   // 火星极冠 = 掩膜 0
      }
      float iceW = clamp(landW * iceRaw, 0.0, 1.0);
      float landNoIceW = landW - iceW;

      // 材质参数（文档 F3）：海面 F0=0.02 / roughness=0.30，另乘 0.06 的耀斑增益。
      // 轨道视角看的是风浪平均粗糙度，不是平静水面的镜面 0.08~0.15；再压一档镜面增益，
      // 避免 GGX 太阳耀斑过曝盖住海面（水体的方向性散射/偏振衰减在简化模型里并入该增益）。
      // 冰盖 F0=0.04 / roughness=0.28（0.25~0.35），陆地 F0=0.03 / roughness=0.85（0.03~0.05 / 0.65~0.85）。
      // 陆地取高粗糙 + 低 F0，避免干燥沙尘地表也泛出明显宽高光、把火星整盘洗白。
      // 优化：雪/冰原本 rough=0.28 + specGain=1.0 叠加地形 bump，会产生逐像素针尖状 GGX 火点（雪面闪点）；
      // 抬到 0.55 并把陆地/冰面高光整体压到 0.5 以内，再对镜面能量做软压缩，保留宽高光、去掉火点。
      vec3 F0 = vec3(0.03) * landNoIceW + vec3(0.04) * iceW + vec3(0.02) * seaW;
      float rough = 0.85 * landNoIceW + 0.55 * iceW + 0.30 * seaW;
      float specGain = mix(0.45, 0.06, seaW);
      // H3：土卫六/自定义液态烃湖 —— 更平滑镜面、更低粗糙度、更强天空镜面反射
      if (profLiquidType() > 0.5) {
        rough = mix(rough, 0.07, seaW);
        specGain = mix(specGain, 1.35, seaW);
      }
      float alpha = rough * rough;
      float a2 = alpha * alpha;

      // F1 地形 bump：用地形浮雕灰度的 UV 梯度扰动球面法线，
      // 让山脉/海沟起伏在光照下出现立体明暗（8.0 为强度，可调）。
      // 水面不做 bump（海面/湖面在行星尺度是光滑平面），否则地形噪声会把 GGX 高光打散成火点。
      vec3 up = abs(bnrm.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
      vec3 btangent = normalize(cross(up, bnrm));
      vec3 bbitangent = normalize(cross(bnrm, btangent));
      float bumpW = 1.0 - seaW;
      vec3 bn = normalize(bnrm
          + (btangent   * ((hC - hU) * 8.0)
          +  bbitangent * ((hC - hV) * 8.0)) * bumpW);
      vec3 n = normalize(planetToWorld(bn));
      float c = max(dot(n, uSunDir), 0.0);

      vec3 V = normalize(ro - gp);
      vec3 H = normalize(V + uSunDir);
      float NdotL = c;
      float NdotV = max(dot(n, V), 1e-3);
      float NdotH = max(dot(n, H), 0.0);
      float VdotH = max(dot(V, H), 0.0);

      // GGX / Trowbridge-Reitz 法线分布
      float dDen = NdotH * NdotH * (a2 - 1.0) + 1.0;
      float D = a2 / max(PI * dDen * dDen, 1e-6);
      // Smith-Schlick 几何项（G1L × G1V）
      float k = (rough + 1.0) * (rough + 1.0) * 0.125;
      float G1L = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
      float G1V = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
      float G = G1L * G1V;
      // Schlick 菲涅尔：把 F2 的 0.02 + 0.98(1-N·V)^5 推广成三通道 F0、按半角向量 V·H
      vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);
      vec3 specBRDF = F * (D * G / max(4.0 * NdotV * NdotL, 1e-5)) * specGain;
      // 软压缩镜面峰值：对屏幕空间的孤立火点做能量压缩，总能量基本不变，避免白点闪烁
      float specPeak = max(specBRDF.r, max(specBRDF.g, specBRDF.b));
      specBRDF /= 1.0 + specPeak * 1.6;
      // 能量守恒：镜面反射走的能量从漫反射里扣掉
      vec3 diffBRDF = albedo * (1.0 - F) / PI;
      vec3 ground = (diffBRDF + specBRDF) * NdotL;

      vec3 Tsun = sunTransmittanceCombined(gp);  // 含大气消光 + 云影，行星挡住就是 0
      L += T * ground * Tsun * uSunIllum;
    }
  }

  // P2-2：太阳盘 + 日晕（返回前叠加）。视线正对太阳时叠一个圆形亮盘，
  // 盘外用高斯光晕平滑衰减；透过率随太阳高度变，所以日晕也跟着变。
  float theta = acos(clamp(cosT, -1.0, 1.0));   // 视线与太阳的夹角
  float disk = 1.0 - smoothstep(P_SUN_ANGULAR_R - P_SUN_DISK_EDGE, P_SUN_ANGULAR_R + P_SUN_DISK_EDGE, theta);
  float halo = exp(-pow(max(theta - P_SUN_ANGULAR_R, 0.0) / P_SUN_HALO_SIGMA, P_SUN_HALO_POW)) * (1.0 - disk);
  float sunTerm = disk + halo * P_SUN_HALO_GAIN;
  if (sunTerm > 1e-3) {
    vec3 sunT = transmittanceToSun(ro);         // 从相机看太阳方向的大气/行星遮挡
    // 优化：日面线性辐射降到 0.35×，仍远超 ACES 白点，但不再让 bloom 把半个太阳大小糊成光球
    L += uSunIllum * sunT * sunTerm * 0.35;
  }

  // P1 星空修复：原来只允许纯太空方向（span<=0）出星，站在大气里永远看不到夜空。
  // 现在未撞地面的视线都加星光，并乘以整条视线的透过率 T（薄云/大气正当地衰减）。
  if (!hitGround) {
    float sunFade = smoothstep(0.05, 0.55, theta);
    L += starfield(rd) * sunFade * T;
  }

  return clamp(L, 0.0, 1e3);
}

// P1 近地局部坐标辐射路径：相机离地 <100 km 时走这里，几何 double + 局部 km 采样。
vec3 traceRadianceNear(vec3 rdWorld, vec2 ndc) {
  // 局部射线用 double 从局部相机基直接构造：地平线在 2 m 眼高下求交对方向极端敏感，
  // 不能先转世界再点积回局部（float 舍入会让切线附近的地面距离在列间跳公里级）。
  vec3 rd;
  dvec3 rdD;
  if (uNearCamValid) {
    double thf = double(uTanHalfFov);
    dvec3 loc = normalize(dvec3(uNearCamFwdL)
      + double(ndc.x) * thf * double(uAspect) * dvec3(uNearCamRightL)
      + double(ndc.y) * thf * dvec3(uNearCamUpL));
    rdD = loc;
    rd = vec3(loc);
  } else {
    rd = normalize(vec3(dot(rdWorld, uNearRight), dot(rdWorld, uNearUp), dot(rdWorld, uNearSouth)));
    rdD = dvec3(rd);
  }
  vec3 sunP = worldToPlanet(uSunDir);

  float tEnter, tExit;
  bool hitGround;
  nearAtmosphereRange(rdD, tEnter, tExit, hitGround);
  float span = max(tExit - tEnter, 0.0);

  // 云层区间：相机可能在云底以下 / 云层内 / 云顶以上，统一取“半径介于云底与云顶之间”的射线区间
  float cA = 0.0, cB = 0.0;
  bool hasCloud = false;
  {
    double e0, e1;
    if (nearRaySphereKm(rdD, profCloudTop(), e0, e1)) {
      double g0, g1;
      bool hitBot = nearRaySphereKm(rdD, profCloudBottom(), g0, g1);
      float rCam = uNearRkm + uNearAltKm;
      float rBot = uNearRkm * profCloudBottom();
      float rTop = uNearRkm * profCloudTop();
      double ca = 0.0, cb = 0.0;
      bool ok = false;
      if (rCam < rBot) {
        // 相机在云底以下（位于云底球内部）：向上穿出云底球面才进入云层（远根 g1），再从云顶球面穿出
        if (hitBot && g1 > 0.0) { ca = max(g1, double(tEnter)); cb = min(e1, double(tExit)); ok = cb > ca; }
      } else if (rCam <= rTop) {
        // 相机在云层内部：从相机出发，向上到云顶出口 / 向下到云底入口
        ca = max(0.0, double(tEnter)); cb = min(e1, double(tExit)); ok = cb > ca;
        if (hitBot && g0 > 0.0) cb = min(cb, g0);
        ok = ok && cb > ca;
      } else {
        // 相机在云顶以上：从云顶入口进入，穿过云层到云底
        if (hitBot && g0 > 0.0) { ca = max(e0, double(tEnter)); cb = min(g0, double(tExit)); ok = cb > ca; }
      }
      if (ok) { cA = float(ca); cB = float(cb); hasCloud = true; }
    }
  }

  
  float cosT = dot(rdWorld, uSunDir);
  float phaseR = 3.0 / (16.0 * PI) * (1.0 + cosT * cosT);
  float phaseM = hgPhase(cosT, mieG());
  float tAvg = 0.5;
  if (hasCloud) {
    NearSample sm = nearSampleAt(rd, 0.5 * (cA + cB));
    tAvg = clamp((sm.rNorm - profCloudBottom())
               / (profCloudTop() - profCloudBottom()), 0.0, 1.0);
  }
  float phaseC = cloudPhase(cosT, tAvg);
  float isoC = 1.0 / (4.0 * PI);

  vec3 L = vec3(0.0);
  vec3 T = vec3(1.0);
  gNearCloudTau = 0.0;

  // 优化：近地步进预算改由 uStepsView 统一控制（默认 96 时保持原 48/64/48 与 144 不变；
  // --steps 48 时自动减半，高帧率档可显著减负而画面结构不变）。
  int qSteps = clamp(uStepsView, 32, 96);
  if (hasCloud) {
    float preLen = max(cA - tEnter, 0.0);
    float postLen = max(tExit - cB, 0.0);
    // 第 8 轮（性能）：掠云 2K/120fps 目标——云步数上限 160→72（远端已按步长 LOD 淡出为平滑 base，
    // 不再需要 1.6 km/步）；近地大气预算减半（16~32 步）。
    int atmBudget = uSkimOn ? clamp(qSteps / 3, 16, 32) : clamp(qSteps / 2, 20, 48);
    int cloudBudget = uSkimOn ? 40 : clamp((qSteps * 2) / 3, 32, 64);
    if (!uSkimOn) cloudBudget = clamp(int(ceil(max(cB - cA, 0.0f) / 3.2f)), cloudBudget, 160);
    int preSteps = (preLen + postLen > 1e-6) ? int(floor(float(atmBudget) * preLen / (preLen + postLen) + 0.5)) : 0;
    if (preLen > 1e-4 && preSteps < 4) preSteps = 4;
    int postSteps = atmBudget - preSteps;
    if (postLen > 1e-4 && postSteps < 4) { postSteps = 4; preSteps = atmBudget - 4; }
    integrateNearAtmo(rd, rdWorld, tEnter, cA, preSteps, sunP, phaseR, phaseM, L, T);
    integrateNearCloud(rd, rdWorld, cA, cB, cloudBudget, sunP, phaseR, phaseM, phaseC, isoC, L, T);
    integrateNearAtmo(rd, rdWorld, cB, tExit, postSteps, sunP, phaseR, phaseM, L, T);
  } else {
    integrateNearAtmo(rd, rdWorld, tEnter, tExit, clamp((qSteps * 3) / 2, 48, 144), sunP, phaseR, phaseM, L, T);
  }

  // 地面
  if (hitGround && max(T.r, max(T.g, T.b)) > 0.001) {
    NearSample gs = nearSampleAt(rd, tExit);
    vec3 bpUnit = gs.radialP * gs.rNorm;
    vec3 gcol = T * shadeGroundNear(bpUnit, gs.radialP, gs.rNorm, rdWorld, sunP, tExit);
    L += gcol;
  }

  // 太阳盘 + 日晕：相机在近地，用近地 LUT 查询（不经过世界坐标 ro）
  float theta = acos(clamp(cosT, -1.0, 1.0));
  float disk = 1.0 - smoothstep(P_SUN_ANGULAR_R - P_SUN_DISK_EDGE, P_SUN_ANGULAR_R + P_SUN_DISK_EDGE, theta);
  float halo = exp(-pow(max(theta - P_SUN_ANGULAR_R, 0.0) / P_SUN_HALO_SIGMA, P_SUN_HALO_POW)) * (1.0 - disk);
  float sunTerm = disk + halo * P_SUN_HALO_GAIN;
  if (sunTerm > 1e-3) {
    vec3 camUpP = worldToPlanet(uNearUp);
    vec3 sunT = transmittanceToSunLocal(uNearAltKm / max(uNearRkm, 1e-3), camUpP, sunP);
    L += uSunIllum * sunT * sunTerm * 0.35;
  }

  // P1 暮光近似：太阳刚落到地平线下时，高空残余散射让天空保持蓝调/暖边（真实效果来自数十公里高空，
  // 指数大气在 LUT 里几乎为零，这里补一个只作用于近地天空的解析余晖，随暮光加深快速衰减）。
  if (!hitGround) {
    float sEl = clamp(uNearSunSin, -1.0, 1.0);
    float twAmt = smoothstep(-0.22, -0.02, sEl) * (1.0 - smoothstep(-0.08, 0.01, sEl));
    if (twAmt > 0.001) {
      float azF = max(cosT, 0.0);
      float hF = exp(-max(rdWorld.y, 0.0) * 3.0);
      float warm = pow(azF, 6.0) * (1.0 - smoothstep(0.0, 0.25, max(rdWorld.y, 0.0)));
      vec3 cool = vec3(0.030, 0.065, 0.170) * (0.35 + 0.65 * azF);
      vec3 warmC = vec3(0.28, 0.13, 0.05);
      vec3 tw = (cool + warmC * warm) * hF * twAmt;
      L += tw * (0.5 + 0.5 * T);
    }
  }

  // P1 星空修复：没撞地面的视线都能透出星光，被整条视线透过率 T（大气+云）衰减；
  // 再用本地太阳高度角压掉白天/暮光的星点（el<-7° 全亮，el>+1° 完全淹没）。
  if (!hitGround) {
    float sunFade = smoothstep(0.05, 0.55, theta);
    float nightF = 1.0 - smoothstep(-0.12, 0.02, clamp(uNearSunSin, -1.0, 1.0));
    // 星空穿云：T 中已有 1 倍云/大气消光，再补 0.5 倍云消光，厚云明显压暗星点、薄云仍保留星空
    float cloudTauRay = profCloudSigma().r * uCloudSigmaScale * gNearCloudTau;
    float starCloudT = exp(-cloudTauRay * 0.5);
    L += starfield(rdWorld) * sunFade * T * nightF * starCloudT;
  }

  return clamp(L, 0.0, 1e3);
}
// [/TRACE]
