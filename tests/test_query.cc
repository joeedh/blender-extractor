/* The query language end to end: parse, evaluate and write, on the synthetic file of
 * support/view_fixture.h, with exact expected output. */

#include "query/eval.h"

#include "support/view_fixture.h"

#include "litestl/tests/test_util.h"

#include <cstdio>
#include <cstring>

using namespace bx;
using bx::test::HeaderStyle;

test_init;

namespace {

const BlendFile *g_file = nullptr;

bool run(const char *q, util::string &out, util::string &err)
{
  JsonWriter w(false);
  MaterializeOptions opts;
  const Status st = query::run_query(*g_file, q, opts, w);
  if (!st.is_ok()) {
    err = st.message();
    return false;
  }
  out = util::string();
  std::string_view text = w.text();
  while (!text.empty() && text.back() == '\n') {
    text.remove_suffix(1);
  }
  for (char c : text) {
    out += c;
  }
  return true;
}

void expect(const char *q, const char *want)
{
  util::string out, err;
  if (!run(q, out, err)) {
    fprintf(stderr, "query %s\n  failed: %s\n", q, err.c_str());
    test_assert(false);
    return;
  }
  if (strcmp(out.c_str(), want) != 0) {
    fprintf(stderr, "query %s\n  got:  %s\n  want: %s\n", q, out.c_str(), want);
    test_assert(false);
  }
}

void expect_error(const char *q, const char *needle)
{
  util::string out, err;
  if (run(q, out, err)) {
    fprintf(stderr, "query %s\n  succeeded (%s), expected an error\n", q, out.c_str());
    test_assert(false);
    return;
  }
  if (!strstr(err.c_str(), needle)) {
    fprintf(stderr, "query %s\n  error: %s\n  want:  %s\n", q, err.c_str(), needle);
    test_assert(false);
  }
}

void test_layout(Endian endian, int ptr, HeaderStyle style)
{
  printf("query: %s-endian, %d-byte pointers\n",
         endian == Endian::Little ? "little" : "big",
         ptr);
  BlendBytes bytes;
  bytes.bytes = bx::test::make_view_fixture(endian, ptr, style);
  Result<BlendFile> opened = BlendFile::from_bytes(std::move(bytes));
  test_assert(opened.is_ok());
  if (!opened.is_ok()) {
    return;
  }
  g_file = &opened.value();

  /* Sources and selectors. */
  expect("mesh | count", "2");
  expect("ME | count", "2");
  expect("Mesh[*].name", "[\"Cube\",\"Other\"]");
  expect("mesh[-1].name", "\"Other\"");
  expect("mesh[0:1].name", "[\"Cube\"]");
  expect("mesh[totvert > 1].name", "[\"Cube\"]");
  expect("mesh[not (totvert > 1)].name", "[\"Other\"]");

  /* Members, aliases, pointers. */
  expect("mesh[\"Cube\"].totvert", "3");
  expect("mesh[\"Cube\"].verts_num", "3");
  expect("mesh['Cube'].ma.name", "\"red\"");
  expect("mesh[\"Cube\"].mat[0].r", "0.5");
  expect("mesh[\"Cube\"].co | len", "3");
  expect("mesh[\"Other\"].co[0]", "[7,8,9]");
  expect("mesh[*].co[0]", "[[1,2,3],[7,8,9]]");
  expect("mesh[\"Cube\"] | keys",
         "[\"id\",\"vdata\",\"items\",\"co\",\"mat\",\"ma\",\"totvert\"]");

  /* CustomData layers: names, typed raw data, typed struct data. */
  expect("mesh[\"Cube\"].vdata.layers[*].name", "[\"orco\",\"weight\"]");
  expect("mesh[\"Cube\"].vdata.layers[0].data[2]", "[-6,-7,-8]");
  expect("mesh[\"Cube\"].vdata.layers[\"weight\"].data[1].f", "[0.5]");

  /* Lists and predicates over them. */
  expect("mesh[\"Cube\"].items[*].value", "[11,22]");
  expect("mesh[\"Cube\"].items[value > 15].value", "[22]");
  expect("mesh[\"Cube\"].items[label == \"hello\"].value", "[11]");
  expect("mesh[\"Cube\"].items[label ~ 'ell'].value", "[11]");
  expect("mesh[\"Cube\"].items[label contains 'ell'].value", "[11]");
  expect("mesh[\"Cube\"].items[label == null].value", "[22]");
  expect("mesh[\"Cube\"].items | len", "2");

  /* Blocks: addresses print and compare as hex. */
  expect("$blocks[code == \"MA\"].old", "[\"0x5000\"]");
  expect("$blocks[old == 0x5000].code", "[\"MA\"]");
  expect("$blocks[old == \"0x5000\"].code", "[\"MA\"]");
  expect("$dna[\"Material\"].members", "2");
  expect("$dna.Material | keys", "[\"id\",\"r\"]");

  /* Errors name the column and, where it helps, the alternatives. */
  expect_error("meshes", "column 1: unknown ID type 'meshes'");
  expect_error("mesh[\"Nope\"]",
               "no local mesh named 'Nope'; candidates: \"Cube\", \"Other\"");
  expect_error("mesh.nope",
               "column 5: Mesh has no member 'nope'; its members are: id, vdata");
  expect_error("mesh[totvert = 1]", "column 14: use '==' to compare");
  expect_error("mesh[nope == 1]", "Mesh has no member 'nope'");
  expect_error("mesh | bogus", "unknown function 'bogus'");
  expect_error("mesh[\"Cube\"", "expected ']'");
  expect_error("mesh[\"Cube\"].totvert.x", "cannot take '.x' of a value");
  expect_error("$file | export(mesh)", "takes mesh IDs");
  expect_error("mesh[0] | export(object)", "takes object IDs");
  expect_error("mesh[0] | export(scene)", "export(material)");
  expect_error("mesh[0] | export(mesh, nope)", "only option is normals");
  expect_error("mesh[0] | export(mesh, 'normals')", "an option name");
  expect_error("mesh[0] | as(Mesh, normals)", "only export takes a second argument");
}

} // namespace

int main()
{
  test_layout(Endian::Little, 8, HeaderStyle::Legacy);
  test_layout(Endian::Big, 4, HeaderStyle::Legacy);
  return test_end();
}
