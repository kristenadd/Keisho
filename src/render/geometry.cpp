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
// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
//
// This header must not be removed. Keisho is licensed under the GNU General
// Public License, version 3 or later, with additional terms under section 7 of
// that licence. See LICENSE and NOTICE.
//
// The texture-header decoding reproduced here follows MAME's
// src/mame/sega/model2_v.cpp and model2rd.ipp (BSD-3-Clause, copyright-holders
// R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels).
#include "render/geometry.h"

#include "core/log.h"
#include "hw/geometrizer.h"
#include "hw/model2_machine_base.h"
#include "hw/model2_video.h"
#include "render/texture_replace.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace sm2::render {
namespace {

/// Texture header bits that select the pixel path. MAME reads bits 14 and 13
/// together as a renderer index: bit 14 chooses textured over solid and bit 13
/// chooses translucent over opaque.
constexpr u32 kHeaderTextured    = 1u << 14;
constexpr u32 kHeaderTranslucent = 1u << 13;
constexpr u32 kHeaderChecker     = 1u << 15;

}  // namespace

u32 deepest_mip_level(u32 width, u32 height)
{
    u32 smaller = std::min(width, height);
    u32 level   = 0;
    while (smaller > 2 && level < 15) {
        smaller >>= 1;
        ++level;
    }
    return level;
}

namespace {

/// describe_polygon() with the 3D palette lookup as `colour(base)`.
template <class Colour>
PolyParams describe_polygon_with(const hw::RenderPolygon& poly, const Colour& colour)
{
    PolyParams params{};

    if ((poly.direct_rgb & 0x80000000u) != 0) {
        const u32 rgb = poly.direct_rgb;
        params.colour = ((rgb >> 16) & 0xff) | (rgb & 0xff00) | ((rgb & 0xff) << 16);
        params.flags  = kFlagDirect;
        if ((poly.texheader[0] & kHeaderChecker) != 0) {
            params.flags |= kFlagChecker;
        }
        return params;
    }

    // Ten bits of colour base into the 3D half of palette RAM, kept as
    // components because shading is per pixel.
    params.colour     = colour((poly.texheader[3] >> 6) & 0x3ff);
    params.luma_base  = static_cast<u32>(poly.texheader[1] & 0xff) << 7;
    params.luma_scale = poly.luma;
    params.tex_lod    = poly.texlod;

    if ((poly.texheader[0] & kHeaderChecker) != 0) {
        params.flags |= kFlagChecker;
    }
    if ((poly.texheader[0] & kHeaderTranslucent) != 0) {
        params.flags |= kFlagTranslucent;
    }
    if ((poly.texheader[0] & kHeaderTextured) == 0) {
        return params;
    }
    params.flags |= kFlagTextured;

    // Dimensions are powers of two from 32 up, three bits each.
    params.tex_width  = 32u << (poly.texheader[0] & 0x7);
    params.tex_height = 32u << ((poly.texheader[0] >> 3) & 0x7);
    params.tex_x      = 32u * (poly.texheader[2] & 0x3f);
    params.tex_y      = 32u * ((poly.texheader[2] >> 6) & 0x1f);

    const bool mirror_x = ((poly.texheader[0] >> 8) & 1) != 0;
    const bool mirror_y = ((poly.texheader[0] >> 9) & 1) != 0;
    if (mirror_x) {
        params.flags |= kFlagMirrorX;
    }
    if (mirror_y) {
        params.flags |= kFlagMirrorY;
    }
    // Smooth wrapping and mirroring are mutually exclusive, as MAME masks them.
    if (((poly.texheader[0] >> 6) & 1) != 0 && !mirror_x) {
        params.flags |= kFlagWrapX;
    }
    if (((poly.texheader[0] >> 7) & 1) != 0 && !mirror_y) {
        params.flags |= kFlagWrapY;
    }
    if ((poly.texheader[2] & 0x1000) != 0) {
        params.flags |= kFlagSheet;
    }
    if (((poly.texheader[0] >> 12) & 1) != 0) {
        params.flags |= kFlagMicro;
    }

    params.micro_min_lod = (poly.texheader[0] >> 10) & 3;
    params.micro_x       = ((poly.texheader[2] >> 13) & 1) * 128;
    params.micro_y       = ((poly.texheader[2] >> 14) & 3) * 128;

    params.flags |= deepest_mip_level(params.tex_width, params.tex_height) << kMaxLevelShift;
    return params;
}

}  // namespace

