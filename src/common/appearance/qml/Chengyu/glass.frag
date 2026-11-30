// SPDX-License-Identifier: GPL-2.0-or-later
#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 tint;
    vec2 surfaceSize;
};
layout(binding = 1) uniform sampler2D source;

float weight(int tap)
{
    if (tap == 2) {
        return 6.0;
    }
    return (tap == 1 || tap == 3) ? 4.0 : 1.0;
}

void main()
{
    const float radius = 10.0;
    vec2 position = qt_TexCoord0 * surfaceSize;
    vec2 cornerDistance = max(abs(position - surfaceSize * 0.5) - (surfaceSize * 0.5 - radius), 0.0);
    if (length(cornerDistance) > radius) {
        discard;
    }

    vec2 offset = 3.0 / max(surfaceSize, vec2(1.0));
    vec4 sum = vec4(0.0);
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y < 5; ++y) {
            sum += texture(source, qt_TexCoord0 + vec2(x - 2, y - 2) * offset) * weight(x) * weight(y);
        }
    }
    vec4 blurred = sum / 256.0;
    fragColor = (tint + blurred * (1.0 - tint.a)) * qt_Opacity;
}
