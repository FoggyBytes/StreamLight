#version 440
// 9.0.0 (02/12/2026, Marcello: «velo adattivo»): every wallpaper the app stands its words on —
// Home's tile, the host page — goes through this. The picture's own average brightness, read from
// the layer's smallest mip level, decides how far it is dimmed: a dark picture is left as it is, a
// light one (a white wallpaper) comes down until the light words on it read.
// Compiled with qsb (Qt Shader Tools) into picture.frag.qsb, which is what the app loads.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float target;       // the average (linear) a picture is brought down to, when above it
};

layout(binding = 1) uniform sampler2D source;

vec3 toLinear(vec3 c)
{
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

vec3 toSrgb(vec3 l)
{
    return mix(l * 12.92, 1.055 * pow(l, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, l));
}

float luma(vec3 lin) { return dot(lin, vec3(0.2126, 0.7152, 0.0722)); }

void main()
{
    vec4 c = texture(source, qt_TexCoord0);
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);

    // The whole picture's average, from the last mip level (the layer has mipmaps).
    vec4 m = textureLod(source, vec2(0.5), 16.0);
    float avg = luma(toLinear(m.a > 0.0 ? m.rgb / m.a : vec3(0.0)));

    // Nothing below the target, then down towards it — never below a third.
    float dim = clamp(pow(target / max(avg, 1e-4), 0.85), 0.33, 1.0);
    vec3 lin = toLinear(rgb) * dim;

    fragColor = vec4(toSrgb(lin) * c.a, c.a) * qt_Opacity;
}
