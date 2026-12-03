#include "format/cd_types.h"

namespace bx {

namespace {

constexpr int ANY = 9999;

/* Compiled from the CustomData type enum and layer-info tables of each Blender release
 * (2.80 to 5.3). Version bounds are release versions: a number's meaning changed between
 * the last release listing the old meaning and the first listing the new one.
 * Runtime-only types, which are never written, are omitted. */
const CdTypeInfo k_types[] = {
    {0, "MVERT", 0, ANY, "MVert", Prim::None, 0},
    {2, "MDEFORMVERT", 0, ANY, "MDeformVert", Prim::None, 0},
    {3, "MEDGE", 0, ANY, "MEdge", Prim::None, 0},
    {4, "MFACE", 0, ANY, "MFace", Prim::None, 0},
    {5, "MTFACE", 0, ANY, "MTFace", Prim::None, 0},
    {6, "MCOL", 0, ANY, "MCol", Prim::None, 0},
    {7, "ORIGINDEX", 0, ANY, "", Prim::I32, 1},
    {9, "FACEMAP", 0, 306, "", Prim::I32, 1},
    {10, "PROP_FLOAT", 0, ANY, "MFloatProperty", Prim::None, 0},
    {11, "PROP_INT32", 0, ANY, "MIntProperty", Prim::None, 0},
    {12, "PROP_STRING", 0, ANY, "MStringProperty", Prim::None, 0},
    {13, "ORIGSPACE", 0, ANY, "OrigSpaceFace", Prim::None, 0},
    {14, "ORCO", 0, ANY, "", Prim::F32, 3},
    {15, "MTEXPOLY", 0, 280, "MTexPoly", Prim::None, 0},
    {16, "MLOOPUV", 0, 306, "MLoopUV", Prim::None, 0},
    {17, "PROP_BYTE_COLOR", 0, ANY, "MLoopCol", Prim::None, 0},
    {18, "TANGENT", 0, ANY, "", Prim::F32, 16},
    {19, "MDISPS", 0, ANY, "MDisps", Prim::None, 0},
    {20, "PREVIEW_MCOL", 0, 401, "MCol", Prim::None, 0},
    {20, "PROP_FLOAT4X4", 402, ANY, "mat4x4f", Prim::None, 0},
    {22, "TEXTURE_MLOOPCOL", 0, 282, "MCol", Prim::None, 0},
    {22, "PROP_INT16_2D", 404, ANY, "vec2s", Prim::None, 0},
    {23, "CLOTH_ORCO", 0, ANY, "", Prim::F32, 3},
    {24, "RECAST", 0, 290, "MRecast", Prim::None, 0},
    {24, "PROP_FLOAT4", 502, ANY, "vec4f", Prim::None, 0},
    {25, "MPOLY", 0, ANY, "MPoly", Prim::None, 0},
    {26, "MLOOP", 0, ANY, "MLoop", Prim::None, 0},
    {27, "SHAPE_KEYINDEX", 0, ANY, "", Prim::I32, 1},
    {28, "SHAPEKEY", 0, ANY, "", Prim::F32, 3},
    {29, "BWEIGHT", 0, ANY, "", Prim::F32, 1},
    {29, "BWEIGHT", 0, ANY, "MFloatProperty", Prim::None, 0},
    {30, "CREASE", 0, ANY, "", Prim::F32, 1},
    {30, "CREASE", 0, ANY, "MFloatProperty", Prim::None, 0},
    {31, "ORIGSPACE_MLOOP", 0, ANY, "OrigSpaceLoop", Prim::None, 0},
    {32, "PREVIEW_MLOOPCOL", 0, 400, "MLoopCol", Prim::None, 0},
    {34, "PAINT_MASK", 0, ANY, "", Prim::F32, 1},
    {35, "GRID_PAINT_MASK", 0, ANY, "GridPaintMask", Prim::None, 0},
    {36, "MVERT_SKIN", 0, ANY, "MVertSkin", Prim::None, 0},
    {37, "FREESTYLE_EDGE", 0, ANY, "FreestyleEdge", Prim::None, 0},
    {38, "FREESTYLE_FACE", 0, ANY, "FreestyleFace", Prim::None, 0},
    {39, "MLOOPTANGENT", 0, ANY, "", Prim::F32, 4},
    {40, "TESSLOOPNORMAL", 0, ANY, "", Prim::I16, 12},
    {41, "CUSTOMLOOPNORMAL", 0, ANY, "vec2s", Prim::None, 0},
    {41, "CUSTOMLOOPNORMAL", 0, ANY, "", Prim::I16, 2},
    {42, "SCULPT_FACE_SETS", 283, ANY, "", Prim::I32, 1},
    {43, "LOCATION", 283, 290, "vec3f", Prim::None, 0},
    {44, "RADIUS", 283, 290, "MFloatProperty", Prim::None, 0},
    {45, "HAIRCURVE", 283, 301, "HairCurve", Prim::None, 0},
    {45, "PROP_INT8", 302, ANY, "MInt8Property", Prim::None, 0},
    {46, "HAIRMAPPING", 283, 301, "HairMapping", Prim::None, 0},
    {46, "PROP_INT32_2D", 306, ANY, "vec2i", Prim::None, 0},
    {47, "PROP_COLOR", 290, ANY, "MPropCol", Prim::None, 0},
    {48, "PROP_FLOAT3", 290, ANY, "vec3f", Prim::None, 0},
    {49, "PROP_FLOAT2", 290, ANY, "vec2f", Prim::None, 0},
    {50, "PROP_BOOL", 292, ANY, "", Prim::U8, 1},
    {51, "HAIRLENGTH", 300, 306, "", Prim::F32, 1},
    {52, "PROP_QUATERNION", 400, ANY, "vec4f", Prim::None, 0},
};

} // namespace

const CdTypeInfo *
cd_type_lookup(int type, int file_version, std::string_view block_struct)
{
  /* A typed block: its struct name decides, whatever the version says. */
  if (!block_struct.empty()) {
    for (const CdTypeInfo &t : k_types) {
      if (t.type == type && block_struct == t.struct_name) {
        return &t;
      }
    }
    return nullptr;
  }
  for (const CdTypeInfo &t : k_types) {
    if (t.type == type && t.raw_prim != Prim::None && file_version >= t.min_version &&
        file_version <= t.max_version)
    {
      return &t;
    }
  }
  return nullptr;
}

const CdTypeInfo *cd_type_for_version(int type, int file_version)
{
  for (const CdTypeInfo &t : k_types) {
    if (t.type == type && file_version >= t.min_version && file_version <= t.max_version)
    {
      return &t;
    }
  }
  return nullptr;
}

} // namespace bx
