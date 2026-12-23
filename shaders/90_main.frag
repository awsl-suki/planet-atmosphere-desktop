// 屏幕最后一道：算光线、调 traceRadiance、累积、输出到累积缓冲
//
// 【J3 合并 · B 侧改动】在 A 原版（通道 0 + 通道 6）基础上：
//   1) 通道 0~5 统一走 traceRadiance（1/4/5 由 traceRadiance 内部特判，
//      2/3 由 traceRadiance 内的 [B] 分支处理，不再落到紫色占位）
//   2) 增加时间累积：读上一帧 uAccum，和本帧辐射相加
//   3) 声明 uAccum（纹理单元 1，与 uNoise 的单元 0 分开）
//   rd 的构造、通道 6 的距离伪彩完全保留 A 原版。
//
// 【阶段 C · TAA】
//   C1 子像素抖动：uFrame 驱动 Halton(2,3) 序列，每帧把采样位置错开 ±0.5 像素；
//   C2 运动重投影：用上一帧相机基向量（uPrevCam*）把当前样本的世界落点投回
//      上一帧的屏幕 uv，从上一帧累积缓冲的双线性采样读历史，而不是死板地读同位置。

layout(location = 0) out vec4 outColor;

// [B] 上一帧累积缓冲（单元 1）。uNoise 在单元 0，两者不能共用同一个单元。
uniform sampler2D uAccum;

// [RAMP]
// 距离伪彩：近蓝 → 青 → 黄 → 远红
vec3 distanceRamp(float t) {
  t = clamp(t, 0.0, 1.0);
  vec3 c0 = vec3(0.03, 0.08, 0.40);
  vec3 c1 = vec3(0.10, 0.60, 0.95);
  vec3 c2 = vec3(0.95, 0.85, 0.20);
  vec3 c3 = vec3(0.85, 0.12, 0.08);
  if (t < 0.33) return mix(c0, c1, t / 0.33);
  if (t < 0.66) return mix(c1, c2, (t - 0.33) / 0.33);
  return mix(c2, c3, (t - 0.66) / 0.34);
}
// [/RAMP]

// ================= [C1] Halton 低差异序列 =================
// 第 index 个 base 进制 Halton 数，落在 (0, 1)。基 2 和基 3 互质，
// 两个方向拼起来就是分布很均匀的 2D 子像素采样点，比纯随机收敛快。
float halton(int index, int base) {
  float f = 1.0;
  float r = 0.0;
  int i = index;
  while (i > 0) {
    f /= float(base);
    r += f * float(i - (i / base) * base);
    i /= base;
  }
  return r;
}

// ================= [C2] 运动重投影 =================
// 一个像素的“深度近似”：沿 rd 看到的地物距离；-1 表示看到的是太空（无穷远）。
// 只用于重投影，不参与着色，所以云和大气用球壳近似就够。
// solid=true 表示打中会随星球自转的地表或云壳；大气外晕本身是球对称的，不算 solid。
float reprojDist(vec3 ro, vec3 rd, out bool solid) {
  solid = false;
  float t0, t1;
  // 1) 打中地表：用海平面球面交点
  if (raySphere(ro, rd, P_PLANET_R, t0, t1) && t0 > 0.0) { solid = true; return t0; }
  // 2) 没打中地表但穿过云壳（贴边那一圈云）：用云顶交点
  if (raySphere(ro, rd, profCloudTop(), t0, t1) && t0 > 0.0) { solid = true; return t0; }
  // 3) 擦过大气外晕：取视线离地心最近的点当作等效落点
  float tc = -dot(ro, rd);
  if (tc > 0.0) {
    vec3 q = ro + rd * tc;
    float ra = profAtmoTop();
    if (dot(q, q) < ra * ra) return tc;
  }
  // 4) 纯星空 / 太阳盘：无穷远
  return -1.0;
}

