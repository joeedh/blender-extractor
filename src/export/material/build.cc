#include "export/material/build.h"

#include "export/fields.h"
#include "export/material/edit.h"
#include "export/material/interface.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"
#include "export/material/sync.h"

namespace bx::material {

using namespace exporter;

const IdKind MATERIAL_KIND = {{'M', 'A'}, "Material", "material"};
const IdKind NODE_GROUP_KIND = {{'N', 'T'}, "bNodeTree", "nodetree"};

namespace {

constexpr int64_t NTREE_SHADER = 0;

/* The material's embedded tree, or an invalid view. */
StructView material_tree(const BlendFile &f, const StructView &ma)
{
  const Target t = get_ptr(ma, "nodetree");
  return t.shape == Target::Shape::Structs ? target_struct(f, t, 0) : StructView();
}

void build_tree(const BlendFile &f,
                const StructView &ntree,
                const FileFacts &facts,
                StoredSettings *settings,
                Tree &tree,
                util::Vector<Warning, 1> &warnings)
{
  RuleContext ctx{f, facts, tree, settings, warnings};
  run_before_sync(ctx);
  sync_sockets(tree);
  run_after_sync(ctx);
  (void)ntree;
}

/* Blender gives a group node the sockets of its group's interface; blendex keeps the
 * stored ones, which agree unless the group changed since. For a group linked from
 * another file, that file has the interface. */
void warn_linked_groups(const BlendFile &f,
                        const Tree &tree,
                        util::Vector<Warning, 1> &warnings)
{
  for (const Node &n : tree.nodes) {
    if (n.group >= 0 && f.blocks()[n.group].library >= 0) {
      warn(warnings,
           "linked_group",
           "node '%s' uses a group from another file; its sockets are as stored, not as "
           "that "
           "file's group declares them",
           n.name.c_str());
    }
  }
}

/* Group nodes in `ntree`: the node tree IDs they use. */
void used_groups(const BlendFile &f,
                 const StructView &ntree,
                 util::Vector<int32_t, 16> &out)
{
  util::Vector<StructView, 16> nodes;
  list_items(f, get_struct(ntree, "nodes"), nodes);
  for (const StructView &n : nodes) {
    if (get_str(n, "idname") == "ShaderNodeGroup") {
      const int32_t g = get_id(n, "id");
      bool seen = g < 0;
      for (int32_t o : out) {
        seen = seen || o == g;
      }
      if (!seen) {
        out.append(g);
      }
    }
  }
}

} // namespace

void export_material(const BlendFile &f,
                     int32_t block,
                     const FileFacts &facts,
                     Material &out)
{
  const StructView ma = id_view(f, block);
  out.block = block;
  out.name = ustr(id_name(f, block));
  out.grease_pencil = get_ptr(ma, "gp_style").found();
  const StructView ntree = material_tree(f, ma);
  out.has_tree = ntree.valid();
  StoredSettings settings = read_settings_stored(f, ma, facts, out.has_tree);
  if (out.has_tree) {
    read_tree(f, ntree, out.tree);
  }
  build_tree(f, ntree, facts, &settings, out.tree, out.warnings);
  warn_linked_groups(f, out.tree, out.warnings);
  /* 5.0 gives a tree to materials that had "Use Nodes" off and none stored. */
  out.has_tree = out.has_tree || out.tree.nodes.size() > 0;
  finish_settings(settings, out);
  for (const Node &n : out.tree.nodes) {
    if (!n.known) {
      warn(out.warnings,
           "unknown_node",
           "node '%s' has type %s, whose settings blendex doesn't read",
           n.name.c_str(),
           n.idname.c_str());
    }
  }
}

void export_node_group(const BlendFile &f,
                       int32_t block,
                       const FileFacts &facts,
                       NodeGroup &out)
{
  const StructView ntree = id_view(f, block);
  out.block = block;
  out.name = ustr(id_name(f, block));
  read_interface(f, ntree, out.interface);
  read_tree(f, ntree, out.tree);
  build_tree(f, ntree, facts, nullptr, out.tree, out.warnings);
  warn_linked_groups(f, out.tree, out.warnings);
}

bool is_shader_group(const BlendFile &f, int32_t block)
{
  if (!is_exportable(f, block, NODE_GROUP_KIND)) {
    return false;
  }
  const StructView t = id_view(f, block);
  return get_int(t, "type", -1) == NTREE_SHADER ||
         get_str(t, "idname") == "ShaderNodeTree";
}

void groups_for(const BlendFile &f,
                std::span<const int32_t> materials,
                bool all,
                util::Vector<int32_t, 16> &out)
{
  util::Vector<int32_t, 16> wanted;
  if (all) {
    for (int32_t b = 0; b < int32_t(f.blocks().size()); b++) {
      if (is_shader_group(f, b)) {
        out.append(b);
      }
    }
    return;
  }
  for (int32_t m : materials) {
    const StructView t = material_tree(f, id_view(f, m));
    if (t.valid()) {
      used_groups(f, t, wanted);
    }
  }
  /* Groups inside groups, breadth first. */
  for (int64_t i = 0; i < int64_t(wanted.size()); i++) {
    used_groups(f, id_view(f, wanted[i]), wanted);
  }
  for (int32_t b = 0; b < int32_t(f.blocks().size()); b++) {
    bool used = false;
    for (int32_t w : wanted) {
      used = used || w == b;
    }
    if (used && is_shader_group(f, b)) {
      out.append(b);
    }
  }
}

} // namespace bx::material
