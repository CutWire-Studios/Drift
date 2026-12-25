#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;

uniform sampler2D u_currentTexture;
uniform float u_progress;
uniform float u_direction;
uniform float stagger;
uniform float rise;

// Where the glyph under `uv` is displaced to, and how much of it shows. In and Out run the glyphs
// one after another in reading order (an Out starts with the first), a Loop sends a wave along them.
vec2 displacement(vec2 uv, out float visible)
{
    float order = driftGlyphOrder(uv);
    if (u_direction > 1.5) {
        visible = 1.0;
        return vec2(0.0, sin(6.28318530718 * (u_progress - order * stagger)) * rise * 0.5);
    }
    float settled = mix(u_progress, 1.0 - u_progress, u_direction);
    float turn = mix(order, 1.0 - order, u_direction);
    float t = clamp((settled - turn * stagger) / max(1.0 - stagger, 0.0001), 0.0, 1.0);
    t = 1.0 - pow(1.0 - t, 3.0);
    visible = t;
    return vec2(0.0, (1.0 - t) * rise);
}

void main()
{
    // The glyph a pixel belongs to is read where it rests, so find that spot with two refinements.
    float visible;
    vec2 src = v_texCoord + displacement(v_texCoord, visible);
    src = v_texCoord + displacement(src, visible);
    if (any(lessThan(src, vec2(0.0))) || any(greaterThan(src, vec2(1.0)))) {
        fragColor = vec4(0.0);
        return;
    }
    vec4 color = texture(u_currentTexture, src);
    fragColor = vec4(color.rgb, color.a * visible);
}