// 用当前像素的“未抖动中心光线”找世界落点，再投影回上一帧相机，得到上一帧的 uv。
// 返回 false 表示这块像素没有可用的历史：
//   * 落点跑出上一帧画面外；
//   * 上一帧相机在同一位置看到的不是同一个物体（新露出的边缘 / 遮挡变化），
//     这种像素若继续叠加旧历史就会出现糊边、拖影，必须作废。
bool reprojectUV(vec3 ro, vec2 uvCenter, out vec2 uvPrev) {
  vec2 ndcC = uvCenter * 2.0 - 1.0;
  vec3 rdC = normalize(
      uCamForward
    + ndcC.x * uTanHalfFov * uAspect * uCamRight
    + ndcC.y * uTanHalfFov * uCamUp);

  bool curSolid;
  float tCur = reprojDist(ro, rdC, curSolid);
  bool curHit = tCur > 0.0;
  vec3 pCur = curHit ? (ro + rdC * tCur) : vec3(0.0);

  // 星球自转：同一块地表/云在当前帧的世界位置是 pCur，按上一帧自转角转回去
  // 就是它在上一帧的世界位置 R_y(prevRot - curRot) * pCur；再投影到上一帧相机。
  vec3 pMoved = curSolid ? rotateY(pCur, uPrevPlanetRot - uPlanetRot) : pCur;

  // 世界点 → 上一帧相机空间；背景没有位置，直接用方向（无穷远）
  vec3 d = curHit ? (pMoved - uPrevCamPos) : rdC;
  float z = dot(d, uPrevCamForward);
  // 近地 2 m 眼高时地面落点到相机的距离只有 ~1e-6 行星半径，不能沿用轨道尺度阈值
  float zEps = uNearOn ? 1e-9 : 1e-5;
  if (z <= zEps) return false;                       // 在上一帧相机背后
  vec2 ndcP;
  ndcP.x = dot(d, uPrevCamRight) / (z * uPrevTanHalfFov * uPrevAspect);
  ndcP.y = dot(d, uPrevCamUp)    / (z * uPrevTanHalfFov);
  uvPrev = ndcP * 0.5 + 0.5;
  if (uvPrev.x < 0.0 || uvPrev.x > 1.0 || uvPrev.y < 0.0 || uvPrev.y > 1.0) return false;

  // 用上一帧相机在 uvPrev 处重新打一条光线，核对它看到的物体和当前是否一致
  vec3 rdPrev = normalize(
      uPrevCamForward
    + ndcP.x * uPrevTanHalfFov * uPrevAspect * uPrevCamRight
    + ndcP.y * uPrevTanHalfFov * uPrevCamUp);
  bool prevSolid;
  float tPrev = reprojDist(uPrevCamPos, rdPrev, prevSolid);
  bool prevHit = tPrev > 0.0;
  if (curHit != prevHit) return false;               // 一边太空、一边星球：新露出 / 刚移出
  if (curSolid != prevSolid) return false;           // 地表/云和大气外晕不是同一类内容
  if (curHit) {
    vec3 pPrev = uPrevCamPos + rdPrev * tPrev;
    if (distance(pMoved, pPrev) > 0.02) return false;  // 落点对不上：遮挡关系变了
  }
  return true;
}

