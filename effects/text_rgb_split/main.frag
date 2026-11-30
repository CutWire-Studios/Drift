#version 330 core
in vec2 v_texCoord; out vec4 fragColor;
uniform sampler2D u_currentTexture; uniform vec2 u_resolution; uniform float u_time;
uniform float amount; uniform float angle; uniform float glitch; uniform float rate;
uniform float jitter; uniform float blocks; uniform float seed;
float h11(float x) { return fract(sin(x * 127.1 + seed * 311.7) * 43758.5453); }
void main() {
    vec2 uv = v_texCoord;
    float step_ = floor(u_time * rate);
    float row = floor(uv.y * blocks);
    float active_ = step(1.0 - glitch * 0.6, h11(step_ * 7.0 + row * 1.3));
    float shift = (h11(step_ * 3.0 + row * 5.7) * 2.0 - 1.0) * active_ * glitch * 0.08;
    float glyph = driftGlyphSeed(uv);
    float spread = amount * (1.0 + jitter * (h11(glyph * 9.1 + step_) * 2.0 - 1.0));
    float a = radians(angle + jitter * (h11(glyph * 4.3 + step_ * 1.7) - 0.5) * 90.0);
    vec2 d = vec2(cos(a), sin(a)) * spread / u_resolution;
    vec2 base = uv + vec2(shift, 0.0);
    vec4 r = texture(u_currentTexture, base + d);
    vec4 g = texture(u_currentTexture, base);
    vec4 b = texture(u_currentTexture, base - d);
    float alpha = max(r.a, max(g.a, b.a));
    vec3 rgb = vec3(r.r * r.a, g.g * g.a, b.b * b.a);
    fragColor = vec4(alpha > 1e-4 ? rgb / alpha : vec3(0.0), alpha);
}
