#version 300 es
precision mediump float;

in vec2 v_texcoord;
uniform sampler2D tex;

out vec4 fragColor;

void main() {
    vec4 pixColor = texture(tex, v_texcoord);
    // cm = "edid" can hand us out-of-range values; unclamped, saturation > 1 flips the sign below and washes colours to pink
    vec3 color = clamp(pixColor.rgb, 0.0, 1.0);

    // --- CHANGE THIS NUMBER TO INCREASE/DECREASE INTENSITY ---
    float VIBRANCE = 0.3; 
    // ---------------------------------------------------------

    float max_color = max(color.r, max(color.g, color.b));
    float min_color = min(color.r, min(color.g, color.b));
    float color_saturation = max_color - min_color;

    color = mix(color, vec3(max_color), (1.0 - (sign(VIBRANCE) * color_saturation)) * -VIBRANCE);

    fragColor = vec4(color, pixColor.a);
}
