#version 330 core
in vec2 v_texCoord; out vec4 fragColor;
uniform sampler2D u_currentTexture; uniform vec2 u_resolution; uniform float u_time;
uniform float amount; uniform float frequency; uniform float speed; uniform float turbulence;
uniform float glyphPhase;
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
    if (amount <= 1e-5) {
        fragColor = texture(u_currentTexture, uv);
        return;
    }
    float aspect = u_resolution.x / u_resolution.y;
    float t = u_time * speed;
    // The phase must vary smoothly: a per-glyph jump in the displacement field tears the text
    // into blocks at glyph edges and between the fallback columns.
    float letters = u_glyphCounts.w > 0.5 ? max(u_glyphCounts.x, 1.0) : 16.0;
    float phase = glyphPhase * uv.x * letters * 3.1415927;
    vec2 p = uv * vec2(aspect, 1.0) * frequency;
    vec2 wave = vec2(sin(p.y * 1.7 + t * 1.3 + phase), sin(p.x * 1.1 - t + phase * 0.7));
    vec2 nz = vec2(fbm(p * 0.8 + vec2(t * 0.4, 0.0)), fbm(p * 0.8 + vec2(5.2, -t * 0.4))) * 2.0 - 1.0;
    vec2 d = mix(wave, nz, turbulence) * amount * 0.25 * u_resolution.y;
    fragColor = texture(u_currentTexture, uv + d / u_resolution);
}