PolyParams describe_polygon(const hw::RenderPolygon& poly, const hw::Model2Video& video)
{
    return describe_polygon_with(
        poly, [&](u32 base) { return video.polygon_colour_components(base); });
}

#ifdef SM2_ARCADE1UP
void TexelHoles::build(std::span<const u32> words, u64 texture_generation)
{
    // Two containers (a halfword each, four texels) to a word.
    constexpr usize kWords = static_cast<usize>(kColumns) * kRows * 2 / 2;
    generation = texture_generation;
    bits.assign(kWords / 16, 0);
    for (usize i = 0; i < std::min(kWords, words.size()); i += 16) {
        const usize count = std::min<usize>(16, words.size() - i);
        u32 out = 0;
        for (usize k = 0; k < count; ++k) {
            const u32 w     = words[i + k];
            const u32 pairs = w & (w >> 1);
            const u32 holes = pairs & (pairs >> 2) & 0x11111111u;
            out |= (static_cast<u32>((holes & 0xffffu) != 0)
                    | (static_cast<u32>((holes >> 16) != 0) << 1))
                << (k * 2);
        }
        bits[i / 16] = out;
    }
}

bool TexelHoles::any(u32 sheet, u32 x, u32 y, u32 width, u32 height) const
{
    // The right half of a logical sheet is the bottom half of the stored one.
    if (x < 1024 && x + width > 1024) {
        return any(sheet, x, y, 1024 - x, height)
            || any(sheet, 1024, y, x + width - 1024, height);
    }
    const u32 fold = x >= 1024 ? 1024 : 0;
    x -= fold;
    if (x + width > 1024 || y + height > 2048 || bits.empty()) {
        return true;  // off the sheet: leave it to the shader
    }
    const u32 first = x >> 1;
    const u32 last  = (x + width - 1) >> 1;
    for (u32 row = y & ~1u; row < y + height; row += 2) {
        const usize base = (static_cast<usize>(sheet) * kRows + ((row ^ fold) >> 1))
                         * (kColumns / 32);
        for (u32 word = first / 32; word <= last / 32; ++word) {
            u32 mask = ~0u;
            if (word == first / 32) mask &= ~0u << (first & 31);
            if (word == last / 32) mask &= ~0u >> (31 - (last & 31));
            if ((bits[base + word] & mask) != 0) {
                return true;
            }
        }
    }
    return false;
}

void SolidTextures::use(std::shared_ptr<const TexelHoles> holes)
{
    if (holes == m_holes) {
        return;
    }
    m_holes = std::move(holes);
    m_known.clear();
    m_last_key = ~u64{0};
}

