#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) out vec2 outUv;
layout(location = 1) flat out uint outIndex;
layout(location = 2) flat out vec3 outLight;
void main() {
    uint i = gl_VertexIndex / 6;
    vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 c = corners[gl_VertexIndex % 6];
    Particle p = particles[i];
    float s = sin(p.rotation), k = cos(p.rotation);
    vec2 o = c * vec2(1, p.stretch);
    o = vec2(o.x * k - o.y * s, o.x * s + o.y * k) * p.size;
    outUv = c;
    outIndex = i;
    outLight = vec3(1);
    if (p.lit > 0) {
        outLight = scene.ambient.rgb + scene.sunColor.rgb * 0.22;
        for (int k = 0; k < int(scene.grid.z); ++k) {
            float d = distance(lights[k].posRadius.xyz, p.pos);
            if (d < lights[k].posRadius.w) outLight += lights[k].color.rgb * falloff(d, lights[k].posRadius.w) * 0.8;
        }
    }
    float peak = max(outLight.r, max(outLight.g, outLight.b)); // right next to a light it would burn out
    if (p.lit > 0 && peak > 0.9) outLight *= (0.9 + 0.9 * (1 - exp(-(peak - 0.9) * 0.5))) / peak;
    gl_Position = scene.viewProj * vec4(p.pos + scene.camRight.xyz * o.x + scene.camUp.xyz * o.y, 1);
}
