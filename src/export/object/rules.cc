#include "export/object/rules.h"

#include "export/fields.h"
#include "export/mesh/read.h"
#include "export/unique_name.h"

#include <cstdio>
#include <cstring>
#include <utility>

namespace bx::object {

using namespace exporter;

namespace {

constexpr int MOD_BEVEL = 24;
constexpr int MOD_NODES = 57;
constexpr int MOD_NORMAL_EDIT = 50;
constexpr int MOD_WEIGHTED_NORMAL = 54;
constexpr int MOD_BEVEL_HARDEN_NORMALS = 1 << 15;
constexpr int WEIGHTED_NORMAL_KEEP_SHARP = 1 << 0;
constexpr int ME_AUTOSMOOTH_LEGACY = 1 << 5;
constexpr int OB_MESH = 1;

/* What the rules need of each modifier, beside the model entry. */
struct Item {
  Modifier mod;
  int64_t flag = 0;   ///< WeightedNormalModifierData.flag
  int64_t flags = 0;  ///< BevelModifierData.flags
  int32_t group = -1; ///< NodesModifierData.node_group
  bool auto_smooth_group = false;
};

/* Blender's node group for auto smooth: ten nodes of these types, in this order. Blender
 * also checks the links and settings; the node types are enough to tell it apart. */
bool is_auto_smooth_group(const BlendFile &f, int32_t block)
{
  static constexpr const char *idnames[10] = {"NodeGroupOutput",
                                              "NodeGroupInput",
                                              "NodeGroupInput",
                                              "GeometryNodeSetShadeSmooth",
                                              "GeometryNodeSetShadeSmooth",
                                              "GeometryNodeInputMeshEdgeAngle",
                                              "GeometryNodeInputEdgeSmooth",
                                              "GeometryNodeInputShadeSmooth",
                                              "FunctionNodeBooleanMath",
                                              "FunctionNodeCompare"};
  const StructView nodes = get_struct(id_view(f, block), "nodes");
  if (!nodes.valid()) {
    return false;
  }
  ListIter it(f, nodes);
  int i = 0;
  for (StructView n = it.next(); n.valid(); n = it.next(), i++) {
    if (i >= 10 || get_str(n, "idname") != idnames[i]) {
      return false;
    }
  }
  return i == 10;
}

/* Inserts `it` before index `at`. */
void insert_at(util::Vector<Item, 8> &items, int at, Item &&it)
{
  items.append(std::move(it));
  for (int j = int(items.size()) - 1; j > at; j--) {
    std::swap(items[j], items[j - 1]);
  }
}

Item added(const util::Vector<Item, 8> &items, const char *name)
{
  Item it;
  it.mod.name = unique_name(name, [&](std::string_view n) {
    for (const Item &x : items) {
      if (std::string_view(x.mod.name.c_str()) == n) {
        return true;
      }
    }
    return false;
  });
  it.mod.type = "nodes";
  it.mod.type_number = MOD_NODES;
  it.mod.added_on_load = true;
  return it;
}

bool mesh_has_custom_normals(const BlendFile &f, int32_t mesh_block)
{
  util::Vector<mesh::CdLayer, 16> layers;
  mesh::collect_layers(f, id_view(f, mesh_block), "ldata", mesh::Domain::Corner, layers);
  for (const mesh::CdLayer &l : layers) {
    if (l.type == 41) { /* CD_CUSTOMLOOPNORMAL */
      return true;
    }
  }
  return false;
}

void realize_instances(const BlendFile &f, util::Vector<Item, 8> &items)
{
  /* Only the modifiers stored in the file are visited, not those this adds. */
  util::Vector<int, 8> originals;
  for (int i = 0; i < int(items.size()); i++) {
    originals.append(i);
  }
  int shift = 0;
  for (int orig : originals) {
    const int i = orig + shift;
    if (items[i].mod.type_number != MOD_NODES) {
      continue;
    }
    if (i + 1 >= int(items.size())) {
      break;
    }
    if (items[i + 1].mod.type_number == MOD_NODES || items[i].group < 0) {
      continue;
    }
    (void)f;
    Item it = added(items, "Realize Instances 2.93 Legacy");
    insert_at(items, i + 1, std::move(it));
    shift++;
  }
}

void auto_smooth(const BlendFile &f, int32_t mesh_block, util::Vector<Item, 8> &items)
{
  if (mesh_block < 0 || !(get_int(id_view(f, mesh_block), "flag") & ME_AUTOSMOOTH_LEGACY))
  {
    return;
  }
  bool custom_normals = mesh_has_custom_normals(f, mesh_block);
  if (custom_normals) {
    return;
  }
  /* The list is walked as it changes: an Auto Smooth added before the last modifier is
   * reached later, and its node group then stops the walk. */
  for (int i = 0; i < int(items.size()); i++) {
    const Item &it = items[i];
    const int t = it.mod.type_number;
    if (t == MOD_WEIGHTED_NORMAL || t == MOD_NORMAL_EDIT) {
      custom_normals = true;
    }
    if (t == MOD_BEVEL && (it.flags & MOD_BEVEL_HARDEN_NORMALS)) {
      custom_normals = true;
    }
    if (t == MOD_WEIGHTED_NORMAL && (it.flag & WEIGHTED_NORMAL_KEEP_SHARP)) {
      Item a = added(items, "Auto Smooth");
      a.auto_smooth_group = true;
      insert_at(items, int(items.size()) - 1, std::move(a));
      if (i == int(items.size()) - 2) {
        i++; /* inserted before the current item: it is not visited */
      }
    }
    if (t == MOD_NODES && items[i].auto_smooth_group) {
      custom_normals = true;
      break;
    }
  }
  if (!custom_normals) {
    Item a = added(items, "Auto Smooth");
    a.auto_smooth_group = true;
    items.append(std::move(a));
  }
}

} // namespace

void add_load_time_modifiers(const BlendFile &f, const StructView &ob, Object &o)
{
  const int v = f.header().version * 1000 + f.global().subversion;
  if (v >= 402022) {
    return;
  }
  util::Vector<Item, 8> items;
  const StructView list = get_struct(ob, "modifiers");
  if (list.valid()) {
    ListIter it(f, list);
    int i = 0;
    for (StructView item = it.next(); item.valid() && i < int(o.modifiers.size());
         item = it.next(), i++)
    {
      Item m;
      m.mod = o.modifiers[i];
      m.flag = get_int(item, "flag");
      m.flags = get_int(item, "flags");
      if (m.mod.type_number == MOD_NODES) {
        m.group = get_id(item, "node_group");
        m.auto_smooth_group = m.group >= 0 && is_auto_smooth_group(f, m.group);
      }
      items.append(std::move(m));
    }
  }
  if (int(items.size()) != int(o.modifiers.size())) {
    return; /* the list could not be read the same way twice; leave it alone */
  }
  if (v < 300035) {
    realize_instances(f, items);
  }
  if (int(get_int(ob, "type")) == OB_MESH) {
    auto_smooth(f, get_id(ob, "data"), items);
  }
  o.modifiers.clear();
  for (Item &it : items) {
    o.modifiers.append(std::move(it.mod));
  }
}

} // namespace bx::object