bool SolidTextures::solid(const PolyParams& params, float near, float far)
{
    if (!m_holes || !(near > 0.0F) || !(far >= near)) {
        return false;
    }
    // The shader's level of detail (polygon.frag's fastLog2 less the bias, 128
    // to a level), rounded outwards by a sixteenth of a level: more than its
    // table and the interpolated depth can be off by.
    constexpr float kMargin = 8.0F;
    const float bias  = static_cast<float>(params.tex_lod);
    const s32 deepest = static_cast<s32>((params.flags >> kMaxLevelShift) & 0xf);
    const s32 mml_min = static_cast<s32>(std::floor(std::log2(near) * 256.0F - bias - kMargin));
    const s32 mml_max = static_cast<s32>(std::ceil(std::log2(far) * 256.0F - bias + kMargin));
    const u32 first   = static_cast<u32>(std::clamp(mml_min >> 7, 0, deepest));
    const u32 last    = static_cast<u32>(std::clamp((mml_max >> 7) + 1, 0, deepest));
    const bool micro  = (params.flags & kFlagMicro) != 0 && mml_min < 0;
    const u32  sheet = (params.flags & kFlagSheet) != 0 ? 1 : 0;
    // Everything that places a texel, in steps of 32 (128 for the microtexture).
    u64 key = 0;
    const auto field = [&key](u32 value, u32 width) { key = (key << width) | value; };
    field(params.tex_width / 32, 8);
    field(params.tex_height / 32, 8);
    field(params.tex_x / 32, 6);
    field(params.tex_y / 32, 5);
    field(sheet, 1);
    field(micro ? 1 : 0, 1);
    field(micro ? params.micro_x / 128 : 0, 1);
    field(micro ? params.micro_y / 128 : 0, 2);
    field(first, 4);
    field(last, 4);
    if (key == m_last_key) {
        return m_last_solid;
    }
    m_last_key = key;
    if (const auto known = m_known.find(key); known != m_known.end()) {
        return m_last_solid = known->second;
    }
    // Every level the shader can filter, placed as its filterLevel() does.
    bool holes = micro && m_holes->any(sheet ^ 1, params.micro_x, params.micro_y, 128, 128);
    for (u32 level = first; level <= last && !holes; ++level) {
        holes = m_holes->any(sheet ^ (level & 1), ((params.tex_x - 2048u) >> level) & 2047u,
                             ((params.tex_y - 1024u) >> level) & 1023u,
                             params.tex_width >> level, params.tex_height >> level);
    }
    m_known.emplace(key, !holes);
    return m_last_solid = !holes;
}
#endif

