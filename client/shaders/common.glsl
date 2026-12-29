#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 0) uniform Scene {
    mat4 viewProj;
    mat4 lightViewProj;
    mat4 invViewProj;
    vec4 camPos;
    vec4 camRight;
    vec4 camUp;      // w: distance from which the scenery fades into the sky
    vec4 sunDir;     // direction the light travels. w: x of where one sees from in the mist
    vec4 sunColor;   // w: z of it
    vec4 ambient;
    vec4 skyTop;     // w: how far one sees in the mist, 0 = there is none
    vec4 skyBottom;
    vec4 params;     // time, near, far, outline strength
    vec4 viewport;   // width, height, 1/width, 1/height
    vec4 safeZone;   // radius (0 = none), number of peeks, centre
    vec4 fog;        // colour, density
    vec4 fog2;       // height falloff, spell colour pick-up, drift speed, noise scale
    vec4 grid;       // light tiles x, y, light count, spell shadow far plane factor
    vec4 character;  // extra ambient for wizards rgb, rim strength
    vec4 peek[8];    // hidden wizards: position, radius of the hole in whatever covers them
    vec4 ground;     // half size of the painted ground, 1 = lava in the holes, number of movers
    vec4 movers[12]; // plants bend away from these: position, radius
    vec4 ripples[6]; // on water: x, z, age, strength
    vec4 bodies[16]; // where wizards are on the screen: middle, half size, in pixels. Size 0 = no more
} scene;

struct Instance {
    mat4 model;
    vec4 tint;  // rgb + strength
    vec4 glow;  // rgb added on top
    uvec4 misc; // texture, first joint (~0 = rigid), flags, parameter (float bits)
};
layout(std430, set = 0, binding = 1) readonly buffer Instances { Instance instances[]; };
layout(std430, set = 0, binding = 2) readonly buffer Joints { mat4 joints[]; };
layout(set = 0, binding = 3) uniform sampler2D textures[64];
layout(set = 0, binding = 4) uniform sampler2DShadow shadowMap;

struct Particle {
    vec3 pos;
    float size;
    vec4 color;    // premultiplied by nothing; a = opacity
    float rotation;
    uint shape;
    float additive; // 1 = pure glow, 0 = normal blending
    float stretch;  // > 1 makes it taller
    float seed;     // varies the noise of clouds
    float erode;    // 0 = whole cloud, 1 = gone
    float lit;      // 1 = takes its brightness from the lights around it
    float soft;     // fade distance where it touches the scene
};
layout(std430, set = 0, binding = 5) readonly buffer Particles { Particle particles[]; };

struct Light {
    vec4 posRadius;
    vec4 color; // a = shadow slot, -1 = none
};
layout(std430, set = 0, binding = 6) readonly buffer Lights { Light lights[]; };
layout(std430, set = 0, binding = 7) readonly buffer LightTiles { uvec2 lightTiles[]; }; // one bit per light
layout(set = 0, binding = 8) uniform sampler2DShadow spellShadows; // 4 x 4 tiles: one row per light, one column per direction

// Clouds, flames and glow get thin in front of a wizard, so that one can always see who is in there
float overBody(vec4 body, vec2 pixel) {
    vec2 d = (pixel - body.xy) / max(body.zw, vec2(1));
    return 1 - 0.68 * smoothstep(1.35, 0.55, length(d));
}

float falloff(float d, float radius) {
    float w = d / radius;
    w = max(0.0, 1 - w * w * w * w);
    return w * w / (d * d + 0.7);
}
float hash12(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float noise2(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3 - 2 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), f.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), f.x), f.y);
}
float noise3(vec3 p) {
    float a = floor(p.y), f = p.y - a;
    return mix(noise2(p.xz + a * 17.3), noise2(p.xz + (a + 1) * 17.3), f * f * (3 - 2 * f));
}

const uint FLAG_RECOLOR = 1u;  // replace the purple cloth of a wizard with the tint
const uint FLAG_GROUND = 2u;   // tint = colour A, glow = colour B, uv.x mixes
const uint FLAG_FROZEN = 4u;
const uint FLAG_UNLIT = 8u;
const uint FLAG_CHARACTER = 16u; // readable in the dark: extra ambient and a rim
const uint FLAG_DISSOLVE = 32u;  // parameter = how much is gone, glow = colour of the edge
const uint FLAG_WET = 128u;      // darker and shiny
const uint FLAG_FROST = 256u;    // rime on everything that faces up
const uint FLAG_WATER = 1024u;   // shallow water, tint = its colour
const uint FLAG_PROP = 512u;     // part of the map: opens up in front of hidden wizards
const uint FLAG_FISSURE = 64u;   // glowing cracks, parameter = heat
const uint FLAG_PAINTED = 2048u; // the normals of the mesh are its colours
const uint FLAG_FOLIAGE = 4096u; // plants: uv.x = how far they bend, uv.y = phase. Lit like the ground they stand on
const uint FLAG_ABYSS = 8192u;   // bottom of a chasm: parameter 0 = mist, 1 = lava
const uint FLAG_STONE = 1u << 14, FLAG_METAL = 1u << 15, FLAG_ICE = 1u << 16, FLAG_CLOTH = 1u << 17; // what it is made of, nothing = dull
const uint FLAG_BELOW = 1u << 18; // in a hole of the ground
const uint MATERIALS = FLAG_STONE | FLAG_METAL | FLAG_ICE | FLAG_CLOTH;
const int FIELD_TEXTURE = 62;    // red: how much the ground shines. Green: distance to the edge of the water, 0.5 = edge, more = land, 8 units from 0 to 1. Blue: 1 = lava in the nearest hole
const int GROUND_TEXTURE = 63;   // alpha 0.5 = edge of a hole, 8 units from 0 to 1
