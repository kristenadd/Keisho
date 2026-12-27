// ██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
// ██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
// █████╔╝ █████╗  ██║███████╗███████║██║   ██║
// ██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
// ██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
// ╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
//            継 承  ( k e i s h ō )
//
// A Sega Model 1, 2 & 3 arcade emulator.
// Copyright (c) 2025+ Daniel Martin (dmanlfc)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This header must not be removed. Keisho is licensed under the GNU General
// Public License, version 3 or later, with additional terms under section 7 of
// that licence. See LICENSE and NOTICE.
//
#include "render/gl/gl_poly3d_pass.h"

#include "core/log.h"
#include "hw/model2_machine_base.h"
#include "hw/model2_video.h"
#include "render/texture_replace.h"

#include "shaders/polygon_frag_early_glsl.h"
#include "shaders/polygon_frag_glsl.h"
#include "shaders/polygon_vert_glsl.h"
#include "shaders/texel_decode_comp_glsl.h"

#include <algorithm>
#include <cstring>

namespace sm2::render::gl {
namespace {

constexpr usize kLumaBytes = 0x8000;

}  // namespace

Poly3DPass::~Poly3DPass()
{
    shutdown();
}

bool Poly3DPass::init(u32 render_scale)
{
    m_render_scale = render_scale;
    m_frame_geometry.vertices.reserve(1 << 14);
    m_frame_geometry.polygons.reserve(1 << 12);
    m_tone_curve.assign(static_cast<usize>(hw::Model2Video::kToneShades)
                            * hw::Model2Video::kToneComponents,
                        0);

    return create_programs() && create_buffers();
}

void Poly3DPass::shutdown()
{
    if (m_decoded_texture != 0) {
        DeleteTextures(1, &m_decoded_texture);
        m_decoded_texture = 0;
    }
    if (m_atlas_texture != 0) {
        DeleteTextures(1, &m_atlas_texture);
        m_atlas_texture = 0;
    }
    if (m_tone_texture != 0) {
        DeleteTextures(1, &m_tone_texture);
        m_tone_texture = 0;
    }
    if (m_polygon_program != 0) {
        DeleteProgram(m_polygon_program);
        m_polygon_program = 0;
    }
    if (m_polygon_program_early != 0) {
        DeleteProgram(m_polygon_program_early);
        m_polygon_program_early = 0;
    }
#ifdef SM2_ARCADE1UP
    for (u32* program : {&m_polygon_program_solid, &m_polygon_program_alpha}) {
        if (*program != 0) {
            DeleteProgram(*program);
            *program = 0;
        }
    }
#endif
    if (m_decode_program != 0) {
        DeleteProgram(m_decode_program);
        m_decode_program = 0;
    }
    if (m_vao != 0) {
        DeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }
    if (m_polygon_push_ubo != 0) {
        DeleteBuffers(1, &m_polygon_push_ubo);
        m_polygon_push_ubo = 0;
    }
    if (m_buffer_textures[0] != 0) {
        DeleteTextures(3, m_buffer_textures);
        std::fill(std::begin(m_buffer_textures), std::end(m_buffer_textures), 0U);
    }
    destroy_persistent_buffer(&m_vertex_buffer);
    destroy_persistent_buffer(&m_polygon_buffer);
    destroy_persistent_buffer(&m_geometry_buffer);
    destroy_persistent_buffer(&m_sheets_buffer);
    destroy_persistent_buffer(&m_luma_buffer);
}

bool Poly3DPass::create_programs()
{
    GenVertexArrays(1, &m_vao);

    const std::string vertex_source =
        prepare_gl_source(shaders::kPolygonVertGlsl, active_version_directive());
    const std::string fragment_source =
        prepare_gl_source(shaders::kPolygonFragGlsl, active_version_directive());
    m_polygon_program = compile_program(vertex_source.c_str(), fragment_source.c_str());
    if (m_polygon_program == 0) {
        return false;
    }

    // GL 4.1 has no early_fragment_tests, so there the variant is the same program.
    const std::string fragment_source_early = prepare_gl_source(
        shaders::kPolygonFragEarlyGlsl, active_version_directive(),
        is_gl41() ? nullptr : "SM2_EARLY_FRAGMENT_TESTS");
    m_polygon_program_early =
        compile_program(vertex_source.c_str(), fragment_source_early.c_str());
    if (m_polygon_program_early == 0) {
        return false;
    }

#ifdef SM2_ARCADE1UP
    if (!is_gl41()) {
        const auto plain = [&](const char* source, const char* defines) {
            const std::string fragment =
                prepare_gl_source(source, active_version_directive(), defines);
            const u32 program = compile_program(vertex_source.c_str(), fragment.c_str());
            if (program != 0) {
                UniformBlockBinding(program, GetUniformBlockIndex(program, "Push"), 4);
            }
            return program;
        };
        m_polygon_program_solid = plain(shaders::kPolygonFragEarlyGlsl,
                                        "SM2_EARLY_FRAGMENT_TESTS 1\n#define SM2_PLAIN 1\n"
                                        "#define SM2_SOLID");
        m_polygon_program_alpha = plain(shaders::kPolygonFragGlsl, "SM2_PLAIN");
        if (!depth_ordered()) {
            SM2_WARN("gl: no cabinet 3D programs; the 3D keeps the stencil fill mask");
        }
    }
#endif

    // polygon.vert's Push block is at binding 4 under SM2_TARGET_GL.
    const u32 polygon_block = GetUniformBlockIndex(m_polygon_program, "Push");
    UniformBlockBinding(m_polygon_program, polygon_block, 4);
    const u32 polygon_block_early = GetUniformBlockIndex(m_polygon_program_early, "Push");
    UniformBlockBinding(m_polygon_program_early, polygon_block_early, 4);
    GenBuffers(1, &m_polygon_push_ubo);
    BindBuffer(GL_UNIFORM_BUFFER, m_polygon_push_ubo);
    // vec2 invRaster + uint renderScale + uint textureQuality = 16 bytes (std140).
    BufferData(GL_UNIFORM_BUFFER, 16, nullptr, GL_DYNAMIC_DRAW);

    if (is_gl41()) {
        return true;  // decoded on the CPU
    }
    const std::string decode_source =
        prepare_gl_source(shaders::kTexelDecodeCompGlsl, active_version_directive());
    m_decode_program = compile_compute_program(decode_source.c_str());
    if (m_decode_program == 0) {
        return false;
    }

    return true;
}

bool Poly3DPass::create_buffers()
{
    m_vertex_buffer =
        create_persistent_buffer(static_cast<usize>(render::kMaxVertices) * sizeof(render::Vertex),
                                 GL_ARRAY_BUFFER);
    const bool gl41   = is_gl41();
    const u32  target = gl41 ? GL_TEXTURE_BUFFER : GL_SHADER_STORAGE_BUFFER;
    m_polygon_buffer = create_persistent_buffer(
        static_cast<usize>(render::kMaxPolygons) * sizeof(render::PolyParams), target);
    m_geometry_buffer = create_persistent_buffer(
        static_cast<usize>(render::kMaxPolygons) * sizeof(render::PolyGeom), target);
    if (!gl41) {
        m_sheets_buffer =
            create_persistent_buffer(static_cast<usize>(kSheetWords) * 2 * sizeof(u32),
                                     GL_SHADER_STORAGE_BUFFER);
    }
    m_luma_buffer = create_persistent_buffer(kLumaBytes, target);

    if (gl41) {
        s32 max_texels = 0;
        GetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &max_texels);
        const usize needed = m_geometry_buffer.size / 16;
        if (static_cast<usize>(max_texels) < needed) {
            SM2_ERROR("gl: GL_MAX_TEXTURE_BUFFER_SIZE %d is below the %zu texels the 3D pass "
                      "needs", max_texels, needed);
            return false;
        }
        // Units 6..8, matching polygon.frag's SM2_GL41 samplers.
        const u32    buffers[3] = {m_luma_buffer.handle, m_polygon_buffer.handle,
                                   m_geometry_buffer.handle};
        const GLenum formats[3] = {GL_R32UI, GL_RGBA32UI, GL_RGBA32UI};
        GenTextures(3, m_buffer_textures);
        for (u32 i = 0; i < 3; ++i) {
            BindTexture(GL_TEXTURE_BUFFER, m_buffer_textures[i]);
            TexBuffer(GL_TEXTURE_BUFFER, formats[i], buffers[i]);
        }
        BindTexture(GL_TEXTURE_BUFFER, 0);
    }

