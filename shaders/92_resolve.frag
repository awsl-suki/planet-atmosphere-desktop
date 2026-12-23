// G1 前置：把 TAA 累积缓冲解析成线性 HDR 场景图（曝光在进入 Bloom/tonemap 前统一乘好）
layout(location = 0) out vec4 fragColor;

uniform vec2 uResolution;
uniform sampler2D uAccum;
uniform float uExposure;

void main() {
  ivec2 p = ivec2(gl_FragCoord.xy);
  vec4 accum = texelFetch(uAccum, p, 0);
  float w = max(accum.a, 1e-4);
  vec3 hdr = max(accum.rgb / w, vec3(0.0)) * uExposure;
  fragColor = vec4(hdr, 1.0);
}