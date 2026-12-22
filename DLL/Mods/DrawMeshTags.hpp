#pragma once

// All interceptors MUST classify meshes through these helpers and compare CRCs through StageMatches /
// StageMatchesAny; never inline the raw stride/prim numbers or call D3D::CRCForTexture directly. The CRC
// tag values live in namespace D3D::Crc (see D3D.hpp).
//
// Priority ladder (for reference; higher number runs later and wins ReplaceTexture):
//   -10  CustomHighwayColorsMod  (highway textures; runs before note cluster)
//    20  ExtendedRangeNotes      (Custom/ER note heads, tails, stems)
//    30  TwitchNotes             (remove / transparent / solid overlay)
//    40  RainbowNotes            (Rainbow heads, tails, stems; wins over Twitch and ER)

#include <initializer_list>
#include "../Framework/DrawRegistry.hpp"
#include "ExtendedRangeMode.hpp"
#include "../D3D/D3DHelper.hpp"
#include "../D3D/D3D.hpp"

namespace DrawMesh {

    // Unified note-cluster priority stack: Rainbow > Twitch > Custom/ER.
    inline constexpr int kPriorityExtendedRangeNotes = 20;
    inline constexpr int kPriorityTwitchNotes = 30;
    inline constexpr int kPriorityRainbowNotes = 40;

    // --- Mesh geometry constants ---
    // Vertex strides that identify note geometry; use these instead of raw literals.
    inline constexpr DWORD kNoteStemStride = 32;
    inline constexpr DWORD kNoteTailStride = 12;

    // --- Note geometry classifiers ---

    inline bool IsNoteHead(const Framework::DrawContext& ctx) {
        return IsToBeRemoved(sevenstring, ctx.mesh) || IsExtraRemoved(noteModifiers, ctx.thicc);
    }

    // Primary note-head mesh where stage 1 holds the game's note color ramp.
    inline bool IsPrimaryNoteHead(const Framework::DrawContext& ctx) {
        return ctx.mesh == Mesh{ 36, 40, 76 };
    }

    // Note stem, accent, bend indicator, or slide indicator.
    inline bool IsNoteStemOrAccent(const Framework::DrawContext& ctx) {
        return (ctx.mesh.Stride == kNoteStemStride && ctx.mesh.PrimCount == 2 && ctx.mesh.NumVertices == 4) ||
               (ctx.mesh.Stride == kNoteStemStride && ctx.mesh.PrimCount == 4 && ctx.mesh.NumVertices == 6);
    }

    inline bool IsNoteTail(const Framework::DrawContext& ctx) {
        return ctx.mesh.Stride == kNoteTailStride;
    }

    // --- CRC helpers ---
    // Query the stage CRC through ctx and compare against tag values from D3D::Crc.

    inline bool StageMatches(Framework::DrawContext& ctx, DWORD stage, DWORD tagCrc) {
        auto stageCrc = ctx.StageCRC(stage);
        return stageCrc.has_value() && *stageCrc == tagCrc;
    }

    inline bool StageMatchesAny(Framework::DrawContext& ctx, DWORD stage, std::initializer_list<DWORD> tagCrcs) {
        auto stageCrc = ctx.StageCRC(stage);
        if (!stageCrc.has_value()) return false;
        for (DWORD tag : tagCrcs) {
            if (*stageCrc == tag) return true;
        }
        return false;
    }

    inline bool IsNoteStemCrc(Framework::DrawContext& ctx) {
        return StageMatchesAny(ctx, 1, { D3D::Crc::StemsAccents, D3D::Crc::BendSlideIndicators });
    }
}
