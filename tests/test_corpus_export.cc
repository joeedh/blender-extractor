/* Exports every mesh of every corpus file and checks the model's invariants: attribute
 * and topology sizes match the domain counts, offsets increase, and indices are in range.
 * Exactness against Blender is tests/oracle's job. Skipped (77) without the corpus. */

#include "export/mesh/build.h"

#include "litestl/tests/test_util.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem> /* tests only: litestl has no directory listing */

using namespace bx;

test_init;

namespace {

int64_t g_meshes = 0;

bool fail(const char *path, const mesh::Mesh &m, const char *what)
{
  fprintf(stderr, "%s: mesh '%s': %s\n", path, m.name.c_str(), what);
  return false;
}

bool check_mesh(const char *path, const mesh::Mesh &m)
{
  for (const mesh::Warning &w : m.warnings) {
    if (mesh::view(w.code) == "no_topology" || mesh::view(w.code) == "short_layer") {
      return fail(path, m, w.message.c_str());
    }
  }
  if (!m.has_topology) {
    return fail(path, m, "no topology");
  }
  if (m.edge_verts.size() != size_t(m.edges) * 8 ||
      m.face_offsets.size() != size_t(m.faces + 1) * 4 ||
      m.corner_verts.size() != size_t(m.corners) * 4 ||
      m.corner_edges.size() != size_t(m.corners) * 4)
  {
    return fail(path, m, "topology sizes do not match the counts");
  }
  const int32_t *off = reinterpret_cast<const int32_t *>(m.face_offsets.data());
  for (int64_t i = 0; i < m.faces; i++) {
    if (off[i] > off[i + 1]) {
      return fail(path, m, "face offsets decrease");
    }
  }
  if (off[0] != 0 || off[m.faces] != m.corners) {
    return fail(path, m, "face offsets do not span the corners");
  }
  const int32_t *ev = reinterpret_cast<const int32_t *>(m.edge_verts.data());
  for (int64_t i = 0; i < m.edges * 2; i++) {
    if (ev[i] < 0 || ev[i] >= m.points) {
      return fail(path, m, "edge vertex out of range");
    }
  }
  const int32_t *cv = reinterpret_cast<const int32_t *>(m.corner_verts.data());
  const int32_t *ce = reinterpret_cast<const int32_t *>(m.corner_edges.data());
  for (int64_t i = 0; i < m.corners; i++) {
    if (cv[i] < 0 || cv[i] >= m.points || ce[i] < 0 || ce[i] >= m.edges) {
      return fail(path, m, "corner index out of range");
    }
  }
  for (const mesh::Attribute &a : m.attributes) {
    const bool empty_uv = a.count == 0; /* a UV layer with null data */
    if (!empty_uv && a.count != m.domain_size(a.domain)) {
      return fail(path, m, "attribute length does not match its domain");
    }
    if (a.data.size() != size_t(a.count) * size_t(mesh::attr_type_bytes(a.type))) {
      return fail(path, m, "attribute byte size is wrong");
    }
    for (const mesh::Attribute &b : m.attributes) {
      if (&a != &b && mesh::view(a.name) == mesh::view(b.name)) {
        return fail(path, m, "attribute names are not unique");
      }
    }
  }
  if (m.has_weights) {
    const int32_t *wo = reinterpret_cast<const int32_t *>(m.weight_offsets.data());
    if (wo[m.points] != int32_t(m.weight_group.size() / 4)) {
      return fail(path, m, "weight offsets do not span the weights");
    }
  }
  for (const mesh::ShapeKey &k : m.shape_keys) {
    if (k.count != m.points) {
      return fail(path, m, "shape key size differs from the point count");
    }
  }
  return true;
}

bool check_file(const char *path)
{
  Result<BlendFile> r = BlendFile::open(path);
  if (!r.is_ok()) {
    fprintf(stderr, "%s: %s\n", path, r.status().message().c_str());
    return false;
  }
  bool ok = true;
  for (int32_t b : r->id_blocks()) {
    if (mesh::is_exportable_mesh(*r, b)) {
      g_meshes++;
      ok = check_mesh(path, mesh::export_mesh(*r, b)) && ok;
    }
  }
  if (r->reader().failed()) {
    fprintf(stderr, "%s: a read went out of bounds\n", path);
    ok = false;
  }
  return ok;
}

} // namespace

int main()
{
  const char *root = getenv("BLENDEX_CORPUS");
  if (!root || !*root) {
    root = "C:/blender/characters";
  }
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec)) {
    printf("corpus not found at %s; skipping\n", root);
    return 77;
  }
  const auto start = std::chrono::steady_clock::now();
  int files = 0, failed = 0;
  for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".blend") {
      continue;
    }
    const std::u8string u8 = entry.path().generic_u8string();
    files++;
    failed += !check_file(reinterpret_cast<const char *>(u8.c_str()));
  }
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  printf("%d corpus files, %lld meshes exported (%.2f s), %d files failed\n",
         files,
         (long long)g_meshes,
         secs,
         failed);
  test_assert(files > 0);
  test_assert(failed == 0);
  return test_end();
}
