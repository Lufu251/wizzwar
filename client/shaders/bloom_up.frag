#version 460
layout(set = 1, binding = 0) uniform sampler2D src;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
void main() {
    vec2 t = 1.0 / vec2(textureSize(src, 0));
    vec3 c = vec3(0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) c += texture(src, inUv + t * vec2(x, y)).rgb * float((2 - abs(x)) * (2 - abs(y)));
    outColor = vec4(c / 16, 1);
}
