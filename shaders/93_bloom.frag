// G1 Bloom：降采样（13-tap）+ 亮部软阈值 + 逐级上采样（9-tap tent）叠加
// mode 0 = 第一级：13-tap 降采样并做亮部提取（软膝 knee）
// mode 1 = 后续降采样：13-tap，不重复阈值
// mode 2 = 上采样：9-tap tent 采样更小一级 + 当前级 down 相加
layout(location = 0) out vec4 fragColor;

uniform sampler2D uSrc;
uniform sampler2D uDown;
uniform vec2 uResolution;     // 当前 pass 目标尺寸
uniform vec2 uTexelSize;      // 1 / uSrc 尺寸
uniform int uMode;
uniform float uThreshold;
uniform float uKnee;
uniform float uScatter;

vec3 downsample13(vec2 uv, vec2 ts) {
  vec3 a = texture(uSrc, uv + ts * vec2(-2.0,  2.0)).rgb;
  vec3 b = texture(uSrc, uv + ts * vec2( 0.0,  2.0)).rgb;
  vec3 c = texture(uSrc, uv + ts * vec2( 2.0,  2.0)).rgb;
  vec3 d = texture(uSrc, uv + ts * vec2(-2.0,  0.0)).rgb;
  vec3 e = texture(uSrc, uv                    ).rgb;
  vec3 f = texture(uSrc, uv + ts * vec2( 2.0,  0.0)).rgb;
  vec3 g = texture(uSrc, uv + ts * vec2(-2.0, -2.0)).rgb;
  vec3 h = texture(uSrc, uv + ts * vec2( 0.0, -2.0)).rgb;
  vec3 i = texture(uSrc, uv + ts * vec2( 2.0, -2.0)).rgb;
  vec3 j = texture(uSrc, uv + ts * vec2(-1.0,  1.0)).rgb;
  vec3 k = texture(uSrc, uv + ts * vec2( 1.0,  1.0)).rgb;
  vec3 l = texture(uSrc, uv + ts * vec2(-1.0, -1.0)).rgb;
  vec3 m = texture(uSrc, uv + ts * vec2( 1.0, -1.0)).rgb;
  return e * 0.125
       + (a + c + g + i) * 0.03125
       + (b + d + f + h) * 0.0625
       + (j + k + l + m) * 0.125;
}

vec3 tent9(vec2 uv, vec2 ts) {
  vec3 c = texture(uSrc, uv).rgb * 4.0;
  c += texture(uSrc, uv + ts * vec2(-1.0,  0.0)).rgb * 2.0;
  c += texture(uSrc, uv + ts * vec2( 1.0,  0.0)).rgb * 2.0;
  c += texture(uSrc, uv + ts * vec2( 0.0, -1.0)).rgb * 2.0;
  c += texture(uSrc, uv + ts * vec2( 0.0,  1.0)).rgb * 2.0;
  c += texture(uSrc, uv + ts * vec2(-1.0,  1.0)).rgb;
  c += texture(uSrc, uv + ts * vec2( 1.0,  1.0)).rgb;
  c += texture(uSrc, uv + ts * vec2(-1.0, -1.0)).rgb;
  c += texture(uSrc, uv + ts * vec2( 1.0, -1.0)).rgb;
  return c / 16.0;
}

void main() {
  vec2 uv = gl_FragCoord.xy / uResolution;

  if (uMode == 0 || uMode == 1) {
    vec3 c = downsample13(uv, uTexelSize);
    float br = max(c.r, max(c.g, c.b));
    if (uMode == 0) {
      // 第一级：软膝亮部提取（减阈值），太阳盘/亮云顶保留高能。
      // 14：给太阳盘加能量上限——日面辐亮度远高于白点，若全额进 Bloom，6 级降采样+上采样
      // 会把太阳洗成半径几百像素的白晕（地面视角太阳≈一个饱和大光斑）。把超过 1.2 的
      // 部分按 1/8 折算：日晕还在（大气散射另有贡献），但不再无节制扩张。
      float knee = max(uKnee, 1e-4);
      float soft = clamp(br - uThreshold + knee, 0.0, 2.0 * knee);
      soft = soft * soft / (4.0 * knee);
      float hi = max(br - uThreshold, 0.0);
      hi = min(hi, 1.2) + max(hi - 1.2, 0.0) * 0.125;
      float contrib = max(soft, hi) / max(br, 1e-4);
      c *= contrib;
    } else {
      // 后续降采样：只做平滑门控、不再减阈值。大块亮区残差够高可一路留到低频，
      // 针尖星点每降一级能量被平均掉，很快掉到门控以下，不会在太空里晕出一圈大光环。
      float gate = smoothstep(0.02, 0.12, br);
      c *= gate;
    }
    fragColor = vec4(max(c, vec3(0.0)), 1.0);
    return;
  }

  // 上采样：更小一级做 tent 平滑，再叠加到当前级的降采样结果上
  vec3 up = tent9(uv, uTexelSize);
  vec3 down = texture(uDown, uv).rgb;
  fragColor = vec4(down + up * uScatter, 1.0);
}