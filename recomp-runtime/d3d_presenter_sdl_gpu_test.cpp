// SPDX-License-Identifier: GPL-3.0-or-later
#include "d3d_presenter.h"
#include "d3d_draw_model.h"
#include "screenshot.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
static int setenv(const char *name, const char *value, int) { return _putenv_s(name, value); }
static int unsetenv(const char *name) { return _putenv_s(name, ""); }
#endif

static const RecompD3dPresenterConfig kTestConfig = {
    320u, 240u,
    RECOMP_D3D_PRESENTER_COLOR_FORMAT_BGRA8_UNORM,
    RECOMP_D3D_PRESENTER_DEPTH_FORMAT_D24S8
};

static bool expect(const char *label, RecompD3dPresenterError actual,
    RecompD3dPresenterError expected = RECOMP_D3D_PRESENTER_OK)
{
    if (actual == expected) return true;
    std::fprintf(stderr, "FAIL %s: actual=%u expected=%u\n", label,
        static_cast<unsigned>(actual), static_cast<unsigned>(expected));
    return false;
}

static RecompD3dPresenterCommand clearCommand()
{
    RecompD3dPresenterCommand command{};
    command.type = RECOMP_D3D_PRESENTER_COMMAND_CLEAR;
    command.data.clear = {true, true, false, 0xff204060u, 1.0f, 0u};
    return command;
}

static RecompD3dPresenterError tick(RecompD3dPresenter *presenter, uint32_t swap)
{
    auto command = clearCommand();
    const auto error = recomp_d3d_presenter_submit(presenter, &command);
    if (error != RECOMP_D3D_PRESENTER_OK) return error;
    command = {};
    command.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    command.data.present = {5u, swap};
    return recomp_d3d_presenter_submit(presenter, &command);
}

