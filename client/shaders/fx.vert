#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in float inPattern;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;
layout(location = 0) out vec2 outUv;
layout(location = 1) out vec4 outColor;
layout(location = 2) flat out int outPattern;
void main() {
    outUv = inUv;
    outColor = inColor;
    outPattern = int(inPattern + 0.5);
    gl_Position = scene.viewProj * vec4(inPos, 1);
}
