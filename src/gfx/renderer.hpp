#pragma once

// The renderer: one SDL_GPU device, over Vulkan, Direct3D 12 or Metal.
//
// It draws meshes placed on the Earth into an offscreen colour target with a
// float depth buffer, over the colour behind everything (Background), blits
// that to the window if there is one, and can read a frame back off the GPU.
// Positions are camera-relative and depth is reversed; see gfx/scene.hpp.

#include "gfx/scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct SDL_GPUBuffer;
struct SDL_GPUDevice;
struct SDL_GPUFence;
struct SDL_GPUGraphicsPipeline;
struct SDL_GPUSampler;
struct SDL_GPUTexture;
struct SDL_Window;

namespace glideslope::gfx {

struct Frame {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // top row first, four bytes a pixel
};

// The colour the sky is cleared to, before anything is drawn.
struct Colour {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};
inline constexpr Colour sky{0.45f, 0.65f, 0.90f, 1.0f};

// The air a frame is seen through. What is seen at a distance d through air of
// visibility V keeps exp(-ln 20 d / V) of its contrast with the haze's colour -
// Koschmieder's law, with visibility where 5% is left. Below `top_m` the
// visibility is `below_m`, above it `above_m`; heights are above `station`, an
// east-north-up frame, with the Earth's curvature. Clear air, the default, has
// no haze.
//
// **Lit by the sun** (`sun`, towards it in ECEF): the haze's colour is what it
// is seen as averaged over every direction, and about 52 degrees from the
// sun. Of its light, `haze_scattered` times `sunlit` is the sun's,
// scattered once by Henyey and Greenstein's phase function of asymmetry
// `haze_asymmetry`, so brighter towards the sun and dimmer away from it; the
// rest is the sky's and the ground's, the same from every side. `sunlit` is
// the share of the sun's light that reaches the haze: 1 in the open, none
// under overcast. With no sun the colour is the same from every side.
struct Haze {
    Colour colour{0.72f, 0.75f, 0.80f, 1.0f};
    double below_m = std::numeric_limits<double>::infinity();
    double above_m = std::numeric_limits<double>::infinity();
    double top_m = 0.0;
    Placement station;
    std::optional<world::Ecef> sun{};
    double sunlit = 1.0;
};

// Haze's asymmetry: 0.7, the value taken for aerosol at 550 nm where none is
// measured (Andrews et al. 2006, J. Geophys. Res. 111, D05S04: 0.65 in ambient
// air at the ARM Southern Great Plains site, more in humid air).
inline constexpr double haze_asymmetry = 0.7;
// The share of the haze's light that is the sun's, scattered once, in the
// open: a choice, not a measurement - a quarter, so at the skyline under a sun
// 45 degrees up the haze is about 1.4 times as bright towards it as away.
inline constexpr double haze_scattered = 0.25;

// How much of the haze's colour is seen along `towards`, a unit vector in
// ECEF: 1 with no sun, otherwise (1 - f) + f p, where f is haze_scattered
// times its sunlit and p the phase function at the angle from the sun, made
// to average 1 over every direction. The shader (shaders/mesh.frag) works the
// same out per pixel.
double haze_light(const Haze& haze, const world::Ecef& towards);

// The haze's colour seen along `towards`: its colour times haze_light, each
// channel at most 1.
Colour haze_seen(const Haze& haze, const world::Ecef& towards);

// **The colour behind everything**, where no draw is: the sky through the
// haze. Seen along a direction it is `base`, plus `scattered` times the haze's
// phase function at the angle from `sun` (as haze_light's: Henyey and
// Greenstein's, asymmetry haze_asymmetry, made to average 1 over every
// direction), each channel at most 1. With no sun, or nothing scattered, it is
// `base` from every side, and the frame is cleared to it; otherwise it is
// drawn per pixel (shaders/background.frag). gfx::Sky makes one from its haze
// (background_through, gfx/sky.hpp); the default is the clear sky.
struct Background {
    Colour base = sky;
    Colour scattered{0.0f, 0.0f, 0.0f, 0.0f};
    std::optional<world::Ecef> sun{};

    Background() = default;
    // One colour from every side; implicit, so a colour is a background.
    Background(const Colour& colour) : base(colour) {}
};

// What `background` is seen as along `towards`, a unit vector in ECEF; the
// shader works the same out per pixel.
Colour background_seen(const Background& background, const world::Ecef& towards);

using MeshId = std::size_t;
using TextureId = std::size_t;

// No texture: the mesh's vertex colours alone.
inline constexpr TextureId no_texture = static_cast<TextureId>(-1);

struct Draw {
    MeshId mesh = 0;
    Placement placement;
    TextureId texture = no_texture;
    // The mesh's texture coordinates to the texture's: scale u and v, then add.
    std::array<float, 4> uv_transform{1.0f, 1.0f, 0.0f, 0.0f};
    // Blended over what is behind it by its alpha, after everything opaque,
    // in the order given, and hiding nothing behind it.
    bool translucent = false;
    // Its alpha times this: a translucent draw faded, as a sky blending into
    // the next report's is (gfx::Sky::draw).
    float opacity = 1.0f;
    // **Lit as it is drawn**: the unit vector towards the sun, in ECEF. Each
    // vertex's colour is times how much light its normal catches
    // (gfx::light_on), the normal turned with the placement, so a mesh lit so
    // follows its placement's every turn without being made again - an
    // aeroplane banking, a control surface about its hinge. Nothing, the
    // default, draws the vertex colours as they are: terrain's, whose light
    // is in them.
    std::optional<world::Ecef> sun{};
};

class Renderer {
public:
    // Creates the GPU device. `driver` names SDL's GPU driver - "vulkan",
    // "direct3d12", "metal" - or is empty to let SDL choose. `window` may be null
    // to render headless. Throws std::runtime_error, with SDL's reason, if no
    // device can be made.
    Renderer(const std::string& driver, SDL_Window* window, int width, int height);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // The driver SDL chose.
    std::string driver() const;

