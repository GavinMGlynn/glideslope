#version 450

// The vertex colour times the texture - a mesh with no texture of its own is
// drawn with a white one - seen through the haze.
//
// The haze is Koschmieder's law: what is seen through air of extinction s over
// a distance d keeps exp(-s d) of its contrast with the haze's colour. Below
// the haze's top the extinction is one, above it another, and along the
// straight path from the eye the share of it below the top is the share of the
// heights between them below it. Clear air has no extinction, and a colour
// passes through unchanged.
//
// The haze is lit by the sun as gfx::haze_light says: of its light, sun.w is
// the sun's, scattered once by Henyey and Greenstein's phase function at the
// angle between the line of sight and the sun, made to average 1; the rest
// is the same from every side. sun.w is 0 with no sun.

layout(location = 0) in vec4 v_colour;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec3 v_from_eye;
layout(location = 3) in float v_height;

layout(location = 0) out vec4 colour;

layout(set = 2, binding = 0) uniform sampler2D image;

layout(set = 3, binding = 0) uniform Haze {
    vec4 haze_colour;
    // Extinction per metre below the top and above it, the top's height and
    // the eye's, above the station.
    vec4 haze;
    // Towards the sun along the station's axes; w, the share of the haze's
    // light that is the sun's.
    vec4 sun;
};

const float asymmetry = 0.7; // gfx::haze_asymmetry

void main() {
    vec4 c = v_colour * texture(image, v_uv);
    float lo = min(haze.w, v_height);
    float hi = max(haze.w, v_height);
    float below = hi > lo ? clamp((haze.z - lo) / (hi - lo), 0.0, 1.0)
                          : (lo < haze.z ? 1.0 : 0.0);
    float distance = length(v_from_eye);
    float seen = exp(-distance * mix(haze.y, haze.x, below));
    float mu = distance > 0.0 ? dot(v_from_eye / distance, sun.xyz) : 0.0;
    float g = asymmetry;
    float p = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * mu, 1.5);
    vec3 lit = min(haze_colour.rgb * ((1.0 - sun.w) + sun.w * p), vec3(1.0));
    colour = vec4(mix(lit, c.rgb, seen), c.a);
}