namespace {

/// triangulate() over `list`, with the polygon parameters from
/// `describe(poly)`, which also applies any texture replacement.
template <class Describe>
TriangulatedFrame triangulate_with(const hw::RenderList& list, const Describe& describe,
                                   bool* warned, bool blend_translucency,
                                   [[maybe_unused]] bool depth_ordered
#ifdef SM2_ARCADE1UP
                                   , SolidTextures* solid_textures = nullptr
#endif
                                   )
{
    TriangulatedFrame frame;

    // Blended polygons are held back and appended after everything else in
    // reverse, so each blends over what is behind it.
    struct Deferred {
        ScissorRect scissor;
        u32         first_vertex = 0;
        u32         vertex_count = 0;
    };
    std::vector<Vertex>   deferred_vertices;
    std::vector<Deferred> deferred;
#ifdef SM2_ARCADE1UP
    // The cabinet's fill mask is the depth buffer (each polygon's depth is its
    // place in the list), which does not depend on drawing order: polygons that
    // can discard are gathered into their own runs, drawn after the rest
    // (Poly3DPass::draw_polygons), so every run can be as long as the scissor
    // allows.
    std::vector<Vertex> alpha_vertices;
    std::vector<Batch>  alpha_batches;
    // Those whose texture turns out to have nothing to discard: a third kind,
    // drawn as opaque if the sheets are still the ones checked. Over Rev and
    // Super GT 24h flag almost every polygon translucent, and drawing them all
    // twice (pre-pass, then colour) took the cabinet's GPU 15 ms a frame.
    std::vector<Vertex> solid_vertices;
    std::vector<Batch>  solid_batches;
    if (solid_textures != nullptr) {
        frame.holes_generation = solid_textures->generation();
    }
#endif

    for (const hw::RenderPolygon& poly : list.polygons) {
        // Untextured translucent polygons draw nothing (model2rd.ipp's
        // draw_scanline_solid returns early). Textured translucent ones do
        // draw, alpha-testing each texel, so they must not be culled
        // (Virtua Fighter 2's sky).
        if ((poly.texheader[0] & kHeaderTranslucent) != 0
            && (poly.texheader[0] & kHeaderTextured) == 0) {
            ++frame.blank_polygons;
            continue;
        }
        if (poly.num_vertices < 3) {
            continue;
        }

        const ScissorRect scissor{
            poly.scissor[0], poly.scissor[1],
            static_cast<u32>(poly.scissor[2] - poly.scissor[0]),
            static_cast<u32>(poly.scissor[3] - poly.scissor[1])};
        if (scissor.width == 0 || scissor.height == 0) {
            continue;
        }

        const u32 triangles = static_cast<u32>(poly.num_vertices) - 2u;
#ifdef SM2_ARCADE1UP
        const usize pending_vertices = frame.vertices.size() + alpha_vertices.size()
                                     + solid_vertices.size();
#else
        const usize pending_vertices = frame.vertices.size();
#endif
        if (pending_vertices + deferred_vertices.size() + triangles * 3u > kMaxVertices
            || frame.polygons.size() >= kMaxPolygons) {
            if (warned != nullptr && !*warned) {
                *warned = true;
                SM2_WARN("3d: more geometry than the buffers hold (%u vertices, %u "
                         "polygons); the rest of this frame is dropped",
                         kMaxVertices, kMaxPolygons);
            }
            break;
        }

        const u32        index  = static_cast<u32>(frame.polygons.size());
        PolyParams params = describe(poly);
        const bool blended = blend_translucency && (params.flags & kFlagChecker) != 0;
        if (blended) {
            params.flags = (params.flags & ~kFlagChecker) | kFlagBlended;
        }
        frame.polygons.push_back(params);

        // The vertex ring for the fragment shader's edge walk (see PolyGeom).
        // No 1/8 on u/v: the shader's int(uv*32) carries the eighths.
        PolyGeom geom{};
        geom.num_vertices = poly.num_vertices;
        for (u32 corner = 0; corner < poly.num_vertices; ++corner) {
            const hw::PolyVertex& pv = poly.v[corner];
            const float           oz = 1.0F / (pv.p[0] + std::numeric_limits<float>::min());
            geom.x[corner]          = pv.x;
            geom.y[corner]          = pv.y;
            geom.one_over_z[corner] = oz;
            geom.u_over_z[corner]   = pv.p[1] * oz;
            geom.v_over_z[corner]   = pv.p[2] * oz;
        }
        frame.geometry.push_back(geom);

        // A fan. The clipper produces convex polygons, so fanning from the
        // first vertex cannot fold over itself.
        const auto emit_fan = [&](std::vector<Vertex>& out) {
            const auto emit = [&](u32 corner) {
                const hw::PolyVertex& v = poly.v[corner];
                out.push_back(Vertex{v.x, v.y, v.p[1], v.p[2], v.p[0], index});
            };
            for (u32 corner = 1; corner + 1 < poly.num_vertices; ++corner) {
                emit(0);
                emit(corner);
                emit(corner + 1);
            }
        };

        if (blended) {
            const u32 first = static_cast<u32>(deferred_vertices.size());
            emit_fan(deferred_vertices);
            deferred.push_back(
                Deferred{scissor, first, static_cast<u32>(deferred_vertices.size()) - first});
            ++frame.drawn_polygons;
            continue;
        }

        const bool can_early = (params.flags & (kFlagChecker | kFlagTranslucent)) == 0;
#ifdef SM2_ARCADE1UP
        if (depth_ordered) {
        // Alternating opaque and discarding runs in list order cost the
        // cabinet's Mali driver ~400 draws and ~170 program switches a frame in
        // Daytona USA. With the depth-buffer fill mask, drawing order does not
        // matter, so the two kinds go to separate run lists.
        bool solid = false;
        if (!can_early && solid_textures != nullptr && params.replace == 0
            && (params.flags & (kFlagChecker | kFlagTextured)) == kFlagTextured) {
            float near = poly.v[0].p[0];
            float far  = near;
            for (u32 corner = 1; corner < poly.num_vertices; ++corner) {
                near = std::min(near, poly.v[corner].p[0]);
                far  = std::max(far, poly.v[corner].p[0]);
            }
            solid = solid_textures->solid(params, near, far);
        }
        if (solid) {
            frame.solid_polygons.push_back(index);
        }
        std::vector<Vertex>& out_vertices = can_early ? frame.vertices
                                          : solid     ? solid_vertices
                                                      : alpha_vertices;
        std::vector<Batch>&  out_batches  = can_early ? frame.batches
                                          : solid     ? solid_batches
                                                      : alpha_batches;
        if (out_batches.empty() || out_batches.back().scissor.x != scissor.x
            || out_batches.back().scissor.y != scissor.y
            || out_batches.back().scissor.width != scissor.width
            || out_batches.back().scissor.height != scissor.height) {
            out_batches.push_back(
                Batch{scissor, static_cast<u32>(out_vertices.size()), 0, can_early, false, solid});
        }
        emit_fan(out_vertices);
        out_batches.back().vertex_count =
            static_cast<u32>(out_vertices.size()) - out_batches.back().first_vertex;
        ++frame.drawn_polygons;
        continue;
        }
#endif

        // A new batch starts on a scissor or can_early change, so batches stay
        // in list order for the order-based fill mask.
        if (frame.batches.empty() || frame.batches.back().scissor.x != scissor.x
            || frame.batches.back().scissor.y != scissor.y
            || frame.batches.back().scissor.width != scissor.width
            || frame.batches.back().scissor.height != scissor.height
            || frame.batches.back().early != can_early) {
            frame.batches.push_back(
                Batch{scissor, static_cast<u32>(frame.vertices.size()), 0, can_early});
        }

        emit_fan(frame.vertices);

        frame.batches.back().vertex_count =
            static_cast<u32>(frame.vertices.size()) - frame.batches.back().first_vertex;
        ++frame.drawn_polygons;
    }

#ifdef SM2_ARCADE1UP
    // Opaque runs, then the solid ones, then the runs that can discard, then
    // the blended ones.
    const auto append = [&frame](const std::vector<Vertex>& vertices,
                                 const std::vector<Batch>&  batches) {
        const u32 base = static_cast<u32>(frame.vertices.size());
        frame.vertices.insert(frame.vertices.end(), vertices.begin(), vertices.end());
        for (Batch batch : batches) {
            batch.first_vertex += base;
            frame.batches.push_back(batch);
        }
    };
    append(solid_vertices, solid_batches);
    append(alpha_vertices, alpha_batches);
#endif
    for (auto it = deferred.rbegin(); it != deferred.rend(); ++it) {
        const ScissorRect& scissor = it->scissor;
        if (frame.batches.empty() || !frame.batches.back().blended
            || frame.batches.back().scissor.x != scissor.x
            || frame.batches.back().scissor.y != scissor.y
            || frame.batches.back().scissor.width != scissor.width
            || frame.batches.back().scissor.height != scissor.height) {
            frame.batches.push_back(
                Batch{scissor, static_cast<u32>(frame.vertices.size()), 0, false, true});
        }
        const auto first = deferred_vertices.begin() + static_cast<std::ptrdiff_t>(it->first_vertex);
        frame.vertices.insert(frame.vertices.end(), first,
                              first + static_cast<std::ptrdiff_t>(it->vertex_count));
        frame.batches.back().vertex_count += it->vertex_count;
    }

    return frame;
}

}  // namespace