    GenTextures(1, &m_decoded_texture);
    BindTexture(GL_TEXTURE_2D_ARRAY, m_decoded_texture);
#ifdef SM2_ARCADE1UP
    // A pixel to a pair of texels and their neighbours: texel_decode.comp.
    if (!gl41) {
        TexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_R32UI, static_cast<GLsizei>(kDecodedWidth),
                     static_cast<GLsizei>(kDecodedHeight * 2), 2);
    } else
#endif
    TexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8UI, static_cast<GLsizei>(kDecodedWidth),
                static_cast<GLsizei>(kDecodedHeight), 2);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    m_tone_texture = create_tone_texture(hw::Model2Video::kToneShades,
                                        hw::Model2Video::kToneComponents);

    // 1x1 placeholder until custom textures are loaded; never sampled.
    GenTextures(1, &m_atlas_texture);
    BindTexture(GL_TEXTURE_2D_ARRAY, m_atlas_texture);
    TexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 1, 1, 1);

    return m_vertex_buffer.handle != 0 && m_polygon_buffer.handle != 0
        && m_geometry_buffer.handle != 0
        && (gl41 || m_sheets_buffer.handle != 0) && m_luma_buffer.handle != 0
        && m_decoded_texture != 0 && m_tone_texture != 0;
}

