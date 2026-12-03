#include "export/armature/bones.h"

#include "export/fields.h"

#include "litestl/util/set.h"

namespace bx::armature {

using namespace exporter;

namespace {

/* The items of a ListBase, in order. */
void list_items(const BlendFile &f,
                const StructView &list,
                util::Vector<StructView, 16> &out)
{
  if (!list.valid()) {
    return;
  }
  ListIter it(f, list);
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    out.append(item);
  }
}

} // namespace

void collect_bones(const BlendFile &f,
                   const StructView &arm,
                   util::Vector<BoneVisit, 64> &out)
{
  struct Pending {
    StructView bone;
    int parent;
  };
  util::Vector<Pending, 64> stack;
  util::Set<size_t> seen;

  util::Vector<StructView, 16> roots;
  list_items(f, get_struct(arm, "bonebase"), roots);
  for (int i = int(roots.size()) - 1; i >= 0; i--) {
    stack.append({roots[i], -1});
  }
  while (stack.size() > 0) {
    const Pending p = stack[stack.size() - 1];
    stack.pop_back();
    if (seen.contains(p.bone.offset())) {
      continue;
    }
    seen.add(p.bone.offset());
    const int index = int(out.size());
    out.append({p.bone, p.parent});
    util::Vector<StructView, 16> children;
    list_items(f, get_struct(p.bone, "childbase"), children);
    for (int i = int(children.size()) - 1; i >= 0; i--) {
      stack.append({children[i], index});
    }
  }
}

} // namespace bx::armature
