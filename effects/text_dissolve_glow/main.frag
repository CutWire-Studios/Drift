#version 330 core
in vec2 v_texCoord; out vec4 fragColor;
uniform sampler2D u_currentTexture; uniform vec2 u_resolution;
uniform float progress; uniform float noiseScale; uniform float edgeWidth; uniform vec3 glowColor;
uniform float glowIntensity; uniform float stagger;
float h21(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h21(i), h21(i + vec2(1, 0)), f.x), mix(h21(i + vec2(0, 1)), h21(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) { v += a * vnoise(p); p = p * 2.03 + 17.1; a *= 0.5; }
    return v / 0.9375;
}
void main() {
    vec2 uv = v_texCoord;
    vec4 c = texture(u_currentTexture, uv);
    float order = driftGlyphOrder(uv);
    float t = clamp(progress * (1.0 + stagger) - stagger * order, 0.0, 1.0);
    float n = fbm(uv * vec2(u_resolution.x / u_resolution.y, 1.0) * noiseScale);
    n = clamp((n - 0.2) / 0.6, 0.0, 1.0);
    float w = max(edgeWidth, 0.01);
    float e = n - (t * (1.0 + w) - w);
    float alive = smoothstep(0.0, 0.02, e);
    float edge = (1.0 - smoothstep(0.0, w, e)) * alive;
    vec3 rgb = mix(c.rgb, glowColor * glowIntensity, clamp(edge * min(glowIntensity, 1.0), 0.0, 1.0));
    fragColor = vec4(clamp(rgb + glowColor * edge * max(glowIntensity - 1.0, 0.0) * 0.5, 0.0, 1.0), c.a * alive);
}
