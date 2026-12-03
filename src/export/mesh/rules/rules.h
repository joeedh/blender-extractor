#pragma once

/** \file
 * Rules: changes in meaning that the file's schema does not show. Each one is a small
 * function, checked against Blender 5.3 (the oracle) and unit-tested in
 * tests/test_export_mesh.cc.
 */

#include "export/mesh/model.h"

namespace bx::mesh::rules {

/** A 0..255 byte weight (legacy crease and bevel weight) as 0..1, with float division. */
inline float byte_to_unit(int b)
{
  return float(b) / 255.0f;
}

/**
 * Face offsets from legacy `MPoly.loopstart`/`totloop`.
 *
 * Legacy faces can list their corner runs out of order. The model needs offsets that
 * increase, so faces are stably sorted by `loopstart`; `order` receives the permutation
 * (new face i = old face order[i]) and stays empty when no sort was needed. A face whose
 * `totloop` does not match the gap to the next run adds a warning to `m`.
 */
void legacy_face_order(const int32_t *loopstart,
                       const int32_t *totloop,
                       int64_t faces,
                       int64_t corners,
                       util::Vector<int32_t, 16> &order,
                       int32_t *offsets,
                       Mesh &m);

/** True for files written before 2.50 (subversion 7), when shape keys were applied to the
 * mesh itself. Blender then copies the reference key's points into the positions. */
inline bool positions_from_refkey(int version, int subversion)
{
  return version < 250 || (version == 250 && subversion < 7);
}

/** True for files from 2.50.2 to 2.50.8, whose face MDisps Blender frees on load (the
 * multires format changed then). */
inline bool face_mdisps_dropped(int version, int subversion)
{
  return version == 250 && subversion > 1 && subversion < 9;
}

/** True for files whose face sets may be negative: before 3.4.1 a negative face set meant
 * "hidden". Blender 5.3 only takes the absolute value; hide flags are not touched. */
inline bool face_sets_signed(int version, int subversion)
{
  return version < 304 || (version == 304 && subversion < 1);
}

/**
 * Duplicate attribute names across domains. Blender keeps one attribute per name; the
 * others get `<name>__DUPLICATE_<domain>` (then `_2`, `_3`, ... if that is taken), with
 * `duplicate_of` set and a warning. See `docs/data-model.md` for which one is kept.
 */
void rename_duplicates(Mesh &m);

/**
 * 4.x stored UV seams as the internal edge attribute `.uv_seam`; Blender 5.x shows it as
 * `uv_seam`. If that name is taken by another attribute or a vertex group, the first free
 * `uv_seam.001`, `uv_seam.002`, ... is used.
 */
void rename_uv_seam(Mesh &m);

/** True for files whose `Mesh.cd_flag` may be unset (before 2.65, subversion 9). Blender
 * then sets its vertex bevel weight, edge bevel weight and edge crease bits from whether
 * any element has a nonzero value. */
inline bool cd_flag_from_data(int version, int subversion)
{
  return version < 265 || (version == 265 && subversion < 9);
}

/** True for files written before UV selection became one shared set of attributes
 * (5.0, subversion 105). */
inline bool uv_select_per_map(int version, int subversion)
{
  return version < 500 || (version == 500 && subversion < 105);
}

/** True for files written after attributes moved from CustomData into
 * `Mesh.attribute_storage` (5.1, subversion 19). Blender ignores generic layers left in
 * CustomData in these files. */
inline bool attributes_in_storage(int version, int subversion)
{
  return version > 501 || (version == 501 && subversion >= 19);
}

/**
 * UV selection stored per UV map (`.vs.<map>`, `.es.<map>` corner bools, 3.5 to 4.x).
 * Blender 5.x keeps only the active map's selection: when both of its layers exist they
 * become `.uv_select_vert` and `.uv_select_edge`, and `.uv_select_face` is added (a face
 * is selected when all its corners' edges are). Every other `.vs.`/`.es.` layer is
 * dropped. Needs the final face offsets.
 */
void merge_uv_select(Mesh &m, std::string_view active_uv);

} // namespace bx::mesh::rules