void Poly3DPass::refresh_machine_data(const hw::Model2MachineBase& machine,
                                      const hw::Model2Video&       video)
{
    if (m_texture_generation != machine.texture_generation()) {
#ifdef SM2_ARCADE1UP
        // Only the copy needs the machine: it is all that happens before
        // main.cpp starts the next frame. The upload and the GPU decode wait
        // for draw_polygons(). The attract loop reloads textures in bursts of
        // dozens a second, which cost the cabinet whole frames done here.
        if (!is_gl41()) {
            m_texture_words.resize(static_cast<usize>(kSheetWords) * 2);
            for (int sheet = 0; sheet < 2; ++sheet) {
                const std::span<const u32> source = machine.texture_ram(sheet);
                const usize count = std::min<usize>(kSheetWords, source.size());
                u32* out = m_texture_words.data() + static_cast<usize>(sheet) * kSheetWords;
                std::memcpy(out, source.data(), count * sizeof(u32));
                std::fill(out + count, out + kSheetWords, 0u);
            }
            m_texture_upload_pending = true;
            m_texture_age            = 0;
            m_texture_generation     = machine.texture_generation();
        }
    }
    if (m_texture_generation != machine.texture_generation()) {
#endif
        // Only the low half of each two-megabyte window is addressable by the
        // texel arithmetic, as in the Vulkan pass.
        std::vector<u32> words(static_cast<usize>(kSheetWords) * 2, 0);
        for (int sheet = 0; sheet < 2; ++sheet) {
            const std::span<const u32> source = machine.texture_ram(sheet);
            const usize count = std::min<usize>(kSheetWords, source.size());
            std::memcpy(words.data() + static_cast<usize>(sheet) * kSheetWords, source.data(),
                        count * sizeof(u32));
        }
        if (is_gl41()) {
            decode_textures_cpu(words);
        } else {
            m_sheets_buffer.write(words.data(), words.size() * sizeof(u32));
            decode_textures();
        }
        m_texture_generation = machine.texture_generation();
    }

    if (m_table_generation == machine.table_generation()) {
        return;
    }
    m_table_generation = machine.table_generation();

    const std::span<const u8> luma = machine.luma_ram();
    m_luma_buffer.write(luma.data(), std::min(kLumaBytes, luma.size()));

    video.build_tone_curve(m_tone_curve);
    BindTexture(GL_TEXTURE_2D, m_tone_texture);
    TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                 static_cast<GLsizei>(hw::Model2Video::kToneShades),
                 static_cast<GLsizei>(hw::Model2Video::kToneComponents), GL_RGBA,
                 GL_UNSIGNED_BYTE, m_tone_curve.data());
}