TriangulatedFrame triangulate(const hw::Model2MachineBase* machine,
                              const hw::Model2Video&       video,
                              bool*                        warned,
                              TextureReplacements*         replacements,
                              bool                         blend_translucency,
                              bool                         depth_ordered)
{
    if (machine == nullptr) {
        return TriangulatedFrame{};
    }
    if (replacements != nullptr && replacements->empty()) {
        replacements = nullptr;
    }
    if (replacements != nullptr) {
        replacements->begin_frame(*machine, video);
    }
    return triangulate_with(
        machine->render_list(),
        [&](const hw::RenderPolygon& poly) {
            PolyParams params = describe_polygon(poly, video);
            if (replacements != nullptr && (params.flags & kFlagTextured) != 0) {
                replacements->resolve(*machine, video, poly, &params);
            }
            return params;
        },
        warned, blend_translucency, depth_ordered);
}

#ifdef SM2_ARCADE1UP
TriangulatedFrame triangulate_list(const hw::RenderList&  list,
                                   std::span<const u16>   polygon_palette,
                                   bool*                  warned,
                                   bool                   blend_translucency,
                                   bool                   depth_ordered,
                                   SolidTextures*         solid)
{
    // Model2Video::polygon_colour_components over a copy of the 3D palette.
    const auto colour = [&](u32 base) -> u32 {
        const u32 entry = base & 0x3ff;
        if (entry >= polygon_palette.size()) {
            return 0;
        }
        const u16 c = polygon_palette[entry];
        return static_cast<u32>(c & 0x1f) | (static_cast<u32>((c >> 5) & 0x1f) << 8)
             | (static_cast<u32>((c >> 10) & 0x1f) << 16);
    };
    return triangulate_with(
        list, [&](const hw::RenderPolygon& poly) { return describe_polygon_with(poly, colour); },
        warned, blend_translucency, depth_ordered, solid);
}
#endif

