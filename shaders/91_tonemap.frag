// 显示 pass（自包含，契约 §7.2）：不 include 00_common，不拼 90。
// 读线性 HDR 解析图 + Bloom 纹理 → 合成泛光 → ACES → gamma → 3D LUT 色彩分级
// → FXAA 轮廓抗锯齿 → 暗角 → 胶片颗粒 → 蓝噪声 dither（防 8-bit 色带）→ 屏幕。
//
// 阶段 C：累积缓冲存加权和 rgb=Σ(w·L)、alpha=Σw，解析 pass 负责除权重。
// 阶段 G：G1 Bloom 在 tonemap 前合成；G2 分级/暗角/颗粒/dither 在 tonemap 后做。
// 优化：新增屏幕空间 FXAA，改善星球轮廓/太阳边缘在动态窗口（TAA 历史被拒）时的锯齿与马赛克感。

layout(location = 0) out vec4 fragColor;

uniform vec2  uResolution;
uniform sampler2D uHdr;       // 线性 HDR 场景（RGBA16F，纹理单元 16）
uniform sampler2D uBloom;     // 上采样后的 Bloom（纹理单元 17）
uniform sampler3D uColorLUT;  // 32³ 色彩分级 LUT（纹理单元 18）
uniform sampler2D uBlueNoise; // 128×128 蓝噪声 LUT（纹理单元 11）
uniform float uBloomIntensity;
uniform float uVignette;
uniform float uGrain;
uniform float uGrade;
uniform float uPostOn;        // 调试通道时关掉后处理，保持调试画面干净
uniform int   uFrame;

// ACES 近似（Narkowicz 2015），输入线性 HDR，输出 0~1
vec3 aces(vec3 x) {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// 单像素最终色调前的颜色：HDR + Bloom → ACES → gamma → LUT 分级
vec3 tonemapGrade(vec2 uv) {
  vec3 hdr = texture(uHdr, uv).rgb;
  if (uPostOn > 0.5) hdr += texture(uBloom, uv).rgb * uBloomIntensity;
  vec3 col = aces(hdr);
  col = pow(col, vec3(1.0 / 2.2));
  if (uPostOn > 0.5) {
    vec3 graded = texture(uColorLUT, (clamp(col, 0.0, 1.0) * 31.0 + 0.5) / 32.0).rgb;
    col = mix(col, graded, uGrade);
  }
  return col;
}

void main() {
  vec2 uv = gl_FragCoord.xy / uResolution;
  vec3 col = tonemapGrade(uv);

  if (uPostOn > 0.5) {
    // ---- FXAA：基于 5 个亮度点的方向搜索 + 沿边缘方向混合 ----
    vec2 tx = 1.0 / uResolution;
    vec3 colNW = tonemapGrade(uv + vec2(-tx.x,  tx.y));
    vec3 colNE = tonemapGrade(uv + vec2( tx.x,  tx.y));
    vec3 colSW = tonemapGrade(uv + vec2(-tx.x, -tx.y));
    vec3 colSE = tonemapGrade(uv + vec2( tx.x, -tx.y));
    float lM  = luma(col);
    float lNW = luma(colNW), lNE = luma(colNE), lSW = luma(colSW), lSE = luma(colSE);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    // 只在有可见边缘对比时处理，平坦区域原样输出，避免糊化地表细节
    if (lMax - lMin > max(0.035, lMax * 0.14)) {
      vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), ((lNW + lSW) - (lNE + lSE)));
      float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
      float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
      dir = clamp(dir * rcp, -8.0, 8.0) * tx;
      vec3 colA = 0.5 * (tonemapGrade(uv + dir * (1.0 / 3.0 - 0.5)) +
                         tonemapGrade(uv + dir * (2.0 / 3.0 - 0.5)));
      vec3 colB = colA * 0.5 + 0.25 * (tonemapGrade(uv - dir * 0.5) +
                                       tonemapGrade(uv + dir * 0.5));
      float lB = luma(colB);
      col = (lB < lMin || lB > lMax) ? colA : colB;
    }

    // 轻微暗角：离屏幕中心越远越压暗，给画面收边
    vec2 q = uv * 2.0 - 1.0;
    q.y *= 0.85;
    float vig = smoothstep(0.35, 1.35, length(q));
    col *= 1.0 - uVignette * vig * vig;

    // 胶片颗粒：逐帧变化的细颗粒，主要落在画面中间调；纯黑太空不加颗粒，避免黑底闪噪
    float lum = luma(col);
    float grainEnv = smoothstep(0.015, 0.20, lum);
    float grain = hash12(gl_FragCoord.xy + vec2(float(uFrame) * 17.0, float(uFrame) * 29.0));
    float gw = uGrain * grainEnv * (0.55 + 0.45 * (1.0 - smoothstep(0.20, 0.85, lum)));
    col += (grain - 0.5) * gw;

    // 蓝噪声抖动：在 8-bit 量化前打散渐变，消除天空/大气大面积渐变色带
    vec3 bn = texture(uBlueNoise, gl_FragCoord.xy / 128.0).rgb;
    col += (bn - 0.5) * (2.5 / 255.0);   // 14：抖动幅度 1→2.5 LSB，压掉天空/海面大渐变上的量化条带
  }

  fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}