void Poly3DPass::decode_textures()
{
    UseProgram(m_decode_program);
    BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_sheets_buffer.handle);
#ifdef SM2_ARCADE1UP
    BindImageTexture(1, m_decoded_texture, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R32UI);
    constexpr u32 kRows = kDecodedHeight * 2;
#else
    BindImageTexture(1, m_decoded_texture, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA8UI);
    constexpr u32 kRows = kDecodedHeight;
#endif

    const u32 groups_x = (kDecodedWidth + kGlComputeGroup - 1) / kGlComputeGroup;
    const u32 groups_y = (kRows + kGlComputeGroup - 1) / kGlComputeGroup;
    DispatchCompute(groups_x, groups_y, 2);

    // The polygon pass samples this image next.
    MemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
}

void Poly3DPass::decode_textures_cpu(const std::vector<u32>& words)
{
    // texel_decode.comp, one RGBA8UI pixel per 2x2 texel container.
    constexpr usize kContainers = static_cast<usize>(kDecodedWidth) * kDecodedHeight;
    std::vector<u8> decoded(kContainers * 2 * 4);
    u8* out = decoded.data();
    for (usize layer = 0; layer < 2; ++layer) {
        for (usize offset = 0; offset < kContainers; ++offset, out += 4) {
            const usize index = offset >> 1;
            const u32   word  = index < kSheetWords ? words[layer * kSheetWords + index] : 0;
            const u32   half  = (offset & 1) != 0 ? (word >> 16) : (word & 0xffff);
            const u32   even  = (half >> 8) & 0xff;
            const u32   odd   = half & 0xff;
            out[0] = static_cast<u8>(even >> 4);
            out[1] = static_cast<u8>(even & 0xf);
            out[2] = static_cast<u8>(odd >> 4);
            out[3] = static_cast<u8>(odd & 0xf);
        }
    }
    BindTexture(GL_TEXTURE_2D_ARRAY, m_decoded_texture);
    TexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, static_cast<GLsizei>(kDecodedWidth),
                  static_cast<GLsizei>(kDecodedHeight), 2, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE,
                  decoded.data());
}

void Poly3DPass::sync_replacements()
{
    const bool wanted = m_replacements != nullptr && !m_replacements->empty()
                     && m_replacements->layer_count() != 0;
    const u64 generation = wanted ? m_replacements->generation() : 0;
    if (generation == m_atlas_generation) {
        return;
    }
    m_atlas_generation = generation;

    bool have_pixels = generation != 0;
    for (u32 layer = 0; have_pixels && layer < m_replacements->layer_count(); ++layer) {
        have_pixels = !m_replacements->layer_pixels(layer).empty();
    }

    DeleteTextures(1, &m_atlas_texture);
    GenTextures(1, &m_atlas_texture);
    BindTexture(GL_TEXTURE_2D_ARRAY, m_atlas_texture);
    m_atlas_live = have_pixels;
    if (!have_pixels) {
        TexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 1, 1, 1);
        return;
    }

    const auto size   = static_cast<GLsizei>(kReplacementLayerSize);
    const u32  layers = m_replacements->layer_count();
    TexStorage3D(GL_TEXTURE_2D_ARRAY, static_cast<GLsizei>(TextureReplacements::mip_levels()),
                 GL_RGBA8, size, size, static_cast<GLsizei>(layers));
    for (u32 layer = 0; layer < layers; ++layer) {
        TexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(layer), size, size, 1,
                      GL_RGBA, GL_UNSIGNED_BYTE, m_replacements->layer_pixels(layer).data());
    }
    GenerateMipmap(GL_TEXTURE_2D_ARRAY);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    TexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_replacements->release_pixels();
}

