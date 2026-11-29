// SPDX-License-Identifier: GPL-3.0-or-later
/* The SDL_GPU presenter's scRGB present, included inside its anonymous
   namespace after the helpers it reuses.

   On a window with Windows HDR on, NVIDIA's Vulkan driver shows an 8-bit SDR
   swapchain at the wrong, run-varying brightness, where Direct3D 11's flip
   chain is composed right. The compositor takes an scRGB swapchain right, so
   the window then gets the finished picture as linear light times the
   window's SDR white level, as SDL's own renderer scales SDR content. The
   picture and the overlay still go to an 8-bit image first, so every pass
   before this one is unchanged. */

// Vulkan only: the SDL_GPU device keeps SPIR-V when the Vulkan driver is chosen.
constexpr char kHdrGlslVertex[] = R"(#version 450
void main() {
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(p * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0);
}
)";

constexpr char kHdrGlslFragment[] = R"(#version 450
layout(set = 2, binding = 0) uniform sampler2D pixels;
layout(set = 3, binding = 0, std140) uniform SdrWhite { vec4 white; } w;
layout(location = 0) out vec4 out_color;
void main() {
    vec3 c = texelFetch(pixels, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 linear_c = mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92,
        vec3(lessThanEqual(c, vec3(0.04045))));
    out_color = vec4(linear_c * w.white.x, 1.0);
}
)";

SDL_GPUPresentMode presentMode(const RecompD3dPresenter *presenter)
{
    return preferMailbox(immediate_present_setting) &&
        SDL_WindowSupportsGPUPresentMode(presenter->device, presenter->window, SDL_GPU_PRESENTMODE_MAILBOX)
        ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPU_PRESENTMODE_VSYNC;
}

bool createHdrPipeline(RecompD3dPresenter *presenter)
{
    if (!presenter->use_spirv) return false;
    const std::vector<uint32_t> vs_spv = compileGlslToSpirv(kHdrGlslVertex, SDL_GPU_SHADERSTAGE_VERTEX);
    const std::vector<uint32_t> fs_spv = compileGlslToSpirv(kHdrGlslFragment, SDL_GPU_SHADERSTAGE_FRAGMENT);
    if (vs_spv.empty() || fs_spv.empty()) return false;
    SDL_GPUShaderCreateInfo vs_info{};
    vs_info.code = reinterpret_cast<const Uint8 *>(vs_spv.data());
    vs_info.code_size = vs_spv.size() * sizeof(uint32_t);
    vs_info.entrypoint = "main";
    vs_info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    vs_info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShaderCreateInfo fs_info{};
    fs_info.code = reinterpret_cast<const Uint8 *>(fs_spv.data());
    fs_info.code_size = fs_spv.size() * sizeof(uint32_t);
    fs_info.entrypoint = "main";
    fs_info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    fs_info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    fs_info.num_samplers = 1;
    fs_info.num_uniform_buffers = 1;
    SDL_GPUShader *vertex = SDL_CreateGPUShader(presenter->device, &vs_info);
    SDL_GPUShader *fragment = vertex ? SDL_CreateGPUShader(presenter->device, &fs_info) : nullptr;
    if (fragment != nullptr) {
        SDL_GPUColorTargetDescription color{};
        color.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.color_target_descriptions = &color;
        info.target_info.num_color_targets = 1u;
        presenter->hdr.pipeline = SDL_CreateGPUGraphicsPipeline(presenter->device, &info);
    }
    if (presenter->hdr.pipeline == nullptr) {
        std::fprintf(stderr, "recomp d3d presenter: scRGB present unavailable: %s\n", SDL_GetError());
    }
    if (vertex != nullptr) SDL_ReleaseGPUShader(presenter->device, vertex);
    if (fragment != nullptr) SDL_ReleaseGPUShader(presenter->device, fragment);
    return presenter->hdr.pipeline != nullptr;
}

/* Follows the window's HDR state: at startup, and when SDL reports it changed
   (HDR switched, the SDR brightness slider moved, or another display). */
