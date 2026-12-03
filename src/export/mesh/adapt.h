#pragma once

/** \file
 * The mesh source adapters. Each recognizes one on-disk storage shape by schema, fills
 * part of the model and marks the layers it consumed as claimed. `build.cc` runs them in
 * order; whatever is left unclaimed becomes `unsupported`.
 */

#include "export/mesh/read.h"

namespace bx::mesh {

struct Ctx {
  Ctx(const BlendFile &file, StructView mesh, Mesh &m)
      : f(file), me(mesh), version(file.header().version),
        subversion(file.global().subversion), out(m)
  {
  }

  const BlendFile &f;
  StructView me;
  int version; ///< file version, Blender version x 100
  int subversion;
  Mesh &out;
  util::Vector<CdLayer, 16> layers; ///< all CustomData layers of the mesh
  bool legacy = false;              ///< topology came from MVert/MEdge/MPoly/MLoop
  bool mface = false; ///< faces came from MFace (pre-2.63); UV and color names are set
  /** Face permutation from the face-order rule: new face i = old face face_order[i]. */
  util::Vector<int32_t, 16> face_order;

  /** The first unclaimed layer whose CD type is `type_name` ("MVERT", ...) in `d`. */
  CdLayer *find_layer(const char *type_name, Domain d);
  /** The first claimed one. */
  CdLayer *find_layer_claimed(const char *type_name, Domain d);
};

/** Topology from MVert/MEdge/MPoly/MLoop layers. False if the mesh is not stored so. */
bool adapt_legacy_topology(Ctx &c);
/** Faces, corners and their layers from MFace and `fdata` (`tess`), for meshes written
 * before 2.63 that have no MPoly. Runs after the legacy topology. */
bool adapt_mface(Ctx &c, util::Vector<CdLayer, 16> &tess);
/** Attributes packed into the legacy structs (positions, flags, crease, ...). */
void adapt_legacy_attributes(Ctx &c);
/** Topology from `.edge_verts`/`.corner_vert`/`.corner_edge` layers (4.x). */
bool adapt_generic_topology(Ctx &c);
/** Generic CustomData layers, all versions. */
void adapt_generic_layers(Ctx &c);
/** 5.x `Mesh.attribute_storage`, topology included. */
bool adapt_attribute_storage(Ctx &c, bool want_topology);
/** MDeformVert weights and vertex group names. */
void adapt_deform(Ctx &c);
/** Key/KeyBlock shape keys. */
void adapt_shape_keys(Ctx &c);
/** Face maps (`CD_FACEMAP` and `Object.fmaps`, before 4.0.34) as bool face attributes.
 * Runs after the face permutation and the other renames. */
void adapt_face_maps(Ctx &c);
/** Multires grids from the first `MDISPS` and `GRID_PAINT_MASK` corner layers. */
void adapt_multires(Ctx &c);
/** Material slots, and the active and default UV maps and color attributes. */
void adapt_metadata(Ctx &c);
/** The UV map and color attribute name lists, from the final attributes. */
void collect_names(Mesh &m);

/** Face offsets from `Mesh.poly_offset_indices` (4.0 and later). */
void read_face_offsets(Ctx &c);

/** Copies a face-domain attribute's elements into `c.face_order`'s order, in place. */
void permute_faces(const Ctx &c, Attribute &a);

} // namespace bx::mesh