void Poly3DPass::build(const hw::Model2MachineBase* machine, const hw::Model2Video& video)
{
    if (machine != nullptr) {
        refresh_machine_data(*machine, video);
    }

    sync_replacements();

#ifdef SM2_ARCADE1UP
    // A pipelined machine's list was triangulated on the geometry worker when
    // it was built; take that frame if it is the one being shown.
    bool pretriangulated = false;
    if (machine != nullptr && machine->pipelined_3d() && !m_atlas_live) {
        m_pre->blend.store(m_blend_translucency, std::memory_order_relaxed);
        m_pre->depth_ordered.store(depth_ordered(), std::memory_order_relaxed);
        if (!machine->has_geometry_consumer()) {
            machine->set_geometry_consumer(
                [pre = m_pre](const hw::RenderList& list, std::span<const u16> palette, u64 job) {
                    const usize slot = static_cast<usize>(job & 1);
                    pre->job[slot].store(~u64{0}, std::memory_order_relaxed);
                    {
                        std::lock_guard<std::mutex> lock(pre->holes_mutex);
                        pre->solid.use(pre->holes);
                    }
                    pre->frames[slot] = render::triangulate_list(
                        list, palette, &pre->warned, pre->blend.load(std::memory_order_relaxed),
                        pre->depth_ordered.load(std::memory_order_relaxed), &pre->solid);
                    pre->job[slot].store(job, std::memory_order_release);
                });
        }
        const u64   shown = machine->shown_geometry_job();
        const usize slot  = static_cast<usize>(shown & 1);
        if (m_pre->job[slot].load(std::memory_order_acquire) == shown) {
            std::swap(m_frame_geometry, m_pre->frames[slot]);
            m_pre->job[slot].store(~u64{0}, std::memory_order_relaxed);
            pretriangulated = true;
            // Solid runs are opaque ones, unless the sheets have changed since
            // they were checked: then the alpha test decides, as ever.
            if (m_frame_geometry.holes_generation == m_texture_generation) {
                for (render::Batch& batch : m_frame_geometry.batches) {
                    batch.early = batch.early || batch.solid;
                }
                for (const u32 index : m_frame_geometry.solid_polygons) {
                    m_frame_geometry.polygons[index].flags &= ~render::kFlagTranslucent;
                }
            }
        }
    }
    if (!pretriangulated) {
        m_frame_geometry = render::triangulate(machine, video, &m_capacity_warned,
                                               m_atlas_live ? m_replacements : nullptr,
                                               m_blend_translucency,
                                               depth_ordered());
    }
#else
    m_frame_geometry = render::triangulate(machine, video, &m_capacity_warned,
                                           m_atlas_live ? m_replacements : nullptr,
                                           m_blend_translucency);
#endif

    m_vertex_count = static_cast<u32>(m_frame_geometry.vertices.size());
#ifdef SM2_ARCADE1UP
    // Uploaded in draw_polygons(), after main.cpp has started emulating the
    // next frame: this reads only m_frame_geometry, and the cabinet's driver
    // spends real CPU time on vertex uploads.
    m_upload_pending = true;
}

// Finds the transparent texels of new sheets for the geometry worker, on the GL
// thread beside the emulation. Only once the sheets have settled: the attract
// loops reload them many times a second, and the scan takes a few milliseconds.
void Poly3DPass::refresh_holes()
{
    constexpr u32 kSettledFrames = 4;
    if (m_holes_generation == m_texture_generation || m_texture_words.empty()
        || ++m_texture_age < kSettledFrames) {
        return;
    }
    auto holes = std::make_shared<render::TexelHoles>();
    holes->build(m_texture_words, m_texture_generation);
    m_holes_generation = m_texture_generation;
    std::lock_guard<std::mutex> lock(m_pre->holes_mutex);
    m_pre->holes = std::move(holes);
}

void Poly3DPass::upload_geometry()
{
    m_upload_pending = false;
    if (m_vertex_count != 0) {
        m_vertex_buffer.write(m_frame_geometry.vertices.data(),
                              static_cast<usize>(m_vertex_count) * sizeof(render::Vertex));
        m_polygon_buffer.write(m_frame_geometry.polygons.data(),
                               m_frame_geometry.polygons.size() * sizeof(render::PolyParams));
        // No geometry buffer: the cabinet's polygon.frag does not walk the ring.
    }
#else
    if (m_vertex_count != 0) {
        m_vertex_buffer.write(m_frame_geometry.vertices.data(),
                              static_cast<usize>(m_vertex_count) * sizeof(render::Vertex));
        m_polygon_buffer.write(m_frame_geometry.polygons.data(),
                               m_frame_geometry.polygons.size() * sizeof(render::PolyParams));
        m_geometry_buffer.write(m_frame_geometry.geometry.data(),
                                m_frame_geometry.geometry.size() * sizeof(render::PolyGeom));
    }
#endif
}

