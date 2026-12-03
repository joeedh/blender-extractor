/** \file
 * Multires displacement: one `MDisps` per corner, holding `totdisp = grid_size²`
 * displacement vectors and an optional hidden bitmap, and one `GridPaintMask` per corner
 * with a grid of mask values. The grids are exported as stored; Blender evaluates them
 * against the subdivided surface, which blendex does not do.
 *
 * The DNA declares `MDisps.disps` as `(*disps)()`, a long-standing quirk of Blender's DNA
 * for `float (*disps)[3]`; the pointee is a raw block of floats either way.
 */

#include "export/fields.h"
#include "export/mesh/adapt.h"

#include <cmath>

namespace bx::mesh {

namespace {

constexpr int k_cd_flag_external = 1 << 3;
constexpr int k_modifier_multires = 29;

int64_t grid_side(int64_t totdisp)
{
  if (totdisp <= 0) {
    return 0;
  }
  int64_t g = int64_t(std::llround(std::sqrt(double(totdisp))));
  return g * g == totdisp ? g : 0;
}

/** Reads `n` values of `prim` from the start of a pointer target, converting to `dst`. */
int64_t read_prims(const BlendFile &f, const Target &t, Prim dst, int64_t n, void *out)
{
  Column col;
  if (t.shape == Target::Shape::Prims || t.shape == Target::Shape::Bytes) {
    col.base = t.offset;
    col.prim = dst;
    col.comps = 1;
    col.stride = prim_bytes(dst);
    const int64_t bytes = t.shape == Target::Shape::Bytes
                              ? t.count
                              : t.count * prim_bytes(t.prim) * t.components;
    col.count = bytes / col.stride;
    col.ok = true;
  }
  return col.ok ? read_column(f, col, dst, n, out) : 0;
}

void read_disps(Ctx &c, CdLayer &l)
{
  Mesh &m = c.out;
  Multires &mr = m.multires;
  const Target &t = l.data;
  const int64_t n = t.count < m.corners ? t.count : m.corners;

  util::Vector<int64_t, 16> totdisp;
  totdisp.resize(int(m.corners));
  for (int64_t i = 0; i < m.corners; i++) {
    totdisp[int(i)] = i < n ? get_int(target_struct(c.f, t, i), "totdisp", 0) : 0;
  }
  for (int64_t i = 0; i < m.corners && mr.grid_size == 0; i++) {
    mr.grid_size = grid_side(totdisp[int(i)]);
  }
  const int64_t per = mr.grid_size * mr.grid_size;
  mr.displacements = ByteBuffer(size_t(m.corners * per) * 12);
  memset(mr.displacements.data(), 0, mr.displacements.size());
  mr.hidden = ByteBuffer(size_t(m.corners * per));
  memset(mr.hidden.data(), 0, mr.hidden.size());
  if (per == 0) {
    return;
  }

  int64_t odd = 0, missing = 0;
  util::Vector<uint32_t, 16> words;
  for (int64_t i = 0; i < n; i++) {
    if (totdisp[int(i)] != per) {
      odd += totdisp[int(i)] != 0;
      continue;
    }
    const StructView md = target_struct(c.f, t, i);
    float *dst = reinterpret_cast<float *>(mr.displacements.data()) + i * per * 3;
    const std::optional<FieldView> disps = md.field("disps");
    if (!disps || read_prims(c.f, disps->deref(), Prim::F32, per * 3, dst) < per * 3) {
      missing++;
    }
    const std::optional<FieldView> hidden = md.field("hidden");
    const Target ht = hidden ? hidden->deref() : Target();
    if (!ht.found()) {
      continue;
    }
    mr.has_hidden = true;
    words.resize(int((per + 31) / 32));
    for (int w = 0; w < words.size(); w++) {
      words[w] = 0;
    }
    read_prims(c.f, ht, Prim::U32, words.size(), words.data());
    uint8_t *h = mr.hidden.data() + i * per;
    for (int64_t k = 0; k < per; k++) {
      h[k] = (words[int(k >> 5)] >> (k & 31)) & 1u;
    }
  }
  if (odd) {
    m.warn("multires_grid",
           "%lld corners have a grid size other than %lld; their grids are zero",
           (long long)odd,
           (long long)mr.grid_size);
  }
  if (missing) {
    m.warn("multires_data",
           "%lld corners' displacement data is missing or short",
           (long long)missing);
  }
}

void read_mask(Ctx &c, CdLayer &l)
{
  Mesh &m = c.out;
  Multires &mr = m.multires;
  const Target &t = l.data;
  const int64_t n = t.count < m.corners ? t.count : m.corners;
  mr.has_mask = true;
  util::Vector<int64_t, 16> level;
  level.resize(int(m.corners));
  for (int64_t i = 0; i < m.corners; i++) {
    level[int(i)] = i < n ? get_int(target_struct(c.f, t, i), "level", 0) : 0;
  }
  for (int64_t i = 0; i < m.corners && mr.mask_grid_size == 0; i++) {
    if (level[int(i)] > 0 && level[int(i)] < 31) {
      mr.mask_grid_size = (int64_t(1) << (level[int(i)] - 1)) + 1;
    }
  }
  const int64_t per = mr.mask_grid_size * mr.mask_grid_size;
  mr.mask = ByteBuffer(size_t(m.corners * per) * 4);
  memset(mr.mask.data(), 0, mr.mask.size());
  if (per == 0) {
    return;
  }
  int64_t odd = 0;
  for (int64_t i = 0; i < n; i++) {
    const int64_t lv = level[int(i)];
    if (lv <= 0 || lv >= 31 || (int64_t(1) << (lv - 1)) + 1 != mr.mask_grid_size) {
      odd += lv != 0;
      continue;
    }
    const std::optional<FieldView> data = target_struct(c.f, t, i).field("data");
    if (data) {
      read_prims(c.f,
                 data->deref(),
                 Prim::F32,
                 per,
                 reinterpret_cast<float *>(mr.mask.data()) + i * per);
    }
  }
  if (odd) {
    m.warn("multires_grid",
           "%lld corners have a mask grid size other than %lld; their masks are zero",
           (long long)odd,
           (long long)mr.mask_grid_size);
  }
}

/** Files before 2.92.1: Blender re-solves the grids of a mesh whose object has a Simple
 * multires modifier against the Catmull-Clark surface. blendex cannot, so it warns. */
void warn_simple_multires(Ctx &c)
{
  if (c.version > 292 || (c.version == 292 && c.subversion >= 1)) {
    return;
  }
  const BlendFile &f = c.f;
  util::Vector<StructView, 16> mods;
  for (int32_t b = 0; b < int32_t(f.blocks().size()); b++) {
    const BlockInfo &info = f.blocks()[b];
    if (info.code != BlockCode::id('O', 'B')) {
      continue;
    }
    const StructView ob = id_view(f, b);
    if (exporter::get_id(ob, "data") != c.out.block) {
      continue;
    }
    mods.clear();
    exporter::list_items(f, exporter::get_struct(ob, "modifiers"), mods);
    for (const StructView &md : mods) {
      const StructView base = exporter::get_struct(md, "modifier");
      const int64_t type = get_int(base.valid() ? base : md, "type", 0);
      if (type == k_modifier_multires && get_int(md, "simple", 0) != 0) {
        const std::string_view full = f.id_name(info);
        const std::string_view name = full.size() >= 2 ? full.substr(2) : full;
        c.out.warn("not_migrated",
                   "object '%.*s' has a Simple multires modifier; Blender 5.3 re-solves "
                   "these grids for Catmull-Clark on load, and blendex exports them as "
                   "stored",
                   int(name.size()),
                   name.data());
        return;
      }
    }
  }
}

} // namespace

void adapt_multires(Ctx &c)
{
  CdLayer *disps = c.find_layer("MDISPS", Domain::Corner);
  if (!disps || c.out.corners == 0) {
    return;
  }
  if (disps->flag & k_cd_flag_external) {
    c.out.warn("multires_external",
               "the displacement is stored in an external file, not in the .blend");
    return; /* left unclaimed: reported as unsupported */
  }
  disps->claimed = true;
  c.out.has_multires = true;
  read_disps(c, *disps);
  if (CdLayer *mask = c.find_layer("GRID_PAINT_MASK", Domain::Corner)) {
    mask->claimed = true;
    read_mask(c, *mask);
  }
  warn_simple_multires(c);
}

} // namespace bx::mesh
