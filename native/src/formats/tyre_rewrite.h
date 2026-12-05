#pragma once
// EE tyre / rim vertex rewrite of KAIDO3 (FUN_0017d2b0, FUN_0017dcb0), applied in place to the decoded positions of a
// model package. Port of native/tools/tyre_rewrite.py (rewrite, tyre_mesh, rim_mesh); rules: oracle_3d_audit.md 12.2.
// The per-vertex flag array is the extended header of a sub-part (sub flag 0x10000, u32 length at +0xA0, u16 flags at
// +0xB0). Only Vertex::pos changes; the strip topology (pos_y_bits) and the normals are left as decoded.
#include "formats/car_setup.h"
#include "formats/model_pkg.h"

namespace tyre {

// Rewrites the vertices of every sub-part of mesh `mesh_list_pos` (tyre packages 2578..2581: mesh 0 = side 0, mesh 1 =
// side 1, variant 1).
void rewrite_tyre_mesh(modelpkg::Package& pkg, size_t mesh_list_pos, const carsetup::TyreParams& p, int side);

// Rim (package 2582): mesh 0 = lerp(mesh 0, mesh 1, (rim_in - 13) / 7) per vertex, then the rewrite with side 0 and
// variant 0. The result replaces the positions of mesh 0.
void rewrite_rim(modelpkg::Package& pkg, const carsetup::TyreParams& p);

}  // namespace tyre
