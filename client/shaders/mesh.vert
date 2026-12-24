#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in uvec4 inJoints;
layout(location = 4) in vec4 inWeights;
layout(location = 0) out vec3 outWorld;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outNormal;
layout(location = 3) flat out uint outInstance;
layout(location = 4) out vec3 outLocal;
#ifdef POINT
layout(push_constant) uniform Push { mat4 faceViewProj; } push;
#endif

void main() {
    Instance inst = instances[gl_InstanceIndex];
    mat4 m = inst.model;
    if (inst.misc.y != ~0u) {
        uint j = inst.misc.y;
        m = m * (joints[j + inJoints.x] * inWeights.x + joints[j + inJoints.y] * inWeights.y +
                 joints[j + inJoints.z] * inWeights.z + joints[j + inJoints.w] * inWeights.w);
    }
    vec4 w = m * vec4(inPos, 1);
    if ((inst.misc.z & FLAG_FOLIAGE) != 0) { // wind in slow gusts, and wizards push the plants aside
        float t = scene.params.x, bend = inUv.x;
        vec2 root = w.xz;
        float gust = noise2(root * 0.16 - vec2(t * 0.75, t * 0.3));
        w.xz += vec2(1, 0.35) * bend * (0.45 * gust * gust + 0.10 * sin(t * 2.1 + inUv.y * 6.28 + root.x * 0.7) * (0.4 + gust));
        for (int i = 0; i < int(scene.ground.w); ++i) {
            vec2 d = root - scene.movers[i].xz;
            float l = length(d), k = 1 - l / scene.movers[i].w;
            if (k <= 0) continue;
            w.xz += d / max(l, 0.05) * k * bend * 1.1;
            w.y -= k * bend * 0.55;
        }
    }
    outWorld = w.xyz;
    outUv = inUv;
    outNormal = (inst.misc.z & FLAG_PAINTED) != 0 ? inNormal : mat3(m) * inNormal;
    outInstance = gl_InstanceIndex;
    outLocal = inPos;
#if defined(POINT)
    gl_Position = push.faceViewProj * w;
#elif defined(SHADOW)
    gl_Position = scene.lightViewProj * w;
#else
    gl_Position = scene.viewProj * w;
#endif
}
