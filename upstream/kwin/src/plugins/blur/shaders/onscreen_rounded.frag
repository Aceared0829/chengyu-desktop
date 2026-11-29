#version 140

#include "sdf.glsl"

uniform sampler2D texUnit;
uniform mat4 colorMatrix;
uniform float offset;
uniform vec2 halfpixel;
uniform vec4 box;
uniform vec4 cornerRadius;
uniform float lensWidth;
uniform float opacity;

in vec2 uv;
in vec2 vertex;

out vec4 fragColor;

void main(void)
{
    float distance = sdfRoundedBox(vertex, box.xy, box.zw, cornerRadius);
    float antialiasWidth = max(fwidth(distance), 0.001);
    float coverage = 1.0 - clamp(0.5 + distance / antialiasWidth, 0.0, 1.0);
    float edge = smoothstep(-lensWidth, 0.0, distance);
    vec2 screenGradient = vec2(dFdx(distance), dFdy(distance));
    vec2 normal = screenGradient / max(length(screenGradient), 0.001);
    vec2 inward = normal.x * dFdx(uv) + normal.y * dFdy(uv);
    vec2 samplePoint = clamp(uv - inward * edge * (0.25 * lensWidth), halfpixel, vec2(1.0) - halfpixel);

    vec4 sum = texture(texUnit, samplePoint + vec2(-halfpixel.x * 2.0, 0.0) * offset);
    sum += texture(texUnit, samplePoint + vec2(-halfpixel.x, halfpixel.y) * offset) * 2.0;
    sum += texture(texUnit, samplePoint + vec2(0.0, halfpixel.y * 2.0) * offset);
    sum += texture(texUnit, samplePoint + vec2(halfpixel.x, halfpixel.y) * offset) * 2.0;
    sum += texture(texUnit, samplePoint + vec2(halfpixel.x * 2.0, 0.0) * offset);
    sum += texture(texUnit, samplePoint + vec2(halfpixel.x, -halfpixel.y) * offset) * 2.0;
    sum += texture(texUnit, samplePoint + vec2(0.0, -halfpixel.y * 2.0) * offset);
    sum += texture(texUnit, samplePoint + vec2(-halfpixel.x, -halfpixel.y) * offset) * 2.0;

    vec4 glass = (sum / 12.0) * colorMatrix;
    float light = max(dot(normal, vec2(-0.6, 0.8)), 0.0);
    glass.rgb = mix(glass.rgb, vec3(glass.a), edge * edge * light * 0.10);
    fragColor = glass * (opacity * coverage);
}