static bool testCreateAndTicks()
{
    RecompD3dPresenter *presenter = nullptr;
    bool passed = expect("null config",
        recomp_d3d_presenter_create(nullptr, &presenter),
        RECOMP_D3D_PRESENTER_INVALID_ARGUMENT);

    RecompD3dPresenterConfig invalid_config = kTestConfig;
    invalid_config.width = 0;
    passed &= expect("zero width",
        recomp_d3d_presenter_create(&invalid_config, &presenter),
        RECOMP_D3D_PRESENTER_INVALID_ARGUMENT);

    if (!expect("create presenter", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }

    RecompD3dPresenter *second = nullptr;
    passed &= expect("singleton check",
        recomp_d3d_presenter_create(&kTestConfig, &second),
        RECOMP_D3D_PRESENTER_ALREADY_INITIALIZED);

    // Thread check
    std::thread other([&] {
        passed &= expect("wrong thread check",
            tick(presenter, 1),
            RECOMP_D3D_PRESENTER_WRONG_THREAD);
    });
    other.join();

    // 5 ticks of Clear + Present
    for (uint32_t i = 1; i <= 5 && passed; ++i) {
        passed &= expect("tick", tick(presenter, i));
    }

    auto clear = clearCommand();
    passed &= expect("submit clear", recomp_d3d_presenter_submit(presenter, &clear));

    passed &= expect("release memory",
        recomp_d3d_presenter_release_memory(presenter, 0x00200000u, 4096u));

    recomp_d3d_presenter_report_draw_textures();

    passed &= expect("destroy presenter",
        recomp_d3d_presenter_destroy(&presenter));
    passed &= (presenter == nullptr);

    if (passed) {
        std::puts("PASS testCreateAndTicks");
    }
    return passed;
}

static bool testDraw()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for draw", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }

    struct Vertex {
        float x, y, z, rhw;
        uint32_t diffuse;
        float u, v;
    };
    Vertex vertices[] = {
        {20.0f,  20.0f,  0.25f, 1.0f, 0xffff8040u, 0.0f, 0.0f},
        {200.0f, 20.0f,  0.25f, 1.0f, 0xffff8040u, 1.0f, 0.0f},
        {20.0f,  200.0f, 0.25f, 1.0f, 0xffff8040u, 0.0f, 1.0f},
        {200.0f, 200.0f, 0.25f, 1.0f, 0xffff8040u, 1.0f, 1.0f},
    };
    uint16_t indices[] = {0, 1, 2, 3};

    auto clear = clearCommand();
    bool passed = expect("draw clear", recomp_d3d_presenter_submit(presenter, &clear));

    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x144u; // D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;

    passed &= expect("submit 2D draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    // Test FVF 0x104 (movie quad / UI: XYZRHW + TEX1 without diffuse) with linear BGRA texture
    struct VertexMovie {
        float x, y, z, rhw;
        float u, v;
    };
    VertexMovie movie_verts[] = {
        {0.0f,   0.0f,   0.0f, 1.0f, 0.0f, 0.0f},
        {320.0f, 0.0f,   0.0f, 1.0f, 1.0f, 0.0f},
        {0.0f,   240.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        {320.0f, 240.0f, 0.0f, 1.0f, 1.0f, 1.0f},
    };
    uint32_t movie_pixels[4] = {0xff112233u, 0xff445566u, 0xff778899u, 0xffaabbccu};
    draw_cmd = {};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw_movie = draw_cmd.data.draw;
    draw_movie.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw_movie.index_count = draw_movie.vertex_count = 4;
    draw_movie.triangle_count = 2;
    draw_movie.vertex_stride = sizeof(VertexMovie);
    draw_movie.fvf = 0x104u;
    draw_movie.vertex_bytes = movie_verts;
    draw_movie.index_bytes = indices;
    draw_movie.has_texture = true;
    draw_movie.texture.data = 0x82000000u;
    draw_movie.texture.format_byte = 0x12u; // Linear BGRA
    draw_movie.texture.linear = true;
    draw_movie.texture.width = 2;
    draw_movie.texture.height = 2;
    draw_movie.texture.pitch = 8;
    draw_movie.texture_bytes = movie_pixels;
    draw_movie.texture_byte_count = sizeof(movie_pixels);
    draw_movie.blend.blend_enable = false; // Opaque video
    passed &= expect("submit movie 0x104 draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    // Present frame 1 so the draw and upload are completed before mutating guest texture
    RecompD3dPresenterCommand present_cmd{};
    present_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present_cmd.data.present.effective_flags = 5u;
    present_cmd.data.present.swap_counter = 1u;
    passed &= expect("present movie frame 1", recomp_d3d_presenter_submit(presenter, &present_cmd));

    // Re-upload modified video pixels to test linear BGRA dynamic cache update across frames
    movie_pixels[0] = 0xffffffffu;
    passed &= expect("submit movie frame 2 dynamic upload", recomp_d3d_presenter_submit(presenter, &draw_cmd));
    present_cmd.data.present.swap_counter = 2u;
    passed &= expect("present movie frame 2", recomp_d3d_presenter_submit(presenter, &present_cmd));

    // Test FVF 0x112 (3D mesh: XYZ + NORMAL + TEX1 with WVP transform)
    struct Vertex3D {
        float x, y, z;
        float nx, ny, nz;
        float u, v;
    };
    Vertex3D mesh_verts[] = {
        {-1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        { 1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f},
        {-1.0f,  1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        { 1.0f,  1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f},
    };
    draw_cmd = {};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw_3d = draw_cmd.data.draw;
    draw_3d.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw_3d.index_count = draw_3d.vertex_count = 4;
    draw_3d.triangle_count = 2;
    draw_3d.vertex_stride = sizeof(Vertex3D);
    draw_3d.fvf = 0x112u;
    draw_3d.vertex_bytes = mesh_verts;
    draw_3d.index_bytes = indices;
    draw_3d.has_transform = true;
    draw_3d.transform[0] = draw_3d.transform[5] = draw_3d.transform[10] = draw_3d.transform[15] = 1.0f;
    draw_3d.depth.depth_test_enable = true;
    draw_3d.depth.depth_write_enable = true;
    draw_3d.depth.depth_func = RECOMP_D3D_COMPARE_LESS_EQUAL;
    draw_3d.blend.blend_enable = false;
    draw_3d.blend.color_write_mask = 15;
    passed &= expect("submit 3D 0x112 draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    // Test vertex program with FVF 0x112
    draw_cmd = {};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw_prog = draw_cmd.data.draw;
    draw_prog.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw_prog.index_count = draw_prog.vertex_count = 4;
    draw_prog.triangle_count = 2;
    draw_prog.vertex_stride = sizeof(Vertex3D);
    draw_prog.fvf = 0x112u;
    draw_prog.vertex_bytes = mesh_verts;
    draw_prog.index_bytes = indices;
    draw_prog.has_transform = true;
    draw_prog.blend.color_write_mask = 15;
    draw_prog.program_count = 3;
    const unsigned attributes[] = {0, 0, 9}, outputs[] = {0, 3, 9};
    for (unsigned i = 0; i < 3; ++i) {
        draw_prog.program[i][1] = (1u << 21) | (attributes[i] << 9) | 0x1bu;
        draw_prog.program[i][2] = (i == 1 ? 3u : 2u) << 26;
        draw_prog.program[i][3] = (15u << 12) | (1u << 11) | (outputs[i] << 3) | (i == 2 ? 1u : 0u);
    }
    draw_prog.program[1][1] |= 109u << 13;
    draw_prog.program_constants[58][0] = 2.0f;
    draw_prog.program_constants[58][1] = -2.0f;
    draw_prog.program_constants[58][2] = 1.0f;
    draw_prog.program_constants[59][0] = draw_prog.program_constants[59][1] = 1.5f;
    draw_prog.program_constants[109][0] = 1.0f;
    draw_prog.program_constants[109][3] = 1.0f;
    passed &= expect("submit vertex program draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    RecompD3dPresenterCommand pres_cmd{};
    pres_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    pres_cmd.data.present = {5u, 1u};
    passed &= expect("draw present", recomp_d3d_presenter_submit(presenter, &pres_cmd));

    passed &= expect("destroy after draw", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testDraw");
    }
    return passed;
}

/* A stage change uploads more texels in one frame than the staging buffer
   holds, so the buffer starts again before the frame's uploads run. Each
   texture must still get its own texels. */
static bool testTextureBurst()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create texture burst", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    // Five 4 MiB textures, a solid colour each (BGR below), drawn 16 pixels square in a row.
    const uint32_t colors[] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffff00u, 0xffff00ffu};
    const unsigned char bgr[][3] = {{0, 0, 255}, {0, 255, 0}, {255, 0, 0}, {0, 255, 255}, {255, 0, 255}};
    struct Vertex { float x, y, z, rhw; uint32_t diffuse; float u, v; };
    uint16_t indices[] = {0, 1, 2, 3};
    std::vector<uint32_t> texels(1024u * 1024u);
    bool passed = true;
    auto clear = clearCommand();
    clear.data.clear.color = 0xff000000u;
    passed &= expect("texture burst clear", recomp_d3d_presenter_submit(presenter, &clear));
    for (unsigned i = 0u; i < 5u; ++i) {
        // The backend reads the texels during the submit, so one buffer serves every texture.
        std::fill(texels.begin(), texels.end(), colors[i]);
        const float left = 20.0f + 32.0f * i;
        const Vertex vertices[4] = {{left, 20.0f, 0.25f, 1.0f, 0xffffffffu, 0.0f, 0.0f},
            {left + 16.0f, 20.0f, 0.25f, 1.0f, 0xffffffffu, 1.0f, 0.0f},
            {left, 36.0f, 0.25f, 1.0f, 0xffffffffu, 0.0f, 1.0f},
            {left + 16.0f, 36.0f, 0.25f, 1.0f, 0xffffffffu, 1.0f, 1.0f}};
        RecompD3dPresenterCommand command{};
        command.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
        auto &draw = command.data.draw;
        draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
        draw.index_count = draw.vertex_count = 4u;
        draw.triangle_count = 2u;
        draw.vertex_stride = sizeof(Vertex);
        draw.fvf = 0x144u;
        draw.vertex_bytes = vertices;
        draw.index_bytes = indices;
        draw.blend.color_write_mask = 15u;
        draw.has_texture = true;
        draw.texture.format_byte = RECOMP_D3D_TEXTURE_FORMAT_A8R8G8B8;
        draw.texture.bits_per_pixel = 32u;
        draw.texture.width = draw.texture.height = 1024u;
        draw.texture.mip_levels = 1u;
        draw.texture.data = 0x400000u * (i + 1u);
        draw.texture_bytes = texels.data();
        draw.texture_byte_count = static_cast<uint32_t>(texels.size() * 4u);
        passed &= expect("texture burst draw", recomp_d3d_presenter_submit(presenter, &command));
    }

    const std::string path = (std::filesystem::temp_directory_path() / ("recomp_burst_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string();
    setenv("RECOMP_D3D_FRAME_DUMP", path.c_str(), 1);
    unsetenv("RECOMP_D3D_FRAME_DUMP_AT");
    unsetenv("RECOMP_D3D_FRAME_DUMP_COUNT");
    unsetenv("RECOMP_D3D_FRAME_DUMP_INTERVAL_MS");
    RecompD3dPresenterCommand present{};
    present.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present.data.present = {5u, 1u};
    passed &= expect("texture burst present", recomp_d3d_presenter_submit(presenter, &present));
    unsetenv("RECOMP_D3D_FRAME_DUMP");
    passed &= expect("destroy texture burst", recomp_d3d_presenter_destroy(&presenter));

    uint8_t header[54] = {};
    FILE *file = std::fopen(path.c_str(), "rb");
    bool read = file && std::fread(header, 1, sizeof header, file) == sizeof header;
    if (read) {
        int32_t width, height;
        uint32_t offset;
        std::memcpy(&offset, header + 10, 4);
        std::memcpy(&width, header + 18, 4);
        std::memcpy(&height, header + 22, 4);
        const long row = static_cast<long>((width * 3 + 3) & ~3);
        for (unsigned i = 0u; i < 5u; ++i) {
            unsigned char pixel[3]{};
            read = std::fseek(file, static_cast<long>(offset) +
                row * (height - 1 - 28) + (28 + 32 * static_cast<long>(i)) * 3, SEEK_SET) == 0 &&
                std::fread(pixel, 1, 3, file) == 3;
            if (!read || std::memcmp(pixel, bgr[i], 3) != 0) {
                std::fprintf(stderr, "FAIL texture burst %u BGR=%u,%u,%u\n", i, pixel[0], pixel[1], pixel[2]);
                passed = false;
            }
        }
    } else {
        passed = false;
    }
    if (file) std::fclose(file);
    std::remove(path.c_str());
    if (passed) std::puts("PASS a frame's texture uploads beyond the staging buffer keep their texels");
    return passed;
}

// Presents with a frame dump, which writes the back buffer as a bottom-up
// 24-bit BMP, and reads back its center pixel.
static bool presentCenterPixel(RecompD3dPresenter *presenter, uint8_t (&bgr)[3])
{
    const std::string path = (std::filesystem::temp_directory_path() / ("recomp_dump_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string();
    const char *dump = path.c_str();
    setenv("RECOMP_D3D_FRAME_DUMP", dump, 1);
    unsetenv("RECOMP_D3D_FRAME_DUMP_AT");
    unsetenv("RECOMP_D3D_FRAME_DUMP_COUNT");
    unsetenv("RECOMP_D3D_FRAME_DUMP_INTERVAL_MS");
    RecompD3dPresenterCommand present{};
    present.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present.data.present = {5u, 1u};
    bool read = expect("dump present", recomp_d3d_presenter_submit(presenter, &present));
    unsetenv("RECOMP_D3D_FRAME_DUMP");

    uint8_t header[54] = {};
    FILE *file = std::fopen(dump, "rb");
    read = read && file && std::fread(header, 1, sizeof header, file) == sizeof header;
    if (read) {
        int32_t width, height;
        uint32_t offset;
        std::memcpy(&offset, header + 10, 4);
        std::memcpy(&width, header + 18, 4);
        std::memcpy(&height, header + 22, 4);
        const long row = static_cast<long>((width * 3 + 3) & ~3);
        read = std::fseek(file, static_cast<long>(offset) + row * (height / 2) + (width / 2) * 3, SEEK_SET) == 0 &&
            std::fread(bgr, 1, 3, file) == 3;
    }
    if (file) std::fclose(file);
    std::remove(dump);
    return read;
}

// Stage 0 samples at the generated reflection coordinate instead of UV0.
static bool testReflectionTexgen()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for texgen", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    struct Vertex { float position[3], normal[3], uv[2]; };
    Vertex vertices[4];
    for (uint32_t i = 0; i < 4; ++i) {
        vertices[i] = {{i & 1u ? 1.0f : -1.0f, i & 2u ? -1.0f : 1.0f, 0.5f}, {1, 0, 0}, {0.25f, 0}};
    }
    const uint16_t indices[] = {0, 1, 2, 3};
    const uint32_t environment[] = {0xffff0000u, 0xff00ff00u};
    auto clear = clearCommand();
    bool passed = expect("texgen clear", recomp_d3d_presenter_submit(presenter, &clear));

    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x112u;
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.has_texture = draw.has_transform = draw.reflection_texgen = true;
    for (uint32_t i = 0; i < 4; ++i) draw.transform[i * 5] = draw.reflection_normal[i * 5] = 1;
    draw.reflection_world_view[14] = draw.reflection_world_view[15] = 1; // eye (0,0,1)
    draw.reflection_transform[8] = 0.25f;  // u = 0.25 * r.z + 0.5
    draw.reflection_transform[12] = 0.5f;
    draw.texture.data = 0x00670000u;
    draw.texture.format_byte = RECOMP_D3D_TEXTURE_FORMAT_A8R8G8B8;
    draw.texture.bits_per_pixel = 32;
    draw.texture.width = 2;
    draw.texture.height = 1;
    draw.texture_bytes = environment;
    draw.texture_byte_count = sizeof environment;
    passed &= expect("submit texgen draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));
    uint8_t bgr[3] = {};
    const bool read = presentCenterPixel(presenter, bgr);
    passed &= expect("destroy after texgen", recomp_d3d_presenter_destroy(&presenter));

    // UV0 0.25 would sample red; the reflected (0,0,1) lands on green.
    if (!read || bgr[0] > 8 || bgr[1] < 247 || bgr[2] > 8) {
        std::fprintf(stderr, "FAIL texgen pixel read=%d bgr=%u,%u,%u\n", read, bgr[0], bgr[1], bgr[2]);
        passed = false;
    }
    if (passed) std::puts("PASS testReflectionTexgen");
    return passed;
}

// Modern water reads its world matrix, eye and sky from the uniform block. A black texture seen at a
// grazing angle shows only the Fresnel sky term (blue); a packing slip leaves the constants zero and
// the pixel black. The sun points down, so no glint adds to it.
static bool testWater()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for water", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    struct Vertex { float position[3], normal[3], uv[2]; };
    Vertex vertices[4];
    for (uint32_t i = 0; i < 4; ++i) {
        vertices[i] = {{i & 1u ? 1.0f : -1.0f, i & 2u ? -1.0f : 1.0f, 0.5f}, {0, 0, -1}, {0.25f, 0}};
    }
    const uint16_t indices[] = {0, 1, 2, 3};
    const uint32_t black[] = {0xff000000u};
    auto clear = clearCommand();
    bool passed = expect("water clear", recomp_d3d_presenter_submit(presenter, &clear));

    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x112u;
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.has_texture = draw.has_transform = true;
    for (uint32_t i = 0; i < 4; ++i) draw.transform[i * 5] = draw.water.world[i * 5] = 1;
    draw.texture.data = 0x00670000u;
    draw.texture.format_byte = RECOMP_D3D_TEXTURE_FORMAT_A8R8G8B8;
    draw.texture.bits_per_pixel = 32;
    draw.texture.width = draw.texture.height = 1;
    draw.texture_bytes = black;
    draw.texture_byte_count = sizeof black;
    draw.water.enabled = true;
    draw.water.kind = RECOMP_D3D_WATER_SEA;
    draw.water.eye[1] = 0.05f;
    draw.water.eye[2] = 20.0f;
    draw.water.sun[1] = -1.0f;
    draw.water.sky[2] = 1.0f;
    passed &= expect("submit water draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));
    uint8_t bgr[3] = {};
    const bool read = presentCenterPixel(presenter, bgr);
    passed &= expect("destroy after water", recomp_d3d_presenter_destroy(&presenter));

    if (!read || bgr[0] < 20 || bgr[1] > 8 || bgr[2] > 8) {
        std::fprintf(stderr, "FAIL water pixel read=%d bgr=%u,%u,%u\n", read, bgr[0], bgr[1], bgr[2]);
        passed = false;
    }
    if (passed) std::puts("PASS testWater");
    return passed;
}

// With the scene, water shows the bed through it: an opaque red floor 0.2 below a sea seen from
// straight above keeps about 80% of its red (absorption and a 4% sky reflection, which adds a
// little blue). Without the scene the sea is its own dark body color; without the water the floor
// stays full red. The scene depth starts the frame after the first water draw, so the second frame
// is read. MSAA takes the same single-sample depth path.
static bool testWaterScene(const char *msaa)
{
    setenv("RECOMP_D3D_MSAA", msaa, 1);
    RecompD3dPresenter *presenter = nullptr;
    const bool created = expect("create for water scene", recomp_d3d_presenter_create(&kTestConfig, &presenter));
    unsetenv("RECOMP_D3D_MSAA");
    if (!created) return false;
    struct Vertex { float position[3], normal[3], uv[2]; };
    // Clip x = world x, clip y = world z, depth 0.5 - 0.4 * world y.
    const float view_proj[16] = {1, 0, 0, 0, 0, 0, -0.4f, 0, 0, 1, 0, 0, 0, 0, 0.5f, 1};
    const uint16_t indices[] = {0, 1, 2, 3};
    const uint32_t red[] = {0xffff0000u}, black[] = {0xff000000u};
    Vertex bed[4], sea[4];
    for (uint32_t i = 0; i < 4; ++i) {
        const float x = i & 1u ? 1.0f : -1.0f, z = i & 2u ? -1.0f : 1.0f;
        bed[i] = {{x, -0.2f, z}, {0, 1, 0}, {0, 0}};
        sea[i] = {{x, 0.0f, z}, {0, 1, 0}, {0, 0}};
    }
    const auto quad = [&](const Vertex *vertices, const uint32_t *texel, bool water) {
        RecompD3dPresenterCommand command{};
        command.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
        auto &draw = command.data.draw;
        draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
        draw.index_count = draw.vertex_count = 4;
        draw.triangle_count = 2;
        draw.vertex_stride = sizeof(Vertex);
        draw.fvf = 0x112u;
        draw.vertex_bytes = vertices;
        draw.index_bytes = indices;
        draw.blend.color_write_mask = 15;
        draw.depth.depth_test_enable = true;
        draw.depth.depth_write_enable = !water;
        draw.depth.depth_func = RECOMP_D3D_COMPARE_LESS_EQUAL;
        draw.has_texture = draw.has_transform = true;
        std::memcpy(draw.transform, view_proj, sizeof view_proj);
        draw.texture.data = water ? 0x00670000u : 0x00680000u;
        draw.texture.format_byte = RECOMP_D3D_TEXTURE_FORMAT_A8R8G8B8;
        draw.texture.bits_per_pixel = 32;
        draw.texture.width = draw.texture.height = 1;
        draw.texture_bytes = texel;
        draw.texture_byte_count = sizeof red;
        if (water) {
            draw.water.enabled = true;
            draw.water.kind = RECOMP_D3D_WATER_SEA;
            for (uint32_t i = 0; i < 4; ++i) draw.water.world[i * 5] = 1;
            draw.water.eye[1] = 5.0f;
            draw.water.sun[1] = -1.0f;
            draw.water.sky[2] = 1.0f;
        }
        return recomp_d3d_presenter_submit(presenter, &command);
    };
    auto clear = clearCommand();
    RecompD3dPresenterCommand present{};
    present.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present.data.present = {5u, 1u};
    bool passed = expect("water scene first frame", quad(sea, black, true)) &&
        expect("water scene first present", recomp_d3d_presenter_submit(presenter, &present)) &&
        expect("water scene clear", recomp_d3d_presenter_submit(presenter, &clear)) &&
        expect("water scene bed", quad(bed, red, false)) &&
        expect("water scene sea", quad(sea, black, true));
    uint8_t bgr[3] = {};
    const bool read = passed && presentCenterPixel(presenter, bgr);
    passed &= expect("destroy after water scene", recomp_d3d_presenter_destroy(&presenter));

    if (!read || bgr[2] < 180 || bgr[2] > 230 || bgr[0] < 4 || bgr[0] > 30) {
        std::fprintf(stderr, "FAIL water scene msaa=%s pixel read=%d bgr=%u,%u,%u\n", msaa, read, bgr[0], bgr[1], bgr[2]);
        passed = false;
    }
    if (passed) std::printf("PASS testWaterScene msaa=%s bgr=%u,%u,%u\n", msaa, bgr[0], bgr[1], bgr[2]);
    return passed;
}

// Table fog at clip w = 1, as the D3D11 test: each mode is set for a factor
// of 0.2, so red (255) keeps 51 and the blue fog color adds 204.
static bool testFog()
{
    struct Vertex { float x, y, z; uint32_t color; };
    const Vertex vertices[] = {
        {-1, 1, 0.5f, 0xffffffffu}, {1, 1, 0.5f, 0xffffffffu},
        {-1, -1, 0.5f, 0xffffffffu}, {1, -1, 0.5f, 0xffffffffu},
    };
    const uint16_t indices[] = {0, 1, 2, 3};
    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x42u;
    draw.has_transform = true;
    for (uint32_t i = 0; i < 4; ++i) draw.transform[i * 5] = 1;
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.use_texture_factor = true;
    draw.texture_factor = 0xffff0000u;
    draw.fog.color[2] = 1.0f;
    const struct { uint32_t mode; float start, end, density; uint8_t blue, red; const char *label; } cases[] = {
        {1u, 0.0f, 1.25f, 0.0f, 204, 51, "linear fog"},
        {2u, 0.0f, 0.0f, 1.6094379f, 204, 51, "exp fog"},      // ln 5
        {3u, 0.0f, 0.0f, 1.2686362f, 204, 51, "exp2 fog"},     // sqrt(ln 5)
        {0u, 0.0f, 0.0f, 0.0f, 0, 255, "fog off"},
    };
    bool passed = true;
    for (const auto &test : cases) {
        RecompD3dPresenter *presenter = nullptr;
        if (!expect(test.label, recomp_d3d_presenter_create(&kTestConfig, &presenter))) return false;
        draw.fog.mode = test.mode;
        draw.fog.start = test.start;
        draw.fog.end = test.end;
        draw.fog.density = test.density;
        auto clear = clearCommand();
        passed &= expect(test.label, recomp_d3d_presenter_submit(presenter, &clear));
        passed &= expect(test.label, recomp_d3d_presenter_submit(presenter, &draw_cmd));
        uint8_t bgr[3] = {};
        const bool read = presentCenterPixel(presenter, bgr);
        passed &= expect(test.label, recomp_d3d_presenter_destroy(&presenter));
        if (!read || std::abs(bgr[0] - test.blue) > 2 || bgr[1] > 2 || std::abs(bgr[2] - test.red) > 2) {
            std::fprintf(stderr, "FAIL %s read=%d bgr=%u,%u,%u\n", test.label, read, bgr[0], bgr[1], bgr[2]);
            passed = false;
        }
    }
    if (passed) std::puts("PASS testFog");
    return passed;
}

static bool testClose()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for close", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }

    // Push close event
    SDL_Event event{};
    event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    SDL_PushEvent(&event);

    RecompD3dPresenterError error = tick(presenter, 1);
    bool passed = expect("close status", error, RECOMP_D3D_PRESENTER_CLOSED);

    // Sticky close check
    passed &= expect("sticky close",
        recomp_d3d_presenter_submit(presenter, nullptr),
        RECOMP_D3D_PRESENTER_CLOSED);

    passed &= expect("destroy after close", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testClose");
    }
    return passed;
}

static bool testMsaa()
{
    setenv("RECOMP_D3D_MSAA", "4", 1);
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for msaa", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        unsetenv("RECOMP_D3D_MSAA");
        return false;
    }

    struct Vertex {
        float x, y, z, rhw;
        uint32_t diffuse;
        float u, v;
    };
    Vertex vertices[] = {
        {20.0f,  20.0f,  0.25f, 1.0f, 0xffff8040u, 0.0f, 0.0f},
        {200.0f, 20.0f,  0.25f, 1.0f, 0xffff8040u, 1.0f, 0.0f},
        {20.0f,  200.0f, 0.25f, 1.0f, 0xffff8040u, 0.0f, 1.0f},
        {200.0f, 200.0f, 0.25f, 1.0f, 0xffff8040u, 1.0f, 1.0f},
    };
    uint16_t indices[] = {0, 1, 2, 3};

    auto clear = clearCommand();
    bool passed = expect("msaa clear", recomp_d3d_presenter_submit(presenter, &clear));

    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x144u;
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    passed &= expect("submit msaa 2D draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    // Test backbuffer sampling under MSAA
    draw_cmd = {};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw_bb = draw_cmd.data.draw;
    draw_bb.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw_bb.index_count = draw_bb.vertex_count = 4;
    draw_bb.triangle_count = 2;
    draw_bb.vertex_stride = sizeof(Vertex);
    draw_bb.fvf = 0x144u;
    draw_bb.vertex_bytes = vertices;
    draw_bb.index_bytes = indices;
    draw_bb.blend.color_write_mask = 15;
    draw_bb.has_texture = true;
    draw_bb.texture_is_backbuffer = true;
    draw_bb.texture.width = 320;
    draw_bb.texture.height = 240;
    draw_bb.texture.data = 0x80000000u;
    passed &= expect("submit msaa backbuffer sample draw", recomp_d3d_presenter_submit(presenter, &draw_cmd));

    RecompD3dPresenterCommand pres_cmd{};
    pres_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    pres_cmd.data.present = {5u, 1u};
    passed &= expect("msaa present", recomp_d3d_presenter_submit(presenter, &pres_cmd));

    passed &= expect("destroy after msaa", recomp_d3d_presenter_destroy(&presenter));
    unsetenv("RECOMP_D3D_MSAA");

    if (passed) {
        std::puts("PASS testMsaa");
    }
    return passed;
}

// Freeing guest memory must also free render targets, or new targets at
// fresh addresses exhaust the 64 MB target budget.
static bool testReleaseTargets()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for targets", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    bool passed = true;
    constexpr uint32_t kTargetBytes = 1024u * 1024u * 4u;
    for (uint32_t i = 0u; i < 32u && passed; ++i) {
        RecompD3dPresenterCommand command = clearCommand();
        auto &target = command.data.clear.target;
        target.offscreen = true;
        target.no_depth = true;
        target.color.format_byte = 0x12u;
        target.color.render_target = true;
        target.color.width = target.color.height = 1024u;
        target.color.pitch = 4096u;
        target.color.data = 0x01000000u + i * kTargetBytes;
        command.data.clear.clear_depth = false;
        passed &= expect("clear new target", recomp_d3d_presenter_submit(presenter, &command));
        passed &= expect("release target",
            recomp_d3d_presenter_release_memory(presenter, target.color.data, kTargetBytes));
    }
    passed &= expect("destroy after targets", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testReleaseTargets");
    }
    return passed;
}

// A texture whose bytes change between two queued draws is re-uploaded; the
// first draw must still bind the old texture when the batch is recorded.
static bool testReplaceQueuedTexture()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for replace", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    struct Vertex {
        float x, y, z, rhw;
        float u, v;
    };
    const Vertex vertices[] = {
        {0.0f,   0.0f,   0.0f, 1.0f, 0.0f, 0.0f},
        {320.0f, 0.0f,   0.0f, 1.0f, 1.0f, 0.0f},
        {0.0f,   240.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        {320.0f, 240.0f, 0.0f, 1.0f, 1.0f, 1.0f},
    };
    const uint16_t indices[] = {0, 1, 2, 3};
    uint8_t block[8] = {0xffu, 0xffu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};

    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.index_count = draw.vertex_count = 4;
    draw.triangle_count = 2;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x104u;
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.has_texture = true;
    draw.texture.data = 0x00300000u;
    draw.texture.format_byte = 0x0cu; // DXT1
    draw.texture.width = draw.texture.height = 4u;
    draw.texture.mip_levels = 1u;
    draw.texture_bytes = block;
    draw.texture_byte_count = sizeof block;

    auto clear = clearCommand();
    bool passed = expect("replace clear", recomp_d3d_presenter_submit(presenter, &clear));
    passed &= expect("draw first texture", recomp_d3d_presenter_submit(presenter, &draw_cmd));
    block[0] = 0x00u;
    passed &= expect("draw replaced texture", recomp_d3d_presenter_submit(presenter, &draw_cmd));
    RecompD3dPresenterCommand present{};
    present.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present.data.present = {5u, 1u};
    passed &= expect("present replaced texture", recomp_d3d_presenter_submit(presenter, &present));
    passed &= expect("destroy after replace", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testReplaceQueuedTexture");
    }
    return passed;
}

// SetGammaRamp builds the gamma pass, which then runs at every present.
static bool testGamma()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for gamma", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    RecompD3dPresenterCommand gamma{};
    gamma.type = RECOMP_D3D_PRESENTER_COMMAND_GAMMA;
    for (unsigned i = 0u; i < 256u; ++i) {
        for (unsigned channel = 0u; channel < 3u; ++channel) {
            gamma.data.gamma[channel][i] = static_cast<uint8_t>(255u - i);
        }
    }
    bool passed = expect("set inverted gamma", recomp_d3d_presenter_submit(presenter, &gamma));
    passed &= expect("gamma tick 1", tick(presenter, 1u));
    passed &= expect("gamma tick 2", tick(presenter, 2u));
    for (unsigned i = 0u; i < 256u; ++i) {
        for (unsigned channel = 0u; channel < 3u; ++channel) {
            gamma.data.gamma[channel][i] = static_cast<uint8_t>(i);
        }
    }
    passed &= expect("set identity gamma", recomp_d3d_presenter_submit(presenter, &gamma));
    passed &= expect("identity tick", tick(presenter, 3u));
    passed &= expect("destroy after gamma", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testGamma");
    }
    return passed;
}

/* CAS in the gamma pass gives a gray step a darker and a lighter rim and
   leaves flat gray alone. With ramp, an inverting gamma ramp applies after
   it. */
static bool testSharpen(bool ramp)
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("recomp_cas_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ignored;
    std::filesystem::create_directories(folder, ignored);
    setenv("RECOMP_SCREENSHOT_DIR", folder.string().c_str(), 1);
    setenv("RECOMP_D3D_SHARPEN", "1", 1);
    RecompD3dPresenter *presenter = nullptr;
    bool passed = expect("create sharpen", recomp_d3d_presenter_create(&kTestConfig, &presenter));
    if (passed && ramp) {
        RecompD3dPresenterCommand gamma{};
        gamma.type = RECOMP_D3D_PRESENTER_COMMAND_GAMMA;
        for (auto &channel : gamma.data.gamma) {
            for (unsigned i = 0u; i < 256u; ++i) channel[i] = static_cast<uint8_t>(255u - i);
        }
        passed &= expect("sharpen gamma", recomp_d3d_presenter_submit(presenter, &gamma));
    }
    auto clear = clearCommand();
    clear.data.clear.color = 0xff404040u;
    passed &= expect("sharpen clear", recomp_d3d_presenter_submit(presenter, &clear));
    struct Vertex { float x, y, z, rhw; uint32_t color; };
    const Vertex quad[] = {{160, 0, 0.5f, 1, 0xffc0c0c0u}, {320, 0, 0.5f, 1, 0xffc0c0c0u},
        {160, 240, 0.5f, 1, 0xffc0c0c0u}, {320, 240, 0.5f, 1, 0xffc0c0c0u}};
    const uint16_t indices[] = {0, 1, 2, 3};
    RecompD3dPresenterCommand command{};
    command.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = command.data.draw;
    draw.fvf = 0x44u;
    draw.vertex_stride = sizeof(Vertex);
    draw.vertex_count = draw.index_count = 4u;
    draw.triangle_count = 2u;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLESTRIP;
    draw.vertex_bytes = quad;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15u;
    passed &= expect("sharpen step", recomp_d3d_presenter_submit(presenter, &command));
    recomp_screenshot_request();
    RecompD3dPresenterCommand present{};
    present.type = RECOMP_D3D_PRESENTER_COMMAND_PRESENT;
    present.data.present = {5u, 1u};
    passed &= expect("sharpen present", recomp_d3d_presenter_submit(presenter, &present));
    passed &= expect("destroy sharpen", recomp_d3d_presenter_destroy(&presenter));
    unsetenv("RECOMP_SCREENSHOT_DIR");
    unsetenv("RECOMP_D3D_SHARPEN");

    unsigned dark = 0u, dark_rim = 0u, light_rim = 0u, light = 0u;
    std::filesystem::path shot;
    for (const auto &entry : std::filesystem::directory_iterator(folder, ignored)) {
        if (entry.path().extension() == ".png") shot = entry.path();
    }
    bool read = !shot.empty();
    SDL_Surface *loaded = read ? SDL_LoadPNG(shot.string().c_str()) : nullptr;
    SDL_Surface *bgra = loaded != nullptr
        ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_BGRA32) : nullptr;
    if (loaded != nullptr) SDL_DestroySurface(loaded);
    read = read && bgra != nullptr && bgra->w == 320 && bgra->h == 240;
    if (read) {
        const auto *row = static_cast<const uint8_t *>(bgra->pixels) + 120u * bgra->pitch;
        dark = row[80u * 4u];
        dark_rim = row[159u * 4u];
        light_rim = row[160u * 4u];
        light = row[240u * 4u];
    }
    if (bgra != nullptr) SDL_DestroySurface(bgra);
    std::filesystem::remove_all(folder, ignored);
    passed = passed && read;
    const auto within1 = [](unsigned value, unsigned want) { return value + 1u >= want && value <= want + 1u; };
    // An inverting ramp swaps which side is dark; the rims still overshoot outwards.
    const unsigned low = ramp ? 191u : 64u, high = ramp ? 63u : 192u;
    passed &= within1(dark, low) && within1(light, high);
    if (ramp) passed &= dark_rim > low + 8u && light_rim + 8u < high;
    else passed &= dark_rim + 8u < low && light_rim > high + 8u;
    std::fprintf(passed ? stdout : stderr, "%s sharpen ramp=%d step %u|%u -> %u|%u\n",
        passed ? "PASS" : "FAIL", ramp, dark, light, dark_rim, light_rim);
    return passed;
}

// A shape change rebuilds the main textures and, with a ramp on, the gamma
// pass that PRESENT draws into; a shape of the same main size rebuilds nothing.
static RecompD3dPresenterError submitShape(RecompD3dPresenter *presenter,
    bool widescreen, uint32_t aspect_w, uint32_t aspect_h)
{
    RecompD3dPresenterCommand command{};
    command.type = RECOMP_D3D_PRESENTER_COMMAND_SHAPE;
    command.data.shape = {widescreen, aspect_w, aspect_h};
    return recomp_d3d_presenter_submit(presenter, &command);
}

static bool testShapeChange(const char *scale)
{
    setenv("RECOMP_D3D_SCALE", scale, 1);
    RecompD3dPresenter *presenter = nullptr;
    const bool created = expect("create for shape", recomp_d3d_presenter_create(&kTestConfig, &presenter));
    unsetenv("RECOMP_D3D_SCALE");
    if (!created) return false;
    RecompD3dPresenterCommand gamma{};
    gamma.type = RECOMP_D3D_PRESENTER_COMMAND_GAMMA;
    for (unsigned i = 0u; i < 256u; ++i) {
        for (unsigned channel = 0u; channel < 3u; ++channel) {
            gamma.data.gamma[channel][i] = static_cast<uint8_t>(255u - i);
        }
    }
    bool passed = expect("shape gamma", recomp_d3d_presenter_submit(presenter, &gamma));
    passed &= expect("shape tick 4:3", tick(presenter, 1u));
    passed &= expect("shape 16:9", submitShape(presenter, true, 16u, 9u));
    passed &= expect("shape tick 16:9", tick(presenter, 2u));
    passed &= expect("shape tick 16:9 again", tick(presenter, 3u));
    passed &= expect("shape 16:9 unchanged", submitShape(presenter, true, 16u, 9u));
    passed &= expect("shape 64:27", submitShape(presenter, true, 64u, 27u));
    passed &= expect("shape tick 64:27", tick(presenter, 4u));
    passed &= expect("shape back to 4:3", submitShape(presenter, false, 0u, 0u));
    passed &= expect("shape tick back", tick(presenter, 5u));
    passed &= expect("shape zero aspect", submitShape(presenter, true, 0u, 9u),
        RECOMP_D3D_PRESENTER_INVALID_ARGUMENT);
    passed &= expect("destroy after shape", recomp_d3d_presenter_destroy(&presenter));
    if (passed) std::printf("PASS testShapeChange scale %s\n", scale);
    return passed;
}

uint32_t presentMipLevel(uint32_t width, uint32_t height,
    uint32_t destination_width, uint32_t destination_height);

// A supersampled picture in a much smaller window blits from a mipped copy,
// with and without the gamma pass in front of it.
static bool testPresentDownscale()
{
    // The mip choice itself, which the presents below cannot observe.
    if (presentMipLevel(5120u, 3840u, 320u, 240u) != 4u || presentMipLevel(1280u, 960u, 640u, 480u) != 1u ||
        presentMipLevel(1920u, 1440u, 640u, 480u) != 1u || presentMipLevel(640u, 480u, 1280u, 960u) != 0u ||
        presentMipLevel(1000u, 480u, 640u, 480u) != 0u || presentMipLevel(640u, 480u, 0u, 0u) != 0u) {
        std::fprintf(stderr, "FAIL presentMipLevel\n");
        return false;
    }
    setenv("RECOMP_D3D_SCALE", "8", 1);
    RecompD3dPresenter *presenter = nullptr;
    const bool created = expect("create for present downscale",
        recomp_d3d_presenter_create(&kTestConfig, &presenter));
    unsetenv("RECOMP_D3D_SCALE");
    if (!created) return false;
    int count = 0;
    SDL_Window **windows = SDL_GetWindows(&count);
    bool passed = windows != nullptr && count == 1 && SDL_SetWindowSize(windows[0], 320, 240);
    if (!passed) std::fprintf(stderr, "FAIL present downscale window: %s\n", SDL_GetError());
    // A hidden window gets no swapchain image, so the blit would never run.
    if (passed) SDL_ShowWindow(windows[0]);
    SDL_free(windows);
    for (uint32_t swap = 1u; swap <= 3u && passed; ++swap)
        passed &= expect("downscale tick", tick(presenter, swap));
    RecompD3dPresenterCommand gamma{};
    gamma.type = RECOMP_D3D_PRESENTER_COMMAND_GAMMA;
    for (unsigned i = 0u; i < 256u; ++i) {
        for (unsigned channel = 0u; channel < 3u; ++channel) {
            gamma.data.gamma[channel][i] = static_cast<uint8_t>(255u - i);
        }
    }
    passed = passed && expect("downscale gamma", recomp_d3d_presenter_submit(presenter, &gamma));
    for (uint32_t swap = 4u; swap <= 5u && passed; ++swap)
        passed &= expect("downscale gamma tick", tick(presenter, swap));
    passed &= expect("destroy after present downscale", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testPresentDownscale");
    }
    return passed;
}

// A draw whose offscreen target does not fit the budget is declined, as in
// D3D11, instead of landing on the visible back buffer.
static bool testBudgetDeclinesDraw()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for budget", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    constexpr uint32_t kTargetBytes = 1024u * 1024u * 4u;
    RecompD3dPresenterTarget target{};
    target.offscreen = true;
    target.no_depth = true;
    target.color.format_byte = 0x12u;
    target.color.render_target = true;
    target.color.width = target.color.height = 1024u;
    target.color.pitch = 4096u;
    bool passed = true;
    for (uint32_t i = 0u; i < 16u && passed; ++i) {
        RecompD3dPresenterCommand command = clearCommand();
        command.data.clear.target = target;
        command.data.clear.target.color.data = 0x01000000u + i * kTargetBytes;
        command.data.clear.clear_depth = false;
        passed &= expect("fill target budget", recomp_d3d_presenter_submit(presenter, &command));
    }

    struct Vertex {
        float x, y, z, rhw;
        uint32_t diffuse;
    };
    const Vertex vertices[] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0xffffffffu},
        {64.0f, 0.0f, 0.0f, 1.0f, 0xffffffffu},
        {0.0f, 64.0f, 0.0f, 1.0f, 0xffffffffu},
    };
    const uint16_t indices[] = {0, 1, 2};
    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLELIST;
    draw.index_count = draw.vertex_count = 3;
    draw.triangle_count = 1;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x044u; // D3DFVF_XYZRHW | D3DFVF_DIFFUSE
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.target = target;
    draw.target.color.data = 0x01000000u + 16u * kTargetBytes;
    passed &= expect("over-budget draw declines", recomp_d3d_presenter_submit(presenter, &draw_cmd),
        RECOMP_D3D_PRESENTER_OUT_OF_MEMORY);
    passed &= expect("destroy after budget", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testBudgetDeclinesDraw");
    }
    return passed;
}

// As in D3D11, a draw that samples the target it renders to is declined.
static bool testSampleActiveTargetDeclines()
{
    RecompD3dPresenter *presenter = nullptr;
    if (!expect("create for feedback", recomp_d3d_presenter_create(&kTestConfig, &presenter))) {
        return false;
    }
    RecompD3dPresenterTarget target{};
    target.offscreen = true;
    target.no_depth = true;
    target.color.data = 0x01000000u;
    target.color.format_byte = 0x12u;
    target.color.render_target = true;
    target.color.width = target.color.height = 64u;
    target.color.pitch = 256u;
    RecompD3dPresenterCommand clear = clearCommand();
    clear.data.clear.target = target;
    clear.data.clear.clear_depth = false;
    bool passed = expect("clear feedback target", recomp_d3d_presenter_submit(presenter, &clear));

    struct Vertex {
        float x, y, z, rhw;
        uint32_t diffuse;
        float u, v;
    };
    const Vertex vertices[] = {
        {0.0f, 0.0f, 0.0f, 1.0f, 0xffffffffu, 0.0f, 0.0f},
        {64.0f, 0.0f, 0.0f, 1.0f, 0xffffffffu, 1.0f, 0.0f},
        {0.0f, 64.0f, 0.0f, 1.0f, 0xffffffffu, 0.0f, 1.0f},
    };
    const uint16_t indices[] = {0, 1, 2};
    RecompD3dPresenterCommand draw_cmd{};
    draw_cmd.type = RECOMP_D3D_PRESENTER_COMMAND_DRAW;
    auto &draw = draw_cmd.data.draw;
    draw.primitive_type = RECOMP_D3D_PT_TRIANGLELIST;
    draw.index_count = draw.vertex_count = 3;
    draw.triangle_count = 1;
    draw.vertex_stride = sizeof(Vertex);
    draw.fvf = 0x144u; // D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1
    draw.vertex_bytes = vertices;
    draw.index_bytes = indices;
    draw.blend.color_write_mask = 15;
    draw.target = target;
    draw.has_texture = true;
    draw.texture = target.color;
    passed &= expect("feedback draw declines", recomp_d3d_presenter_submit(presenter, &draw_cmd),
        RECOMP_D3D_PRESENTER_UNSUPPORTED_COMMAND);
    passed &= expect("destroy after feedback", recomp_d3d_presenter_destroy(&presenter));
    if (passed) {
        std::puts("PASS testSampleActiveTargetDeclines");
    }
    return passed;
}

int main()
{
    // Run tests headless so no windows pop up during CI / test runs
    setenv("RECOMP_HEADLESS", "1", 1);
#ifdef _WIN32
    // GitHub's Windows runners have no Vulkan driver.
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "FAIL SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_SPIRV, nullptr)) {
        std::puts("SKIP: no Vulkan device");
        return 77;
    }
#endif
    recomp_d3d_presenter_set_immediate_present(false);

    if (!testCreateAndTicks() || !testDraw() || !testTextureBurst() || !testReflectionTexgen() || !testWater() ||
        !testWaterScene("0") || !testWaterScene("4") || !testFog() || !testMsaa() || !testClose() ||
        !testReleaseTargets() || !testReplaceQueuedTexture() || !testGamma() ||
        !testSharpen(false) || !testSharpen(true) || !testShapeChange("2") ||
        !testShapeChange("1") || !testPresentDownscale() ||
        !testBudgetDeclinesDraw() || !testSampleActiveTargetDeclines()) {
        std::fprintf(stderr, "SDL_GPU presenter tests failed!\n");
        return 1;
    }

    std::puts("All SDL_GPU presenter tests passed!");
    return 0;
}
