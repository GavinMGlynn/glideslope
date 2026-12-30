#version 450

// The background: one triangle that covers the frame, behind everything, and
// for each corner the direction from the eye through it, in ECEF. The
// projection is gfx::projection's: a point at (x, y) in normalised device
// coordinates is along forward + x right + y up, right and up already scaled
// by the field of view. Directions are linear across the frame, so the
// rasteriser's interpolation gives each pixel its own.

layout(location = 0) out vec3 v_towards;

layout(set = 1, binding = 0) uniform Frame {
    vec4 forward;
    vec4 right;
    vec4 up;
};

void main() {
    // Corners (-1, -1), (3, -1) and (-1, 3): the frame and more.
    vec2 ndc = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0);
    v_towards = forward.xyz + ndc.x * right.xyz + ndc.y * up.xyz;
    // Depth 0, infinitely far in reversed depth; nothing tests it.
    gl_Position = vec4(ndc, 0.0, 1.0);
}