Letterbox compute_letterbox(u32           window_width,
                            u32           window_height,
                            AspectMode    aspect,
                            ScalingMethod method,
                            PictureArea   area)
{
    const float width  = static_cast<float>(window_width) * area.width;
    const float height = static_cast<float>(window_height) * area.height;

    float target_width  = width;
    float target_height = height;

    if (aspect != AspectMode::Stretch) {
        // Fit the largest rectangle of the chosen aspect inside the window.
        const float ratio = aspect == AspectMode::SquarePixel
                                ? static_cast<float>(kNativeWidth)
                                      / static_cast<float>(kNativeHeight)
                            : aspect == AspectMode::Widescreen ? 16.0F / 9.0F
                                                               : kDisplayAspect;
        target_width  = width;
        target_height = width / ratio;
        if (target_height > height) {
            target_height = height;
            target_width  = height * ratio;
        }
    }

    // Integer snapping applies to the shaped fits only; stretch fills the
    // window.
    if (method == ScalingMethod::Integer && aspect != AspectMode::Stretch) {
        // Snap the height to a whole native multiple for clean scanlines and
        // take the width from the fitted aspect, accepting a non-integer
        // horizontal scale.
        const float fh     = static_cast<float>(kNativeHeight);
        u32         factor = static_cast<u32>(target_height / fh);
        factor             = std::max(factor, 1u);
        const float scanline_height = fh * static_cast<float>(factor);
        target_width  *= scanline_height / target_height;
        target_height  = scanline_height;
    }

    Letterbox box{};
    box.x      = static_cast<float>(window_width) * area.x + (width - target_width) * 0.5F;
    box.y      = static_cast<float>(window_height) * area.y + (height - target_height) * 0.5F;
    box.width  = target_width;
    box.height = target_height;
    return box;
}

Letterbox compute_game_rect(u32 window_width, u32 window_height, AspectMode aspect,
                            ScalingMethod method, PictureArea area)
{
    Letterbox box = compute_letterbox(window_width, window_height, aspect, method, area);
    if (aspect == AspectMode::Widescreen) {
        const float inner = box.width * static_cast<float>(kNativeWidth)
                          / static_cast<float>(frame_width(kWideColumns));
        box.x += (box.width - inner) * 0.5F;
        box.width = inner;
    }
    return box;
}

}  // namespace sm2::render
