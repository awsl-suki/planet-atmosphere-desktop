// H1：显示端上采样（Catmull-Rom 双三次 + 轻度锐化），替代 glBlitFramebuffer 的简单双线性
// 用于窗口输出分辨率 > 内部渲染分辨率的场景（例如 2K 输出 + 0.5/0.67 内部渲染比例）
layout(location = 0) out vec4 outColor;

uniform sampler2D uSrc;
uniform vec2 uSrcSize;
uniform vec2 uDstSize;
uniform float uSharpen;

vec4 cubicWeights(float x) {
    // Catmull-Rom (a = -0.5)
    float x2 = x * x;
    float x3 = x2 * x;
    float w0 = -0.5 * x + x2 - 0.5 * x3;
    float w1 = 1.0 - 2.5 * x2 + 1.5 * x3;
    float w2 = 0.5 * x + 2.0 * x2 - 1.5 * x3;
    float w3 = -0.5 * x2 + 0.5 * x3;
    return vec4(w0, w1, w2, w3);
}

vec3 sampleBicubic(vec2 uv) {
    vec2 texel = 1.0 / uSrcSize;
    vec2 pos = uv * uSrcSize - 0.5;
    vec2 ip = floor(pos);
    vec2 f = pos - ip;
    vec4 wx = cubicWeights(f.x);
    vec4 wy = cubicWeights(f.y);
    vec3 col = vec3(0.0);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            vec2 tp = (ip + vec2(float(x - 1), float(y - 1)) + 0.5) * texel;
            tp = clamp(tp, vec2(0.0), vec2(1.0));
            col += texture(uSrc, tp).rgb * wx[x] * wy[y];
        }
    }
    return max(col, vec3(0.0));
}

void main() {
    vec2 uv = gl_FragCoord.xy / uDstSize;
    vec3 c = sampleBicubic(uv);
    if (uSharpen > 0.001) {
        vec2 t = 1.0 / uDstSize;
        vec3 n = sampleBicubic(uv + vec2(0.0,  t.y));
        vec3 s = sampleBicubic(uv + vec2(0.0, -t.y));
        vec3 e = sampleBicubic(uv + vec2( t.x, 0.0));
        vec3 w = sampleBicubic(uv + vec2(-t.x, 0.0));
        vec3 blur = (n + s + e + w) * 0.25;
        // 修复：锐化结果夹到四邻域 [min,max] 内（CAS 思路），彻底去掉过冲亮环/暗环；
        // 之前 c+(c-blur)*k 无约束，太阳和亮云周围出现一圈圈 halo，地表细纹出现摩尔纹
        vec3 mn = min(min(n, s), min(e, w));
        vec3 mx = max(max(n, s), max(e, w));
        vec3 c2 = c + (c - blur) * uSharpen;
        c = clamp(c2, mn, mx);
    }
    outColor = vec4(clamp(c, vec3(0.0), vec3(1.0)), 1.0);
}