void Poly3DPass::draw_polygons()
{
#ifdef SM2_ARCADE1UP
    if (m_texture_upload_pending) {
        m_texture_upload_pending = false;
        m_sheets_buffer.write(m_texture_words.data(), m_texture_words.size() * sizeof(u32));
        decode_textures();
    }
    refresh_holes();
#endif
    // Runs between draw_below() and draw_above(), blending straight onto the
    // below-tilemap already in the framebuffer, so colour is not cleared.
    ClearStencil(0);
    DepthMask(GL_TRUE);
    Clear(GL_STENCIL_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (m_vertex_count == 0) {
        return;
    }
#ifdef SM2_ARCADE1UP
    if (m_upload_pending) {
        upload_geometry();
    }
#endif

    // polygon.{vert,frag}'s shared Push block under std140.
    struct PushBlock {
        float inv_raster[2];
        u32   render_scale;
        u32   texture_quality;  ///< 0 = faithful; else anisotropic tap ceiling
    } push{};
    push.inv_raster[0]   = 1.0F / static_cast<float>(m_width);
    push.inv_raster[1]   = 1.0F / static_cast<float>(kHeight);
    push.render_scale    = m_render_scale;
    push.texture_quality = m_texture_quality;
    BindBuffer(GL_UNIFORM_BUFFER, m_polygon_push_ubo);
    BufferSubData(GL_UNIFORM_BUFFER, 0, static_cast<GLsizeiptr>(sizeof(push)), &push);
    BindBufferBase(GL_UNIFORM_BUFFER, 4, m_polygon_push_ubo);

#ifdef SM2_ARCADE1UP
    const bool ordered = depth_ordered();
#else
    constexpr bool ordered = false;
#endif
    if (!ordered) {
        // The fill mask: polygons arrive nearest first, and a fragment draws only
        // where nothing has drawn yet, claiming the pixel when it does.
        Enable(GL_STENCIL_TEST);
        StencilFunc(GL_EQUAL, 0, 0xff);
        StencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        StencilMask(0xff);

        // Everything but the blended pass keeps the fill mask; with blending on it
        // also records its draw order as depth for that pass to test.
        if (m_blend_translucency) {
            Enable(GL_DEPTH_TEST);
            DepthFunc(GL_ALWAYS);
        }
    }

    // Premultiplied over, as in the Vulkan polygon blend state.
    Enable(GL_BLEND);
    BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    // Units and bindings match polygon.frag's layout qualifiers; on GL 4.1
    // compile_program() sets the sampler units with glUniform1i instead.
    ActiveTexture(GL_TEXTURE0);
    BindTexture(GL_TEXTURE_2D_ARRAY, m_decoded_texture);
    ActiveTexture(GL_TEXTURE4);
    BindTexture(GL_TEXTURE_2D_ARRAY, m_atlas_texture);
    ActiveTexture(GL_TEXTURE2);
    BindTexture(GL_TEXTURE_2D, m_tone_texture);
    if (is_gl41()) {
        for (u32 i = 0; i < 3; ++i) {
            ActiveTexture(GL_TEXTURE6 + i);
            BindTexture(GL_TEXTURE_BUFFER, m_buffer_textures[i]);
        }
    } else {
        BindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_luma_buffer.handle);
        BindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_polygon_buffer.handle);
        BindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, m_geometry_buffer.handle);
    }

    BindVertexArray(m_vao);
    BindBuffer(GL_ARRAY_BUFFER, m_vertex_buffer.handle);
    VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(render::Vertex),
                       reinterpret_cast<void*>(offsetof(render::Vertex, x)));
    VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(render::Vertex),
                       reinterpret_cast<void*>(offsetof(render::Vertex, u)));
    VertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(render::Vertex),
                       reinterpret_cast<void*>(offsetof(render::Vertex, depth)));
    VertexAttribIPointer(3, 1, GL_UNSIGNED_INT, sizeof(render::Vertex),
                        reinterpret_cast<void*>(offsetof(render::Vertex, polygon)));
    EnableVertexAttribArray(0);
    EnableVertexAttribArray(1);
    EnableVertexAttribArray(2);
    EnableVertexAttribArray(3);