    // Uploads a mesh to the GPU, to be drawn by the id returned.
    MeshId add_mesh(const Mesh& mesh);

    // Frees a mesh's GPU buffers. Its id may be given to a mesh added later, and
    // drawing it before then throws.
    void remove_mesh(MeshId id);

    // Uploads an image - `width` by `height` pixels, four bytes each, the top
    // row first - as a texture with mipmaps, sampled linearly and clamped at
    // its edges.
    TextureId add_texture(int width, int height, const std::uint8_t* rgba);

    // Frees a texture. Its id may be given to one added later, and drawing
    // with it before then throws.
    void remove_texture(TextureId id);

    // How many textures are on the GPU.
    std::size_t texture_count() const {
        return textures_.size() - free_textures_.size();
    }

    // How many meshes are on the GPU.
    std::size_t mesh_count() const {
        return meshes_.size() - free_meshes_.size();
    }

    // Draws one frame, from `camera`, into the offscreen target, and to the
    // window if there is one: over `background`, the opaque draws, then the
    // translucent ones, through `haze`. With no draws it is the background
    // alone, lit per pixel if it is lit at all. `overlay`, if given, is in
    // clip space and drawn over everything, with no depth test and no haze:
    // the HUD.
    void render(const Camera& camera, std::span<const Draw> draws,
                const Mesh* overlay = nullptr, const Haze& haze = {},
                const Background& background = {});

    // The last frame rendered, read back from the GPU.
    Frame capture();

    // How many frames have reached the window's swapchain. A window that is
    // hidden or minimised hands out no swapchain image, so this can trail the
    // frames rendered.
    long presented() const {
        return presented_;
    }

    // The frame's height, pixels.
    int height() const {
        return height_;
    }

private:
    struct GpuMesh {
        SDL_GPUBuffer* vertices = nullptr;
        SDL_GPUBuffer* indices = nullptr;
        SDL_GPUBuffer* normals = nullptr; // a lit mesh's only
        std::uint32_t index_count = 0;
    };

    void release();
    void upload(GpuMesh& gpu, const Mesh& mesh, bool reuse);
    SDL_GPUTexture* upload_texture(int width, int height, const std::uint8_t* rgba);
    // A vertex buffer of `bytes` bytes from `data`. Throws on failure.
    SDL_GPUBuffer* upload_buffer(const void* data, std::uint32_t bytes);

    SDL_GPUDevice* device_ = nullptr;
    SDL_Window* window_ = nullptr;
    SDL_GPUTexture* target_ = nullptr;
    SDL_GPUTexture* depth_ = nullptr;
    SDL_GPUGraphicsPipeline* mesh_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* translucent_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* overlay_pipeline_ = nullptr;
    // The same, for a mesh lit as it is drawn: its normals a vertex each.
    SDL_GPUGraphicsPipeline* lit_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* lit_translucent_pipeline_ = nullptr;
    // The background, lit per pixel: one triangle over the frame, no depth.
    SDL_GPUGraphicsPipeline* background_pipeline_ = nullptr;
    // One normal, of nothing, which an unlit mesh's pipeline reads for every
    // vertex (as the instance's): the shader's normal is there, unused.
    SDL_GPUBuffer* no_normal_ = nullptr;
    std::vector<GpuMesh> meshes_;
    std::vector<MeshId> free_meshes_;
    std::vector<SDL_GPUTexture*> textures_;
    std::vector<TextureId> free_textures_;
    SDL_GPUTexture* white_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    GpuMesh overlay_;
    std::uint32_t overlay_vertex_capacity_ = 0; // bytes
    std::uint32_t overlay_index_capacity_ = 0;
    int width_ = 0;
    int height_ = 0;
    long presented_ = 0;
    // **A frame waits for the one two before it.** SDL keeps every frame
    // submitted - its command buffer, its uniforms, its uploads - until the
    // GPU has drawn it, and only acquiring a swapchain's image waits for the
    // GPU to catch up. Headless there is no swapchain, and a hidden or
    // minimised window's acquire hands out no image without waiting (SDL's
    // Vulkan backend), so nothing waited. Mesa's lavapipe draws on the CPU,
    // slower than the frames come, so they queued without end: 0.8 MiB a
    // frame, and the process past 1.6 GB and dead by frame 2,000. Each
    // frame's fence is kept here, and the frame after next waits on it before
    // it begins, as a swapchain of two would - with a window or without.
    // Two is SDL's default frames in flight; were that ever raised
    // (SDL_SetGPUAllowedFramesInFlight), this must follow it.
    std::array<SDL_GPUFence*, 2> in_flight_{};
    std::size_t next_in_flight_ = 0;
};

// Writes `frame` as a 32-bit BMP. Throws std::runtime_error on failure.
void save_bmp(const Frame& frame, const std::string& path);

} // namespace glideslope::gfx
