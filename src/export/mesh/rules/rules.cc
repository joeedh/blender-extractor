#include "export/mesh/rules/rules.h"

#include <cstdio>

namespace bx::mesh::rules {

void legacy_face_order(const int32_t *loopstart,
                       const int32_t *totloop,
                       int64_t faces,
                       int64_t corners,
                       util::Vector<int32_t, 16> &order,
                       int32_t *offsets,
                       Mesh &m)
{
  order.clear();
  bool sorted = true;
  for (int64_t i = 1; i < faces && sorted; i++) {
    sorted = loopstart[i - 1] <= loopstart[i];
  }
  if (!sorted) {
    order.resize(int(faces));
    for (int64_t i = 0; i < faces; i++) {
      order[int(i)] = int32_t(i);
    }
    /* A stable bottom-up merge sort of face indices by loopstart. */
    util::Vector<int32_t, 16> tmp;
    tmp.resize(int(faces));
    for (int64_t width = 1; width < faces; width *= 2) {
      for (int64_t lo = 0; lo < faces; lo += 2 * width) {
        const int64_t mid = lo + width < faces ? lo + width : faces;
        const int64_t hi = lo + 2 * width < faces ? lo + 2 * width : faces;
        int64_t a = lo, b = mid, k = lo;
        while (a < mid && b < hi) {
          tmp[int(k++)] = loopstart[order[int(b)]] < loopstart[order[int(a)]]
                              ? order[int(b++)]
                              : order[int(a++)];
        }
        while (a < mid) {
          tmp[int(k++)] = order[int(a++)];
        }
        while (b < hi) {
          tmp[int(k++)] = order[int(b++)];
        }
      }
      for (int64_t i = 0; i < faces; i++) {
        order[int(i)] = tmp[int(i)];
      }
    }
    m.warn("face_order", "faces were stored out of corner order and have been sorted");
  }
  /* In order, the offsets are the stored starts; after a sort they are prefix sums of the
   * face sizes. */
  int64_t bad = 0, sum = 0;
  for (int64_t i = 0; i < faces; i++) {
    const int32_t src = order.size() ? order[int(i)] : int32_t(i);
    offsets[i] = order.size() ? int32_t(sum) : loopstart[src];
    sum += totloop[src];
    const int64_t next =
        i + 1 < faces ? (order.size() ? loopstart[order[int(i + 1)]] : loopstart[i + 1])
                      : corners;
    bad += next - loopstart[src] != totloop[src];
  }
  offsets[faces] = int32_t(corners);
  if (faces > 0 && offsets[0] != 0) {
    bad++;
  }
  if (bad) {
    m.warn("face_size",
           "%lld faces have a corner count that does not match their offsets",
           (long long)bad);
  }
}

void rename_duplicates(Mesh &m)
{
  /* Blender keeps the last one in (point, edge, face, corner) order, then layer order. */
  for (int i = 0; i < int(m.attributes.size()); i++) {
    Attribute &a = m.attributes[i];
    bool shadowed = false;
    for (int j = 0; j < int(m.attributes.size()) && !shadowed; j++) {
      const Attribute &b = m.attributes[j];
      shadowed = j != i && view(b.name) == view(a.name) && b.duplicate_of.size() == 0 &&
                 (int(b.domain) > int(a.domain) || (b.domain == a.domain && j > i));
    }
    if (!shadowed) {
      continue;
    }
    const util::string original = a.name;
    char buf[160];
    snprintf(
        buf, sizeof(buf), "%s__DUPLICATE_%s", original.c_str(), domain_name(a.domain));
    util::string candidate(buf);
    for (int n = 2;; n++) {
      bool taken = false;
      for (const Attribute &b : m.attributes) {
        taken = taken || view(b.name) == view(candidate);
      }
      if (!taken) {
        break;
      }
      snprintf(buf,
               sizeof(buf),
               "%s__DUPLICATE_%s_%d",
               original.c_str(),
               domain_name(a.domain),
               n);
      candidate = util::string(buf);
    }
    a.duplicate_of = original;
    a.name = candidate;
    m.warn("duplicate_attribute_name",
           "attribute '%s' (%s) shares its name with another attribute; exported as '%s'",
           original.c_str(),
           domain_name(a.domain),
           candidate.c_str());
  }
}

namespace {

bool name_taken(const Mesh &m, std::string_view name, const Attribute *except)
{
  for (const Attribute &a : m.attributes) {
    if (&a != except && view(a.name) == name) {
      return true;
    }
  }
  for (const util::string &g : m.group_names) {
    if (view(g) == name) {
      return true;
    }
  }
  return false;
}

bool starts_with(std::string_view s, std::string_view prefix)
{
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

void remove_attribute(Mesh &m, int index)
{
  util::Vector<Attribute, 8> kept;
  for (int i = 0; i < int(m.attributes.size()); i++) {
    if (i != index) {
      kept.append(std::move(m.attributes[i]));
    }
  }
  m.attributes = std::move(kept);
}

int find_index(const Mesh &m, std::string_view name, Domain d, AttrType t)
{
  for (int i = 0; i < int(m.attributes.size()); i++) {
    const Attribute &a = m.attributes[i];
    if (a.domain == d && a.type == t && view(a.name) == name) {
      return i;
    }
  }
  return -1;
}

} // namespace

void rename_uv_seam(Mesh &m)
{
  Attribute *seam = m.find(".uv_seam", Domain::Edge);
  if (!seam) {
    return;
  }
  char buf[32] = "uv_seam";
  for (int n = 1; name_taken(m, buf, seam); n++) {
    snprintf(buf, sizeof(buf), "uv_seam.%03d", n);
  }
  seam->name = util::string(buf);
}

void merge_uv_select(Mesh &m, std::string_view active_uv)
{
  if (!active_uv.empty()) {
    char vs[96], es[96];
    snprintf(vs, sizeof(vs), ".vs.%.*s", int(active_uv.size()), active_uv.data());
    snprintf(es, sizeof(es), ".es.%.*s", int(active_uv.size()), active_uv.data());
    const int iv = find_index(m, vs, Domain::Corner, AttrType::Bool);
    const int ie = find_index(m, es, Domain::Corner, AttrType::Bool);
    if (iv >= 0 && ie >= 0) {
      for (const char *shared : {".uv_select_vert", ".uv_select_edge", ".uv_select_face"})
      {
        for (int i = int(m.attributes.size()) - 1; i >= 0; i--) {
          if (view(m.attributes[i].name) == shared && i != iv && i != ie) {
            remove_attribute(m, i);
          }
        }
      }
      Attribute *v = m.find(vs, Domain::Corner);
      Attribute *e = m.find(es, Domain::Corner);
      v->name = util::string(".uv_select_vert");
      e->name = util::string(".uv_select_edge");
      ByteBuffer face(size_t(m.faces));
      const int32_t *off = reinterpret_cast<const int32_t *>(m.face_offsets.data());
      for (int64_t f = 0; f < m.faces; f++) {
        bool all = true;
        for (int32_t c = off[f]; c < off[f + 1] && c < e->count && all; c++) {
          all = e->as<uint8_t>()[c] != 0;
        }
        face.data()[f] = all;
      }
      Attribute &fa = m.add(
          ".uv_select_face", Domain::Face, AttrType::Bool, m.faces, ".es.<active UV>");
      if (m.faces) {
        memcpy(fa.data.data(), face.data(), size_t(m.faces));
      }
    }
  }
  for (int i = int(m.attributes.size()) - 1; i >= 0; i--) {
    const Attribute &a = m.attributes[i];
    if (a.domain == Domain::Corner && a.type == AttrType::Bool &&
        (starts_with(view(a.name), ".vs.") || starts_with(view(a.name), ".es.")))
    {
      remove_attribute(m, i);
    }
  }
}

} // namespace bx::mesh::rules
