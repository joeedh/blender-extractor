/* Material and node group export on a synthetic 2.80-style file, in two byte orders and
 * pointer sizes. Expected values follow Blender 5.3, as checked by tests/oracle/material
 * on the corpus. */

#include "blend/blend_file.h"
#include "export/document.h"
#include "export/material/build.h"
#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/settings.h"

#include "support/blend_builder.h"

#include "litestl/tests/test_util.h"

#include <cmath>
#include <cstring>

using namespace bx;
using bx::test::BlendBuilder;
using bx::test::BytesOut;
using bx::test::HeaderStyle;

test_init;

namespace {

/**
 * Two materials and a node group, written by "2.80":
 * - "Mat", with nodes: a MixRGB "Mix" (blend Multiply, clamp on, Fac 0.25, at (10, 20))
 *   whose Color output feeds the Surface of "Material Output" (all engines, active).
 * - "Flat", with "Use Nodes" off and no tree, color (0.1, 0.2, 0.3, 1).
 * - Node group "Group" with the legacy socket lists: input "Amount"
 *   (NodeSocketFloatFactor, 0.3, range 0 to 1) and output "Result" (NodeSocketColor).
 */
ByteBuffer make_file(Endian endian, int ptr)
{
  BlendBuilder b(endian, ptr, HeaderStyle::Legacy);
  b.set_version("280");
  b.add_struct("ID",
               {{"void", "*next"},
                {"void", "*prev"},
                {"char", "name[66]"},
                {"short", "flag"},
                {"int", "pad"}});
  b.add_struct("ListBase", {{"void", "*first"}, {"void", "*last"}});
  const int s_glob = b.add_struct("FileGlobal",
                                  {{"char", "subvstr[4]"},
                                   {"short", "subversion"},
                                   {"short", "minversion"},
                                   {"short", "minsubversion"},
                                   {"char", "build_hash[16]"}});
  const int s_ma = b.add_struct("Material",
                                {{"ID", "id"},
                                 {"float", "r"},
                                 {"float", "g"},
                                 {"float", "b"},
                                 {"float", "a"},
                                 {"float", "spec"},
                                 {"float", "roughness"},
                                 {"float", "metallic"},
                                 {"char", "use_nodes"},
                                 {"char", "blend_method"},
                                 {"char", "blend_shadow"},
                                 {"char", "blend_flag"},
                                 {"void", "*nodetree"}});
  const int s_tree = b.add_struct("bNodeTree",
                                  {{"ID", "id"},
                                   {"ListBase", "nodes"},
                                   {"ListBase", "links"},
                                   {"ListBase", "inputs"},
                                   {"ListBase", "outputs"},
                                   {"int", "type"},
                                   {"int", "pad"},
                                   {"char", "idname[64]"}});
  const int s_node = b.add_struct("bNode",
                                  {{"void", "*next"},
                                   {"void", "*prev"},
                                   {"ListBase", "inputs"},
                                   {"ListBase", "outputs"},
                                   {"char", "name[64]"},
                                   {"char", "idname[64]"},
                                   {"char", "label[64]"},
                                   {"void", "*parent"},
                                   {"void", "*id"},
                                   {"void", "*storage"},
                                   {"short", "custom1"},
                                   {"short", "custom2"},
                                   {"int", "flag"},
                                   {"float", "locx"},
                                   {"float", "locy"},
                                   {"float", "width"},
                                   {"float", "offsetx"},
                                   {"float", "offsety"}});
  const int s_sock = b.add_struct("bNodeSocket",
                                  {{"void", "*next"},
                                   {"void", "*prev"},
                                   {"char", "identifier[64]"},
                                   {"char", "name[64]"},
                                   {"char", "idname[64]"},
                                   {"int", "flag"},
                                   {"int", "pad"},
                                   {"void", "*default_value"},
                                   {"void", "*link"}});
  const int s_link = b.add_struct("bNodeLink",
                                  {{"void", "*next"},
                                   {"void", "*prev"},
                                   {"void", "*fromnode"},
                                   {"void", "*tonode"},
                                   {"void", "*fromsock"},
                                   {"void", "*tosock"},
                                   {"int", "flag"},
                                   {"int", "pad"}});
  const int s_float = b.add_struct(
      "bNodeSocketValueFloat",
      {{"int", "subtype"}, {"float", "value"}, {"float", "min"}, {"float", "max"}});
  const int s_rgba = b.add_struct("bNodeSocketValueRGBA", {{"float", "value[4]"}});

  auto P = [&](BytesOut &o, uint64_t v) -> BytesOut & {
    return ptr == 4 ? o.put<uint32_t>(uint32_t(v)) : o.put<uint64_t>(v);
  };
  auto id = [&](BytesOut &o, const char *name) {
    o.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
  };
  auto list = [&](BytesOut &o, uint64_t first, uint64_t last) {
    P(o, first);
    P(o, last);
  };

  BytesOut glob = b.out();
  glob.fixed_str("   1", 4).put<int16_t>(1).put<int16_t>(280).put<int16_t>(0);
  glob.fixed_str("abc", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  auto material = [&](uint64_t addr,
                      const char *name,
                      float r,
                      float g,
                      float bl,
                      bool nodes,
                      uint64_t tree) {
    BytesOut o = b.out();
    id(o, name);
    o.put<float>(r).put<float>(g).put<float>(bl).put<float>(1);
    o.put<float>(0.5f).put<float>(0.4f).put<float>(0);
    o.put<int8_t>(nodes ? 1 : 0).put<int8_t>(0).put<int8_t>(1).put<int8_t>(0);
    P(o, tree);
    b.block("MA\0\0", s_ma, 1, addr, o);
  };
  auto tree = [&](const char *code,
                  uint64_t addr,
                  const char *name,
                  uint64_t nodes0,
                  uint64_t nodes1,
                  uint64_t link,
                  uint64_t in,
                  uint64_t out) {
    BytesOut o = b.out();
    id(o, name);
    list(o, nodes0, nodes1);
    list(o, link, link);
    list(o, in, in);
    list(o, out, out);
    o.put<int32_t>(0).put<int32_t>(0).fixed_str("ShaderNodeTree", 64);
    b.block(code, s_tree, 1, addr, o);
  };
  auto node = [&](uint64_t addr,
                  uint64_t next,
                  uint64_t prev,
                  uint64_t in0,
                  uint64_t in1,
                  uint64_t out0,
                  const char *name,
                  const char *idname,
                  int custom1,
                  int custom2,
                  int flag,
                  float x,
                  float y) {
    BytesOut o = b.out();
    P(o, next);
    P(o, prev);
    list(o, in0, in1);
    list(o, out0, out0);
    o.fixed_str(name, 64).fixed_str(idname, 64).fixed_str("", 64);
    P(o, 0);
    P(o, 0);
    P(o, 0);
    o.put<int16_t>(int16_t(custom1)).put<int16_t>(int16_t(custom2)).put<int32_t>(flag);
    o.put<float>(x).put<float>(y).put<float>(140).put<float>(0).put<float>(0);
    b.block("DATA", s_node, 1, addr, o);
  };
  auto socket = [&](uint64_t addr,
                    uint64_t next,
                    uint64_t prev,
                    const char *identifier,
                    const char *name,
                    const char *idname,
                    uint64_t value,
                    uint64_t link) {
    BytesOut o = b.out();
    P(o, next);
    P(o, prev);
    o.fixed_str(identifier, 64).fixed_str(name, 64).fixed_str(idname, 64);
    o.put<int32_t>(0).put<int32_t>(0);
    P(o, value);
    P(o, link);
    b.block("DATA", s_sock, 1, addr, o);
  };
  auto float_value = [&](uint64_t addr, float v, float lo, float hi) {
    BytesOut o = b.out();
    o.put<int32_t>(0).put<float>(v).put<float>(lo).put<float>(hi);
    b.block("DATA", s_float, 1, addr, o);
  };
  auto rgba_value = [&](uint64_t addr, float r, float g, float bl) {
    BytesOut o = b.out();
    o.put<float>(r).put<float>(g).put<float>(bl).put<float>(1);
    b.block("DATA", s_rgba, 1, addr, o);
  };

  /* "Mat" and its tree. DATA blocks belong to the ID block before them. */
  material(0x1000, "MAMat", 0.8f, 0.8f, 0.8f, true, 0x1100);
  tree("DATA", 0x1100, "NTShader Nodetree", 0x1200, 0x1300, 0x1400, 0, 0);
  node(0x1200,
       0x1300,
       0,
       0x1210,
       0x1230,
       0x1240,
       "Mix",
       "ShaderNodeMixRGB",
       2,
       2,
       0,
       10,
       20);
  socket(0x1210, 0x1220, 0, "Fac", "Fac", "NodeSocketFloatFactor", 0x1211, 0);
  float_value(0x1211, 0.25f, 0, 1);
  socket(0x1220, 0x1230, 0x1210, "Color1", "Color1", "NodeSocketColor", 0x1221, 0);
  rgba_value(0x1221, 1, 0, 0);
  socket(0x1230, 0, 0x1220, "Color2", "Color2", "NodeSocketColor", 0x1231, 0);
  rgba_value(0x1231, 0, 0, 1);
  socket(0x1240, 0, 0, "Color", "Color", "NodeSocketColor", 0x1241, 0);
  rgba_value(0x1241, 0, 0, 0);
  node(0x1300,
       0,
       0x1200,
       0x1310,
       0x1320,
       0,
       "Material Output",
       "ShaderNodeOutputMaterial",
       0,
       0,
       1 << 6,
       300,
       0);
  socket(0x1310, 0x1320, 0, "Surface", "Surface", "NodeSocketShader", 0, 0x1400);
  socket(0x1320, 0, 0x1310, "Volume", "Volume", "NodeSocketShader", 0, 0);
  BytesOut link = b.out();
  P(link, 0);
  P(link, 0);
  P(link, 0x1200);
  P(link, 0x1300);
  P(link, 0x1240);
  P(link, 0x1310);
  link.put<int32_t>(0).put<int32_t>(0);
  b.block("DATA", s_link, 1, 0x1400, link);

  material(0x2000, "MAFlat", 0.1f, 0.2f, 0.3f, false, 0);

  /* The group: outputs, then inputs, are its interface. */
  tree("NT\0\0", 0x3000, "NTGroup", 0, 0, 0, 0x3100, 0x3200);
  socket(0x3100, 0, 0, "Input_1", "Amount", "NodeSocketFloatFactor", 0x3101, 0);
  float_value(0x3101, 0.3f, 0, 1);
  socket(0x3200, 0, 0, "Output_2", "Result", "NodeSocketColor", 0x3201, 0);
  rgba_value(0x3201, 0, 0, 0);
  return b.build();
}

bool near(float a, float b)
{
  return std::fabs(a - b) < 1e-5f;
}

int32_t find_id(const BlendFile &f, std::string_view name)
{
  for (int32_t b : f.id_blocks()) {
    if (exporter::id_name(f, b) == name) {
      return b;
    }
  }
  return -1;
}

bool is(const util::string &s, const char *want)
{
  return strcmp(s.c_str(), want) == 0;
}

const material::Node *node_named(const material::Tree &t, const char *name)
{
  for (const material::Node &n : t.nodes) {
    if (is(n.name, name)) {
      return &n;
    }
  }
  return nullptr;
}

bool setting_is(const material::Node &n, const char *name, const char *word)
{
  const material::Value *v = material::find_setting(n, name);
  return v && v->is(word);
}

void test_mix_rgb(const BlendFile &f, const material::FileFacts &facts)
{
  material::Material m;
  material::export_material(f, find_id(f, "Mat"), facts, m);
  test_assert(m.has_tree && m.tree.nodes.size() == 2);
  const material::Node *mix = node_named(m.tree, "Mix");
  test_assert(mix && is(mix->idname, "ShaderNodeMix"));
  /* 3.4 turned MixRGB into Mix, and the sockets follow Mix's declaration. */
  test_assert(setting_is(*mix, "data_type", "rgba"));
  test_assert(setting_is(*mix, "blend_type", "multiply"));
  const material::Value *clamp = material::find_setting(*mix, "clamp_result");
  test_assert(clamp && clamp->i == 1);
  const material::Socket *fac = &mix->inputs[0];
  test_assert(is(fac->identifier, "Factor_Float") && near(fac->value.v[0], 0.25f));
  bool a_red = false, b_blue = false;
  for (const material::Socket &s : mix->inputs) {
    a_red = a_red || (is(s.identifier, "A_Color") && near(s.value.v[0], 1));
    b_blue = b_blue || (is(s.identifier, "B_Color") && near(s.value.v[2], 1));
  }
  test_assert(a_red && b_blue);
  test_assert(near(mix->location[0], 10) && near(mix->location[1], 20));

  const material::Node *out = node_named(m.tree, "Material Output");
  test_assert(out && material::is_active_output(*out));
  test_assert(setting_is(*out, "target", "all"));
  bool thickness = false;
  for (const material::Socket &s : out->inputs) {
    thickness = thickness || is(s.identifier, "Thickness");
  }
  test_assert(thickness);
  test_assert(m.tree.links.size() == 1);
  test_assert(is(m.tree.links[0].from_socket, "Result_Color"));
  test_assert(is(m.tree.links[0].to_socket, "Surface"));
}

void test_use_nodes_off(const BlendFile &f, const material::FileFacts &facts)
{
  material::Material m;
  material::export_material(f, find_id(f, "Flat"), facts, m);
  /* 5.0 builds a frame with an EEVEE (Principled) and a Cycles (Diffuse) setup. */
  test_assert(m.has_tree && m.tree.nodes.size() == 5);
  const material::Node *frame = node_named(m.tree, "Frame");
  const material::Node *eevee = node_named(m.tree, "Material Output");
  const material::Node *cycles = node_named(m.tree, "Material Output.001");
  const material::Node *principled = node_named(m.tree, "Principled BSDF");
  test_assert(frame && eevee && cycles && principled &&
              node_named(m.tree, "Diffuse BSDF"));
  test_assert(setting_is(*eevee, "target", "eevee") &&
              material::is_active_output(*eevee));
  test_assert(setting_is(*cycles, "target", "cycles") &&
              !material::is_active_output(*cycles));
  test_assert(near(eevee->location[0], 480));
  test_assert(principled->parent == 0 && eevee->parent == 0);
  const material::Socket &base = principled->inputs[0];
  test_assert(is(base.identifier, "Base Color") && near(base.value.v[2], 0.3f));
  test_assert(m.tree.links.size() == 2);
}

void test_group(const BlendFile &f, const material::FileFacts &facts)
{
  material::NodeGroup g;
  material::export_node_group(f, find_id(f, "Group"), facts, g);
  /* 4.0 made the interface from the socket lists: outputs first, subtypes dropped. */
  test_assert(g.interface.size() == 2);
  const material::InterfaceItem &result = g.interface[0];
  const material::InterfaceItem &amount = g.interface[1];
  test_assert(is(result.name, "Result") && result.is_output);
  test_assert(is(result.socket_type, "NodeSocketColor") && !result.has_range);
  test_assert(is(amount.name, "Amount") && !amount.is_output);
  test_assert(is(amount.identifier, "Input_1") &&
              is(amount.socket_type, "NodeSocketFloat"));
  test_assert(near(amount.default_value.v[0], 0.3f) && amount.has_range);
  test_assert(near(amount.min_value, 0) && near(amount.max_value, 1));
}

void test_file(Endian endian, int ptr)
{
  Result<BlendFile> opened =
      BlendFile::from_bytes(BlendBytes{make_file(endian, ptr), Compression::None});
  test_assert(opened.is_ok());
  if (!opened.is_ok()) {
    return;
  }
  const BlendFile &f = *opened;
  const material::FileFacts facts = material::file_facts(f);
  test_assert(!facts.all_eevee);
  test_mix_rgb(f, facts);
  test_use_nodes_off(f, facts);
  test_group(f, facts);
}

} // namespace

int main()
{
  test_file(Endian::Little, 8);
  test_file(Endian::Big, 4);
  test_end;
}
