// SPDX-License-Identifier: GPL-2.0-or-later
#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 tint;
    vec2 pixelStep;
    vec2 surfaceSize;
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    const float radius = 10.0;
    vec2 position = qt_TexCoord0 * surfaceSize;
    vec2 cornerDistance = max(abs(position - surfaceSize * 0.5) - (surfaceSize * 0.5 - radius), 0.0);
    if (length(cornerDistance) > radius) {
        discard;
    }

    vec2 offset = pixelStep * 1.5;
    vec4 sum = vec4(0.0);
    float totalWeight = 0.0;
    for (int x = -4; x <= 4; ++x) {
        for (int y = -4; y <= 4; ++y) {
            float weight = exp(-float(x * x + y * y) / 8.0);
            sum += texture(source, qt_TexCoord0 + vec2(x, y) * offset) * weight;
            totalWeight += weight;
        }
    }
    vec4 blurred = sum / totalWeight;
    fragColor = (tint + blurred * (1.0 - tint.a)) * qt_Opacity;
}
