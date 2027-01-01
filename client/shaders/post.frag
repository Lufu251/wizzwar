#version 460
layout(set = 1, binding = 0) uniform sampler2D hdr;
layout(set = 2, binding = 0) uniform sampler2D bloom;
layout(push_constant) uniform Push {
    vec4 a;    // exposure, bloom, saturation, fade
    vec4 lift; // colour of the shadows, contrast
    vec4 gain; // colour of the highlights, vignette
    vec4 b;    // brightness (a gamma, so black stays black), aspect ratio
    vec4 warp[4]; // distortion around arcane magic: centre, radius (in screen heights), strength
} push;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;
vec3 curve(vec3 x) { return x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14); } // filmic (fit by K. Narkowicz)
void main() {
    vec2 uv = inUv;
    for (int i = 0; i < 4; ++i) {
        if (push.warp[i].z <= 0) break;
        vec2 d = (inUv - push.warp[i].xy) * vec2(push.b.y, 1);
        float r = length(d) / push.warp[i].z;
        if (r < 1) uv -= d / vec2(push.b.y, 1) * push.warp[i].w * sin(r * 6.2831853) * (1 - r); // a lens-like ripple
    }
    vec3 halo = texture(bloom, uv).rgb * push.a.y;
    halo /= 1 + max(halo.r, max(halo.g, halo.b)) * 1.6; // one spell glows as before, ten do not hide the fight
    vec3 c = (texture(hdr, uv).rgb + halo) * push.a.x;
    // A third per channel (hot cores turn white), the rest by brightness (keeps the element's hue)
    float m = max(c.r, max(c.g, c.b));
    vec3 hue = c / max(m, 1e-4) * curve(vec3(m)).r;
    c = mix(curve(c), hue, 0.66);
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(vec3(l), c, push.a.z);
    c = max(c + push.lift.rgb * (1 - l) * (1 - l), 0) * mix(vec3(1), push.gain.rgb, l);
    c = mix(c, c * c * (3 - 2 * c), push.lift.w);
    vec2 v = inUv - 0.5;
    c *= 1 - dot(v, v) * push.gain.w;
    c = pow(max(c, 0), vec3(push.b.x)) * push.a.w;
    c = mix(c * 12.92, 1.055 * pow(c, vec3(1 / 2.4)) - 0.055, step(0.0031308, c));
    c += (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255; // hides banding in the dark
    outColor = vec4(c, 1);
}