void main() {
  // D1 调试：15 = 大气透射率 LUT（RGB），16 = LUT 的散射损失通道（A）
  // 纹理布局：横向 U 从太阳天顶角余弦 -1→+1，纵向 V 从海平面→大气顶
  if (uDebugView == 15 || uDebugView == 16) {
    vec2 luv = gl_FragCoord.xy / uResolution;
    vec4 lut = texture(uScatterLUT, luv);
    outColor = vec4(uDebugView == 15 ? lut.rgb : vec3(lut.a), 1.0);
    return;
  }

  vec2 uvCenter = gl_FragCoord.xy / uResolution;   // 像素中心（未抖动）：重投影、读历史用
  vec2 uv = uvCenter;                              // 本帧实际采样位置（抖动后）：算主光线用

  // [C1] TAA 子像素抖动：Halton(2,3) − 0.5 → ±0.5 像素，按 uFrame 逐帧轮换。
  // uFrame==0（每轮第一帧 / 调试通道）不抖，首帧和调试视图保持像素对齐。
  // 取模 64：窗口上限 ACCUM_MAX=64，正好走完一轮 64 个点再从头开始。
  if (uFrame > 0) {
    int ji = uFrame % 64;
    vec2 jpx = vec2(halton(ji, 2), halton(ji, 3)) - 0.5;
    uv += jpx / uResolution;
  }

  vec2 ndc = uv * 2.0 - 1.0;

  // 由相机基向量直接生成视线，不用矩阵求逆，少一处出错的可能
  vec3 rd = normalize(
      uCamForward
    + ndc.x * uTanHalfFov * uAspect * uCamRight
    + ndc.y * uTanHalfFov * uCamUp);
  vec3 ro = uCamPos;

  // 通道 6：视线在大气里的长度（纯几何量，在 main 里特判）
  if (uDebugView == 6) {
    float tEnter, tExit;
    bool hitGround;
    atmosphereRange(ro, rd, tEnter, tExit, hitGround);

    float d = max(tExit - tEnter, 0.0);
    if (d < 0.000001) {
      outColor = vec4(0.0, 0.0, 0.0, 1.0);
      return;
    }
    vec3 col = distanceRamp(d / P_DIST_MAX);
    if (hitGround) col = mix(col, vec3(0.12), 0.45);
    outColor = vec4(col, 1.0);
    return;
  }

  // 通道 0~5：全部进 traceRadiance。
  // A 已保证 traceRadiance 返回值 clamp 到 [0, 1e3]，这里不再重复夹。
  // P1：相机离地 <100 km 且是正常画面时走局部坐标路径；调试通道/轨道模式保持旧路径。
  vec3 radiance = (uNearOn && uDebugView == 0) ? traceRadianceNear(rd, ndc) : traceRadiance(ro, rd);

  // [B] 时间累积 + [C2] 运动重投影
  // 累积缓冲改成「加权和」：rgb 存 Σ(w·L)，alpha 存总权重 Σw。
  // 显示端用 rgb / alpha 还原颜色 —— 这样每个像素可以有自己的有效样本数：
  // 新露出的区域从权重 1 重新开始（不发黑），相机运动时整体自动缩短窗口。
  //
  // 静态：窗口 ACCUM_MAX（默认 64 帧）的长滑动平均，把子像素抖动攒成抗锯齿；
  // 运动：缩短到 ACCUM_MOVE 帧（默认 8 帧）—— 重投影每次都会做双线性重采样，
  //       长窗口会让移动中的细节越重采样越糊、星星拖成轨迹；短窗口既跟手又不糊。
  const int ACCUM_MOVE = 3;   // 优化：运动窗口进一步缩短，抑制重投影拖影（原 8 帧）

  // 相机是否在动：比较当前与上一帧的相机基向量
  float camMove = length(uCamPos - uPrevCamPos)
                + length(uCamRight - uPrevCamRight)
                + length(uCamUp - uPrevCamUp)
                + length(uCamForward - uPrevCamForward);
  // 星球自转也属于画面运动（绕 Y 轴，跨 0/2π 时按最小夹角折算）
  float rotMove = abs(uPlanetRot - uPrevPlanetRot);
  if (rotMove > PI) rotMove = 2.0 * PI - rotMove;
  // H0 修正（关键）：相机相对地表不动时，画面里的光照仍在动——星球自转让太阳、明暗分界线、
  // 云影在地表缓慢移动，天气图漂移让云影边界移动。若此时继续用 64 帧长历史，太阳会被拖成
  // 尾巴、地面分界线/阴影边界出现拖影。只有「自转暂停且天气冻结」才允许长累积。
  bool lightingMove = (rotMove > 2e-6) || (uWeatherDriftScale > 1e-3);
  // 15：近地相机是否真的动了，直接比「当前 / 上一帧局部相机基」，不再单靠 uNearLocalMove 标志
  // （标志一旦被宿主侧误算为 0，运动时就会退回同 uv 长累积 → 拖动拖影；这里双保险）。
  float nearBasisDiff = length(uNearCamFwdL - uPrevNearCamFwdL)
                      + length(uNearCamRightL - uPrevNearCamRightL)
                      + length(uNearCamUpL - uPrevNearCamUpL)
                      + abs(uNearAltKm - uPrevNearAltKm) * 10.0;
  bool nearCamMoved = uNearOn && (nearBasisDiff > 1e-5);
  bool moving = uNearOn ? (uNearLocalMove || nearCamMoved || lightingMove) : (camMove > 1e-5 || rotMove > 1e-5);
  // 运动时的有效历史窗口：轨道/自由飞行 3 帧；近地相机自己动 2~4 帧；
  // 相机不动只有光照在动时，地面 6 帧（太阳位移远小于 1 像素）、云顶 4 帧。
  // 静止时仍用 ACCUM_MAX=64，保留静态超采样抗锯齿画质。
  int Nmode = moving ? (uNearOn ? ((uNearAltKm > 0.1) ? ((uNearLocalMove || nearCamMoved) ? 2 : 4) : ((uNearLocalMove || nearCamMoved) ? 4 : 6)) : ACCUM_MOVE) : uAccumMax;
  float decay = (uFrame >= Nmode) ? (1.0 - 1.0 / float(Nmode)) : 1.0;

  vec2 uvPrev = vec2(0.0);
  bool hasHist;
  if (uNearOn) {
    // 14：贴地（<=0.1km）不再同 uv 累积（H0 回归：相机转头/平移时历史位置跟错，地面分界线、
    // 太阳被长历史拖成尾巴）。改为局部 y=0 地面平面重投影：
    // 当前视线与地面平面求交 → 放到上一帧局部相机基里重新投影得 uvPrev；
    // 天空不落地，用方向在上一帧相机基上的投影（相机不动时≈同 uv，转头时精确跟过去）。
    if (uNearAltKm <= 0.1 && uFrame > 0 && uNearCamValid) {
      float thf = uTanHalfFov, asp = uAspect;
      vec3 loc = normalize(uNearCamFwdL + ndc.x * thf * asp * uNearCamRightL + ndc.y * thf * uNearCamUpL);
      vec2 prevNdc = vec2(0.0);
      if (loc.y < -1e-5) {
        float t = -uNearAltKm / loc.y;
        vec3 p = vec3(loc.x * t, 0.0, loc.z * t);                  // 当前帧局部地面交点
        vec3 h = p - vec3(0.0, uPrevNearAltKm, 0.0);               // 上一帧相机位置下的局部向量
        float denom = dot(h, uPrevNearCamFwdL);
        hasHist = (denom > 1e-5);
        if (hasHist) prevNdc = vec2(dot(h, uPrevNearCamRightL) / (denom * thf * asp),
                                    dot(h, uPrevNearCamUpL) / (denom * thf));
      } else {
        float denom = dot(loc, uPrevNearCamFwdL);
        hasHist = (denom > 1e-5);
        if (hasHist) prevNdc = vec2(dot(loc, uPrevNearCamRightL) / (denom * thf * asp),
                                    dot(loc, uPrevNearCamUpL) / (denom * thf));
      }
      uvPrev = prevNdc * 0.5 + 0.5;
      if (uvPrev.x < 0.0 || uvPrev.x > 1.0 || uvPrev.y < 0.0 || uvPrev.y > 1.0) hasHist = false;
    } else if (!moving) {
      hasHist = (uFrame > 0);
      uvPrev = uvCenter;
    } else {
      hasHist = (uFrame > 0) && reprojectUV(ro, uvCenter, uvPrev);
    }
  } else {
    hasHist = (uFrame > 0) && reprojectUV(ro, uvCenter, uvPrev);
  }

  // [拖影保护] 高速甩镜历史丢弃：重投影后的像素位移超过阈值就作废旧历史，本帧单独成一份（不发黑）。
  // 阈值按屏幕宽度的 10%（≈ 水平 FOV 下每帧约 7° 角位移）换算，随分辨率/内部比例自适应：
  // 慢速转头/平移位移远小于阈值，仍走 TAA 累积保留抗锯齿；高速甩镜（每帧 >7°、位移几百 px）
  // 不再把上一帧双线性重采样后按高权重混入，避免旧画面残影拖尾。uvCenter 为本帧未抖动中心。
  if (hasHist) {
    vec2 mv = (uvPrev - uvCenter) * uResolution;
    float th = 0.10 * uResolution.x;
    if (dot(mv, mv) > th * th) hasHist = false;
  }
  // 第 7 轮：近地重投影只处理旋转（不含相机平移项），每帧平移超过 30 m（掠云 > 约 5500 km/h）时
  // 旧历史会整体错位成重影/拖糊；直接丢弃历史走单帧输出（空间步长已加密，单帧噪声可接受）。
  if (uNearOn && uNearMoveKm > 0.030) hasHist = false;

  vec4 prev = vec4(0.0);
  if (hasHist) {
    // accum 纹理是 GL_LINEAR：uvPrev 落在非整数像素上时做双线性重采样，
    // 相机缓慢移动时历史也平滑跟过去；alpha 权重一起被插值。
    prev = textureLod(uAccum, uvPrev, 0.0);
    if (!(prev.a > 1e-4)) { hasHist = false; prev = vec4(0.0); }   // 未初始化/非法历史
  }

  // 优化：历史颜色钳制。云演化、镜面高光、边缘遮挡变化会让上一帧历史与当前亮度差几个数量级，
  // 直接按固定权重混入就会形成长拖影。运动时把历史亮度限制在当前帧的一定范围内，超出即重开历史。
  if (hasHist && moving) {
    vec3 prevCol = prev.rgb / max(prev.a, 1e-4);
    float lCur = dot(radiance, vec3(0.2126, 0.7152, 0.0722));
    float lPrev = dot(prevCol, vec3(0.2126, 0.7152, 0.0722));
    if (lPrev > lCur * 3.0 + 0.06 || lCur > lPrev * 3.0 + 0.06) {
      hasHist = false; prev = vec4(0.0);
    } else {
      // 软限幅：保留颜色色相，只拦住远高于当前的残余亮斑
      vec3 cap = max(radiance, vec3(0.02)) * 2.2 + 0.02;
      prevCol = min(prevCol, cap);
      prev.rgb = prevCol * prev.a;
    }
  }

  // 没有可用历史（第一帧 / 新露出的区域）时 prev 为 0：本帧单独成一份，权重 1，
  // 显示端除以 1 就是本帧本身，既不发黑也不拖影。
  outColor = vec4(prev.rgb * decay + radiance, prev.a * decay + 1.0);
}