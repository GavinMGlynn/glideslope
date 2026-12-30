#version 450

// The colour behind everything, seen along this pixel's direction, as
// gfx::background_seen works it out: `base`, plus `scattered` times Henyey
// and Greenstein's phase function at the angle from the sun, made to average
// 1 over every direction - the sun's light scattered by the haze between the
// eye and the sky - each channel at most 1.

layout(location = 0) in vec3 v_towards;

layout(location = 0) out vec4 colour;

layout(set = 3, binding = 0) uniform Background {
    vec4 base;
    vec4 scattered;
    vec4 sun; // towards it, in ECEF
};

const float asymmetry = 0.7; // gfx::haze_asymmetry

void main() {
    float mu = dot(normalize(v_towards), sun.xyz);
    float g = asymmetry;
    float p = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * mu, 1.5);
    colour = vec4(min(base.rgb + scattered.rgb * p, vec3(1.0)), 1.0);
}
