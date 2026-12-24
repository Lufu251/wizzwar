#version 460
layout(set = 1, binding = 0) uniform sampler2D ao;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
void main() { // a 4 x 4 box removes the 4 x 4 noise pattern
    vec2 t = 1.0 / vec2(textureSize(ao, 0));
    float s = 0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) s += texture(ao, inUv + (vec2(x, y) - 1.5) * t).r;
    outColor = vec4(s / 16);
}
