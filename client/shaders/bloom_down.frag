#version 460
layout(set = 1, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { float threshold; } push;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
void main() {
    vec2 t = 1.0 / vec2(textureSize(src, 0));
    vec3 c = texture(src, inUv).rgb * 4;
    c += texture(src, inUv + t * vec2(-1, -1)).rgb + texture(src, inUv + t * vec2(1, -1)).rgb;
    c += texture(src, inUv + t * vec2(-1, 1)).rgb + texture(src, inUv + t * vec2(1, 1)).rgb;
    c /= 8;
    if (any(isnan(c)) || any(isinf(c))) c = vec3(0); // one bad pixel must not spread over the screen
    if (push.threshold > 0) {
        float l = max(c.r, max(c.g, c.b));
        c *= clamp((l - push.threshold) / max(l, 1e-4), 0, 1);
        c *= min(1.0, 12.0 / max(l, 1e-4));
    }
    outColor = vec4(c, 1);
}