#ifdef SM2_ARCADE1UP
    if (ordered) {
        draw_depth_ordered();
        return;
    }
#endif

    // Bindings are global, shared by both programs; only UseProgram switches.
    u32  bound   = 0;
    bool blended = false;
    for (const render::Batch& batch : m_frame_geometry.batches) {
        if (batch.vertex_count == 0) {
            continue;
        }
        if (batch.blended && !blended) {
            blended = true;
            DepthFunc(GL_LESS);
            DepthMask(GL_FALSE);
            Disable(GL_STENCIL_TEST);
        }
        const u32 wanted = batch.early ? m_polygon_program_early : m_polygon_program;
        if (wanted != bound) {
            UseProgram(wanted);
            bound = wanted;
        }
        // Native-pixel window scaled to the N*native target; identity at N=1.
        const GLint n = static_cast<GLint>(m_render_scale);
        Scissor(batch.scissor.x * n, batch.scissor.y * n,
               static_cast<GLsizei>(batch.scissor.width * m_render_scale),
               static_cast<GLsizei>(batch.scissor.height * m_render_scale));
        DrawArrays(GL_TRIANGLES, static_cast<GLint>(batch.first_vertex),
                  static_cast<GLsizei>(batch.vertex_count));
    }

    Disable(GL_STENCIL_TEST);
    Disable(GL_DEPTH_TEST);
    DepthMask(GL_TRUE);
}

#ifdef SM2_ARCADE1UP
// The cabinet's fill mask, in the depth buffer rather than the stencil. A
// polygon's depth is its place in the list (polygon.vert), so "the first
// polygon to keep a pixel has it" is a LESS depth test, whatever the drawing
// order: opaque runs draw with early fragment tests (the Mali GPU then skips
// every covered pixel), then the runs that can discard, which write their depth
// only where they keep the pixel. triangulate() orders the runs opaque,
// discarding, blended. A few program switches a frame instead of hundreds.
void Poly3DPass::draw_depth_ordered()
{
    const std::vector<render::Batch>& batches = m_frame_geometry.batches;
    const usize                       count   = batches.size();
    const auto draw = [&](const render::Batch& batch) {
        if (batch.vertex_count == 0) {
            return;
        }
        const GLint n = static_cast<GLint>(m_render_scale);
        Scissor(batch.scissor.x * n, batch.scissor.y * n,
               static_cast<GLsizei>(batch.scissor.width * m_render_scale),
               static_cast<GLsizei>(batch.scissor.height * m_render_scale));
        DrawArrays(GL_TRIANGLES, static_cast<GLint>(batch.first_vertex),
                  static_cast<GLsizei>(batch.vertex_count));
    };

    Disable(GL_STENCIL_TEST);
    Enable(GL_DEPTH_TEST);
    DepthFunc(GL_LESS);
    DepthMask(GL_TRUE);
    // Every fragment but the blended pass's has alpha 1, so the over blend is
    // a plain write: off, which lets the Mali GPU kill hidden fragments early.
    Disable(GL_BLEND);

    // The cut-down programs have no texture enhancements.
    const bool plain          = !m_atlas_live && m_texture_quality <= 1;
    const u32  opaque_program = plain ? m_polygon_program_solid : m_polygon_program_early;
    const u32  alpha_program  = plain ? m_polygon_program_alpha : m_polygon_program;

    usize index = 0;
    if (index < count && batches[index].early) {
        UseProgram(opaque_program);
        for (; index < count && batches[index].early; ++index) {
            draw(batches[index]);
        }
    }

    if (index < count) {
        UseProgram(alpha_program);
        for (; index < count && !batches[index].blended; ++index) {
            draw(batches[index]);
        }
    }

    if (index < count) {
        // Blended: over whatever won the pixel, tested against its place.
        Enable(GL_BLEND);
        DepthMask(GL_FALSE);
        for (; index < count; ++index) {
            draw(batches[index]);
        }
    }

    Disable(GL_DEPTH_TEST);
    DepthMask(GL_TRUE);
}
#endif

}  // namespace sm2::render::gl
