/** \file
 * Corner normals, matching Blender 5.3 closely enough for its oracle.
 *
 * Which normals a mesh shows depends on its "normals domain": custom float3 normals on
 * points or faces are used directly; a mesh whose faces (or edges) are all sharp shows
 * face normals; one with no sharp faces or edges and no custom normals shows vertex
 * normals; anything else gets per-corner normals from "fans".
 *
 * A fan is a run of corners around one vertex, joined across smooth manifold edges whose
 * two faces wind consistently. Its normal is the face normals weighted by corner angle.
 * Int16x2 custom normals are stored relative to a frame built from the fan: the fan
 * normal, the direction of its first edge (projected flat), and the average angles of
 * its edges. Which corner starts a fan and which edge comes first therefore change the
 * decoded vector, so the walk below follows Blender's order exactly.
 */

#include "export/mesh/normals.h"

#include <cmath>
#include <cstring>

namespace bx::mesh {

namespace {

struct V3 {
  float x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
V3 operator-(V3 a, V3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
V3 operator*(V3 a, float s)
{
  return {a.x * s, a.y * s, a.z * s};
}
float dot(V3 a, V3 b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
V3 cross(V3 a, V3 b)
{
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

/* Division by the length, as Blender's C++ `math::normalize`; zero below 1e-35. */
V3 normalize(V3 v)
{
  const float sq = dot(v, v);
  if (sq > 1.0e-35f) {
    const float len = std::sqrt(sq);
    return {v.x / len, v.y / len, v.z / len};
  }
  return {};
}

/* Multiplication by the reciprocal, as Blender's C `normalize_v3`. */
V3 normalize_c(V3 v)
{
  const float sq = dot(v, v);
  if (sq > 1.0e-35f) {
    return v * (1.0f / std::sqrt(sq));
  }
  return {};
}

/** Blender's polynomial approximation of `acos` (max error about 4.5e-5), clamped. */
float acos_approx(float x)
{
  const float f = std::fabs(x);
  const float m = (f < 1.0f) ? 1.0f - (1.0f - f) : 1.0f;
  const float a =
      std::sqrt(1.0f - m) *
      (1.5707963267f + m * (-0.213300989f + m * (0.077980478f + m * -0.02164095f)));
  return x < 0.0f ? 3.14159265358979323846f - a : a;
}

constexpr float k_pi2 = 6.28318530717958647692f;
constexpr float k_trig_threshold = 1.0f - 1e-4f;

const Attribute *find_attr(const Mesh &m, const char *name, Domain d)
{
  for (const Attribute &a : m.attributes) {
    if (a.domain == d && view(a.name) == name) {
      return &a;
    }
  }
  return nullptr;
}

const Attribute *find_custom(const Mesh &m)
{
  for (const Attribute &a : m.attributes) {
    if (view(a.name) == "custom_normal" &&
        (a.type == AttrType::Int16x2 || a.type == AttrType::Float3))
    {
      return &a;
    }
  }
  return nullptr;
}

/** A bool attribute as a span of bytes (empty when absent or short). */
const uint8_t *bools(const Mesh &m, const char *name, Domain d)
{
  const Attribute *a = find_attr(m, name, d);
  if (!a || a->type != AttrType::Bool || a->count < m.domain_size(d)) {
    return nullptr;
  }
  return a->as<uint8_t>();
}

enum class Mix { AllFalse, AllTrue, Mixed };

Mix bool_mix(const uint8_t *v, int64_t n)
{
  if (!v || n == 0) {
    return Mix::AllFalse;
  }
  bool any_true = false, any_false = false;
  for (int64_t i = 0; i < n; i++) {
    (v[i] ? any_true : any_false) = true;
  }
  return any_true && any_false ? Mix::Mixed : (any_true ? Mix::AllTrue : Mix::AllFalse);
}

struct Topo {
  const V3 *pos = nullptr;
  int64_t points = 0;
  const int32_t *off = nullptr;
  const int32_t *cv = nullptr;
  const int32_t *ce = nullptr;
  int64_t faces = 0;
  int64_t corners = 0;

  int32_t face_start(int64_t f) const
  {
    return off[f];
  }
  int32_t face_size(int64_t f) const
  {
    return off[f + 1] - off[f];
  }
  V3 p(int32_t v) const
  {
    return (v >= 0 && v < points) ? pos[v] : V3{};
  }
};

/** Newell's method, which Blender uses for every face's true normal. */
V3 face_normal(const Topo &t, int64_t f)
{
  const int32_t s = t.face_start(f), n = t.face_size(f);
  V3 nor;
  V3 prev = t.p(t.cv[s + n - 1]);
  for (int32_t i = 0; i < n; i++) {
    const V3 cur = t.p(t.cv[s + i]);
    nor.x += (prev.y - cur.y) * (prev.z + cur.z);
    nor.y += (prev.z - cur.z) * (prev.x + cur.x);
    nor.z += (prev.x - cur.x) * (prev.y + cur.y);
    prev = cur;
  }
  nor = normalize_c(nor);
  if (nor.x == 0 && nor.y == 0 && nor.z == 0) {
    nor.z = 1.0f;
  }
  return nor;
}

/** For each vertex, the faces using it: one entry per corner, in corner order. */
struct VertFaces {
  util::Vector<int32_t, 16> offsets;
  util::Vector<int32_t, 16> faces;

  void build(const Topo &t)
  {
    offsets.resize(int(t.points + 1));
    for (int64_t i = 0; i <= t.points; i++) {
      offsets[int(i)] = 0;
    }
    for (int64_t c = 0; c < t.corners; c++) {
      const int32_t v = t.cv[c];
      if (v >= 0 && v < t.points) {
        offsets[v + 1]++;
      }
    }
    for (int64_t i = 0; i < t.points; i++) {
      offsets[int(i + 1)] += offsets[int(i)];
    }
    faces.resize(int(t.corners));
    util::Vector<int32_t, 16> fill;
    fill.resize(int(t.points));
    for (int64_t i = 0; i < t.points; i++) {
      fill[int(i)] = offsets[int(i)];
    }
    for (int64_t f = 0; f < t.faces; f++) {
      for (int32_t c = t.face_start(f); c < t.off[f + 1]; c++) {
        const int32_t v = t.cv[c];
        if (v >= 0 && v < t.points) {
          faces[fill[v]++] = int32_t(f);
        }
      }
    }
  }
};

/** A corner of a face around the current vertex. */
struct LocalCorner {
  int32_t face, corner, corner_prev, corner_next;
  int32_t vert_prev, vert_next;
  int32_t edge_prev, edge_next; ///< local edge indices
};

/** The state of an edge around the current vertex. */
struct LocalEdge {
  enum Kind : uint8_t { Unset, One, Two, Sharp } kind = Unset;
  bool toward = false; ///< for One: the first corner's face winds toward the vertex
  int32_t a = -1, b = -1;
};

void add_corner_to_edge(const Topo &t,
                        const uint8_t *sharp_edges,
                        int32_t local,
                        int32_t corner,
                        int32_t other_corner,
                        bool toward,
                        LocalEdge &e)
{
  switch (e.kind) {
  case LocalEdge::Unset: {
    /* The edge between `corner` and `other_corner` is stored on whichever comes first. */
    const int32_t edge = t.ce[toward ? other_corner : corner];
    if (sharp_edges && sharp_edges[edge]) {
      e.kind = LocalEdge::Sharp;
      return;
    }
    e.kind = LocalEdge::One;
    e.a = local;
    e.toward = toward;
    return;
  }
  case LocalEdge::One:
    if (e.toward == toward) {
      e.kind = LocalEdge::Sharp; /* faces wind in opposite directions */
      return;
    }
    e.kind = LocalEdge::Two;
    e.b = local;
    return;
  default:
    e.kind = LocalEdge::Sharp; /* already sharp, or a third face */
    return;
  }
}

/** The frame a fan's custom normals are stored in. */
struct FanSpace {
  V3 lnor, ref, ortho;
  float ref_alpha = 0, ref_beta = 0;
};

FanSpace
fan_space(V3 lnor, V3 vec_ref, V3 vec_other, const util::Vector<V3, 16> &edge_dirs)
{
  FanSpace s;
  const float dtp_ref = dot(vec_ref, lnor);
  const float dtp_other = dot(vec_other, lnor);
  if (std::fabs(dtp_ref) >= k_trig_threshold || std::fabs(dtp_other) >= k_trig_threshold)
  {
    return s; /* degenerate: every member stays zero, as in Blender */
  }
  s.lnor = lnor;
  if (edge_dirs.size() > 0) {
    float alpha = 0;
    for (const V3 &d : edge_dirs) {
      alpha += acos_approx(dot(d, lnor));
    }
    s.ref_alpha = alpha / float(edge_dirs.size());
  } else {
    s.ref_alpha =
        (acos_approx(dot(vec_ref, lnor)) + acos_approx(dot(vec_other, lnor))) / 2.0f;
  }
  s.ref = normalize(vec_ref - lnor * dtp_ref);
  s.ortho = normalize(cross(lnor, s.ref));
  const V3 other = normalize(vec_other - lnor * dtp_other);
  const float dtp = dot(s.ref, other);
  if (dtp < k_trig_threshold) {
    const float beta = acos_approx(dtp);
    s.ref_beta = dot(s.ortho, other) < 0.0f ? k_pi2 - beta : beta;
  } else {
    s.ref_beta = k_pi2;
  }
  return s;
}

/** A custom normal from its two stored angles, each a fraction of the space's own. */
V3 decode(const FanSpace &s, int16_t c0, int16_t c1)
{
  if (c0 == 0 || s.ref_alpha == 0.0f || s.ref_beta == 0.0f) {
    return s.lnor;
  }
  const float alpha_fac = float(c0) / 32767.0f;
  const float alpha = (alpha_fac > 0.0f ? s.ref_alpha : k_pi2 - s.ref_alpha) * alpha_fac;
  const float beta_fac = float(c1) / 32767.0f;
  V3 r = s.lnor * std::cos(alpha);
  if (beta_fac == 0.0f) {
    return r + s.ref * std::sin(alpha);
  }
  const float sin_alpha = std::sin(alpha);
  const float beta = (beta_fac > 0.0f ? s.ref_beta : k_pi2 - s.ref_beta) * beta_fac;
  r = r + s.ref * (sin_alpha * std::cos(beta));
  return r + s.ortho * (sin_alpha * std::sin(beta));
}

/** Per-vertex scratch space, reused across vertices. */
struct FanScratch {
  util::Vector<LocalCorner, 16> corners;
  util::Vector<int32_t, 16> edge_verts; ///< local edge index -> other vertex
  util::Vector<LocalEdge, 16> edges;
  util::Vector<V3, 16> edge_dirs;
  util::Vector<uint8_t, 16> visited;
  util::Vector<int32_t, 16> fan;
  util::Vector<V3, 16> fan_dirs;
};

int32_t local_edge_index(util::Vector<int32_t, 16> &edge_verts, int32_t vert)
{
  for (int i = 0; i < edge_verts.size(); i++) {
    if (edge_verts[i] == vert) {
      return i;
    }
  }
  edge_verts.append(vert);
  return int32_t(edge_verts.size() - 1);
}

/** The corners of one fan, starting from `start`, in Blender's order. */
void walk_fan(FanScratch &s, int32_t start)
{
  s.fan.clear();
  s.fan.append(start);
  int32_t cur = start;
  int32_t e = s.corners[cur].edge_next;
  bool cyclic = false;
  while (s.edges[e].kind == LocalEdge::Two) {
    cur = cur == s.edges[e].a ? s.edges[e].b : s.edges[e].a;
    if (cur == start) {
      cyclic = true;
      break;
    }
    s.fan.append(cur);
    e = s.corners[cur].edge_next;
  }
  for (int i = 0, j = s.fan.size() - 1; i < j; i++, j--) {
    const int32_t tmp = s.fan[i];
    s.fan[i] = s.fan[j];
    s.fan[j] = tmp;
  }
  if (cyclic) {
    /* A closed fan starts at its lowest corner index. */
    int first = 0;
    for (int i = 1; i < s.fan.size(); i++) {
      if (s.corners[s.fan[i]].corner < s.corners[s.fan[first]].corner) {
        first = i;
      }
    }
    util::Vector<int32_t, 16> rotated;
    for (int i = 0; i < s.fan.size(); i++) {
      rotated.append(s.fan[(first + i) % s.fan.size()]);
    }
    s.fan = std::move(rotated);
    return;
  }
  cur = start;
  e = s.corners[cur].edge_prev;
  while (s.edges[e].kind == LocalEdge::Two) {
    cur = cur == s.edges[e].a ? s.edges[e].b : s.edges[e].a;
    s.fan.append(cur);
    e = s.corners[cur].edge_prev;
  }
}

void corner_fans(const Topo &t,
                 const V3 *face_normals,
                 const uint8_t *sharp_edges,
                 const uint8_t *sharp_faces,
                 const int16_t *custom,
                 V3 *out)
{
  VertFaces map;
  map.build(t);
  FanScratch s;
  for (int64_t vert = 0; vert < t.points; vert++) {
    const int32_t begin = map.offsets[int(vert)], end = map.offsets[int(vert + 1)];
    if (begin == end) {
      continue;
    }
    const V3 here = t.p(int32_t(vert));
    s.corners.clear();
    s.edge_verts.clear();
    for (int32_t i = begin; i < end; i++) {
      LocalCorner lc;
      lc.face = map.faces[i];
      const int32_t fs = t.face_start(lc.face), fe = t.off[lc.face + 1];
      lc.corner = fs;
      while (lc.corner < fe && t.cv[lc.corner] != vert) {
        lc.corner++;
      }
      lc.corner_prev = lc.corner == fs ? fe - 1 : lc.corner - 1;
      lc.corner_next = lc.corner == fe - 1 ? fs : lc.corner + 1;
      lc.vert_prev = t.cv[lc.corner_prev];
      lc.vert_next = t.cv[lc.corner_next];
      s.corners.append(lc);
    }
    for (LocalCorner &lc : s.corners) {
      lc.edge_prev = local_edge_index(s.edge_verts, lc.vert_prev);
      lc.edge_next = local_edge_index(s.edge_verts, lc.vert_next);
    }
    s.edges.clear();
    s.edges.resize(s.edge_verts.size());
    for (int i = 0; i < s.edges.size(); i++) {
      s.edges[i] = LocalEdge();
    }
    for (int i = 0; i < s.corners.size(); i++) {
      const LocalCorner &lc = s.corners[i];
      if (sharp_faces && sharp_faces[lc.face]) {
        s.edges[lc.edge_prev].kind = LocalEdge::Sharp;
        s.edges[lc.edge_next].kind = LocalEdge::Sharp;
        continue;
      }
      add_corner_to_edge(
          t, sharp_edges, i, lc.corner, lc.corner_prev, true, s.edges[lc.edge_prev]);
      add_corner_to_edge(
          t, sharp_edges, i, lc.corner, lc.corner_next, false, s.edges[lc.edge_next]);
    }
    s.edge_dirs.clear();
    for (int32_t v : s.edge_verts) {
      s.edge_dirs.append(normalize(t.p(v) - here));
    }

    s.visited.resize(s.corners.size());
    for (int i = 0; i < s.visited.size(); i++) {
      s.visited[i] = 0;
    }
    int visited = 0;
    int start = 0;
    while (true) {
      walk_fan(s, start);
      V3 nor;
      if (s.fan.size() == 1) {
        nor = face_normals[s.corners[s.fan[0]].face];
      } else {
        for (int32_t l : s.fan) {
          const LocalCorner &lc = s.corners[l];
          const float w =
              acos_approx(dot(s.edge_dirs[lc.edge_prev], s.edge_dirs[lc.edge_next]));
          nor = nor + face_normals[lc.face] * w;
        }
        nor = normalize(nor);
      }
      if (custom) {
        const int32_t first = s.corners[s.fan[0]].edge_next;
        const int32_t last = s.corners[s.fan[s.fan.size() - 1]].edge_prev;
        s.fan_dirs.clear();
        if (s.fan.size() > 1) {
          for (int32_t l : s.fan) {
            s.fan_dirs.append(s.edge_dirs[s.corners[l].edge_next]);
          }
          if (last != first) {
            s.fan_dirs.append(s.edge_dirs[last]);
          }
        }
        const FanSpace space =
            fan_space(nor, s.edge_dirs[first], s.edge_dirs[last], s.fan_dirs);
        int32_t sum0 = 0, sum1 = 0;
        for (int32_t l : s.fan) {
          const int32_t c = s.corners[l].corner;
          sum0 += custom[c * 2];
          sum1 += custom[c * 2 + 1];
        }
        /* Integer division truncates toward zero, as Blender's int2 average does. */
        const int32_t n = int32_t(s.fan.size());
        nor = decode(space, int16_t(sum0 / n), int16_t(sum1 / n));
      }
      for (int32_t l : s.fan) {
        out[s.corners[l].corner] = nor;
      }
      visited += s.fan.size();
      if (visited >= s.corners.size()) {
        break;
      }
      for (int32_t l : s.fan) {
        s.visited[l] = 1;
      }
      while (start < s.visited.size() && s.visited[start]) {
        start++;
      }
      if (start >= s.visited.size()) {
        break;
      }
    }
  }
}

void vert_normals(const Topo &t, const V3 *face_normals, V3 *out)
{
  VertFaces map;
  map.build(t);
  for (int64_t vert = 0; vert < t.points; vert++) {
    const int32_t begin = map.offsets[int(vert)], end = map.offsets[int(vert + 1)];
    const V3 here = t.p(int32_t(vert));
    if (begin == end) {
      out[vert] = normalize(here);
      continue;
    }
    V3 sum;
    for (int32_t i = begin; i < end; i++) {
      const int32_t f = map.faces[i];
      const int32_t fs = t.face_start(f), fe = t.off[f + 1];
      int32_t c = fs;
      while (c < fe && t.cv[c] != vert) {
        c++;
      }
      const int32_t prev = t.cv[c == fs ? fe - 1 : c - 1];
      const int32_t next = t.cv[c == fe - 1 ? fs : c + 1];
      const V3 dp = normalize(t.p(prev) - here);
      const V3 dn = normalize(t.p(next) - here);
      sum = sum + face_normals[f] * acos_approx(dot(dp, dn));
    }
    out[vert] = normalize(sum);
  }
}

/** False when the offsets are not a valid partition of the corners. */
bool topology_ok(const Mesh &m)
{
  if (!m.has_topology || m.faces <= 0 ||
      m.face_offsets.size() < size_t(m.faces + 1) * 4 ||
      m.corner_verts.size() < size_t(m.corners) * 4 ||
      m.corner_edges.size() < size_t(m.corners) * 4)
  {
    return false;
  }
  const int32_t *off = reinterpret_cast<const int32_t *>(m.face_offsets.data());
  if (off[0] != 0 || off[m.faces] != m.corners) {
    return false;
  }
  for (int64_t f = 0; f < m.faces; f++) {
    if (off[f + 1] <= off[f]) {
      return false;
    }
  }
  const int32_t *ce = reinterpret_cast<const int32_t *>(m.corner_edges.data());
  for (int64_t c = 0; c < m.corners; c++) {
    if (ce[c] < 0 || ce[c] >= m.edges) {
      return false;
    }
  }
  return true;
}

} // namespace

bool has_custom_normals(const Mesh &m)
{
  return find_custom(m) != nullptr;
}

void compute_corner_normals(Mesh &m)
{
  m.has_corner_normals = false;
  if (!topology_ok(m)) {
    return;
  }
  util::Vector<V3, 16> zeros;
  Topo t;
  const Attribute *pos = find_attr(m, "position", Domain::Point);
  if (pos && pos->type == AttrType::Float3 && pos->count >= m.points) {
    t.pos = pos->as<V3>();
  } else {
    zeros.resize(int(m.points));
    t.pos = zeros.data();
  }
  t.points = m.points;
  t.off = reinterpret_cast<const int32_t *>(m.face_offsets.data());
  t.cv = reinterpret_cast<const int32_t *>(m.corner_verts.data());
  t.ce = reinterpret_cast<const int32_t *>(m.corner_edges.data());
  t.faces = m.faces;
  t.corners = m.corners;

  m.corner_normals = ByteBuffer(size_t(m.corners) * sizeof(V3));
  V3 *out = reinterpret_cast<V3 *>(m.corner_normals.data());
  m.has_corner_normals = true;

  util::Vector<V3, 16> fn;
  fn.resize(int(m.faces));
  for (int64_t f = 0; f < m.faces; f++) {
    fn[int(f)] = face_normal(t, f);
  }
  auto gather_faces = [&](const V3 *face_values) {
    for (int64_t f = 0; f < m.faces; f++) {
      for (int32_t c = t.off[f]; c < t.off[f + 1]; c++) {
        out[c] = face_values[f];
      }
    }
  };
  auto gather_points = [&](const V3 *point_values) {
    for (int64_t c = 0; c < m.corners; c++) {
      const int32_t v = t.cv[c];
      out[c] = (v >= 0 && v < m.points) ? point_values[v] : V3{};
    }
  };

  const Attribute *custom = find_custom(m);
  if (custom && custom->type == AttrType::Float3 &&
      custom->count >= m.domain_size(custom->domain))
  {
    /* 5.x free normals: used as they are, on their own domain. */
    switch (custom->domain) {
    case Domain::Point:
      gather_points(custom->as<V3>());
      return;
    case Domain::Face:
      gather_faces(custom->as<V3>());
      return;
    case Domain::Corner:
      memcpy(out, custom->data.data(), size_t(m.corners) * sizeof(V3));
      return;
    case Domain::Edge:
      break;
    }
  }
  const bool corner_custom = custom && custom->type == AttrType::Int16x2 &&
                             custom->domain == Domain::Corner &&
                             custom->count >= m.corners;
  const uint8_t *sharp_faces = bools(m, "sharp_face", Domain::Face);
  const uint8_t *sharp_edges = bools(m, "sharp_edge", Domain::Edge);
  if (!corner_custom) {
    const Mix faces = bool_mix(sharp_faces, m.faces);
    const Mix edges = bool_mix(sharp_edges, m.edges);
    if (faces == Mix::AllTrue || edges == Mix::AllTrue) {
      gather_faces(fn.data());
      return;
    }
    if (faces == Mix::AllFalse && edges == Mix::AllFalse) {
      util::Vector<V3, 16> vn;
      vn.resize(int(m.points));
      vert_normals(t, fn.data(), vn.data());
      gather_points(vn.data());
      return;
    }
  }
  corner_fans(t,
              fn.data(),
              sharp_edges,
              sharp_faces,
              corner_custom ? custom->as<int16_t>() : nullptr,
              out);
}

} // namespace bx::mesh