void updateHdr(RecompD3dPresenter *presenter)
{
    presenter->hdr.changed = false;
    if (!presenter->hdr.allowed && presenter->hdr.composition == SDL_GPU_SWAPCHAINCOMPOSITION_SDR) return;
    const SDL_PropertiesID properties = SDL_GetWindowProperties(presenter->window);
    presenter->hdr.white = SDL_GetFloatProperty(properties, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.0f);
    const bool wanted = presenter->hdr.allowed && SDL_GetBooleanProperty(properties, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false) &&
        SDL_WindowSupportsGPUSwapchainComposition(presenter->device, presenter->window,
            SDL_GPU_SWAPCHAINCOMPOSITION_HDR_EXTENDED_LINEAR) &&
        (presenter->hdr.pipeline != nullptr || createHdrPipeline(presenter));
    const SDL_GPUSwapchainComposition composition = wanted ? SDL_GPU_SWAPCHAINCOMPOSITION_HDR_EXTENDED_LINEAR
        : SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
    if (composition == presenter->hdr.composition) return;
    if (SDL_SetGPUSwapchainParameters(presenter->device, presenter->window, composition, presentMode(presenter))) {
        presenter->hdr.composition = composition;
        std::fprintf(stderr, "recomp d3d presenter: %s present, SDR white %.2f\n",
            wanted ? "scRGB" : "SDR", presenter->hdr.white);
    } else {
        std::fprintf(stderr, "recomp d3d presenter: swapchain composition failed: %s\n", SDL_GetError());
    }
}

// After the presenter's window and device exist: the Vulkan driver is the only one that needs the scRGB present.
void startHdr(RecompD3dPresenter *presenter)
{
    const char *off = std::getenv("RECOMP_D3D_HDR");
    presenter->hdr.window_format = SDL_GetGPUSwapchainTextureFormat(presenter->device, presenter->window);
    presenter->hdr.allowed = std::strcmp(SDL_GetGPUDeviceDriver(presenter->device), "vulkan") == 0 &&
        !(off != nullptr && std::strcmp(off, "0") == 0);
    updateHdr(presenter);
}

bool hdrActive(const RecompD3dPresenter *presenter)
{
    return presenter->hdr.composition == SDL_GPU_SWAPCHAINCOMPOSITION_HDR_EXTENDED_LINEAR;
}

// The 8-bit image the window's picture and overlay are drawn on, at the swapchain's size.
SDL_GPUTexture *hdrImage(RecompD3dPresenter *presenter, uint32_t width, uint32_t height)
{
    if (presenter->hdr.image != nullptr && presenter->hdr.image_width == width && presenter->hdr.image_height == height)
        return presenter->hdr.image;
    if (presenter->hdr.image != nullptr) SDL_ReleaseGPUTexture(presenter->device, presenter->hdr.image);
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = presenter->hdr.window_format;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    presenter->hdr.image = SDL_CreateGPUTexture(presenter->device, &info);
    presenter->hdr.image_width = width;
    presenter->hdr.image_height = height;
    if (presenter->hdr.image == nullptr) {
        std::fprintf(stderr, "recomp d3d presenter: scRGB image unavailable: %s\n", SDL_GetError());
        // The next present goes back to SDR instead of failing every frame.
        presenter->hdr.allowed = false;
        presenter->hdr.changed = true;
    }
    return presenter->hdr.image;
}

// Draws the finished 8-bit window image onto the scRGB swapchain image.
void hdrPresent(RecompD3dPresenter *presenter, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *image,
    SDL_GPUTexture *swapchain)
{
    SDL_GPUColorTargetInfo target{};
    target.texture = swapchain;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    if (pass == nullptr) return;
    SDL_BindGPUGraphicsPipeline(pass, presenter->hdr.pipeline);
    const SDL_GPUTextureSamplerBinding pixels{image, presenter->point_sampler};
    SDL_BindGPUFragmentSamplers(pass, 0u, &pixels, 1u);
    const float white[4] = {presenter->hdr.white, 0.0f, 0.0f, 0.0f};
    SDL_PushGPUFragmentUniformData(commands, 0u, white, sizeof white);
    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
    SDL_EndGPURenderPass(pass);
}
