#version 330 core
in vec2 v_texCoord; out vec4 fragColor;
uniform sampler2D u_currentTexture; uniform vec2 u_resolution; uniform float u_time;
uniform float progress; uniform float softness; uniform float stagger; uniform float scale;
uniform float flow; uniform float rise; uniform float speed;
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
    float aspect = u_resolution.x / u_resolution.y;
    float order = driftGlyphOrder(uv);
    float t = clamp(progress * (1.0 + stagger) - stagger * order, 0.0, 1.0);
    vec2 p = uv * vec2(aspect, 1.0) * scale;
    vec2 drift = vec2(0.0, -u_time * speed * 0.35);
    vec2 warp = vec2(fbm(p * 0.6 + drift + 3.7), fbm(p * 0.6 + drift - 8.1)) - 0.5;
    p += warp * flow * 4.0;
    float n = 0.65 * fbm(p + drift) + 0.35 * fbm(p * 0.45 + drift * 0.5 + 11.0);
    n = clamp((n - 0.2) / 0.6, 0.0, 1.0);
    float s = max(softness, 0.02);
    float level = t * (1.0 + 2.0 * s) - s;
    float m = smoothstep(n - s, n + s, level);
    float lift = (1.0 - m) * rise * 0.04 * u_resolution.y;
    vec4 c = texture(u_currentTexture, clamp(uv + vec2(0.0, lift / u_resolution.y), 0.0, 1.0));
    fragColor = vec4(c.rgb, c.a * m);
}
