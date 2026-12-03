#include "blend/links.h"

#include "blend/view.h"

#include "litestl/util/alloc.h"

namespace bx {

namespace alloc = litestl::alloc;

namespace {

/* `ID.flag`: a placeholder Blender loads only if something else reaches it. */
constexpr int64_t ID_FLAG_INDIRECT_WEAK_LINK = 1 << 11;

/* Pointers Blender's expand step does not follow: sibling and runtime links in the ID
 * header, the owner of embedded data, weak links (view layers, workspaces, viewer
 * paths) and loop-backs (a shape key's mesh, a proxy's source). */
bool skipped(std::string_view st, std::string_view m)
{
  if (m == "owner_id") {
    return true;
  }
  if (st == "ID") {
    return m == "next" || m == "prev" || m == "newid" || m == "lib" || m == "orig_id" ||
           m == "py_instance";
  }
  struct Pair {
    const char *st, *m;
  };
  static const Pair pairs[] = {
      {"Key", "from"},
      {"Object", "proxy_from"},
      {"Base", "object"},
      {"LayerCollection", "collection"},
      {"WorkSpace", "pin_scene"},
      {"WorkSpace", "sequencer_scene"},
      {"IDViewerPathElem", "id"},
  };
  for (const Pair &p : pairs) {
    if (st == p.st && m == p.m) {
      return true;
    }
  }
  return st.size() > 14 && st.substr(st.size() - 14) == "ViewerPathElem" &&
         m == "source_node_tree";
}

/* A pointer to follow, at `offset` in its struct. `array` marks a `**` member, whose
 * target block is an array of ID pointers. */
struct Slot {
  int64_t offset;
  bool array;
};

/* Per file: the ID-pointer slots of each struct, built on first use. */
class SlotTable {
public:
  explicit SlotTable(const BlendFile *f) : f_(*f)
  {
    built_.resize(size_t(f_.sdna().struct_count()));
    slots_.resize(size_t(f_.sdna().struct_count()));
    for (size_t i = 0; i < built_.size(); i++) {
      built_[i] = 0;
    }
  }

  const util::Vector<Slot, 4> &get(int s)
  {
    if (!built_[s]) {
      built_[s] = 1;
      build(s, slots_[s]);
    }
    return slots_[s];
  }

private:
  void build(int s, util::Vector<Slot, 4> &out)
  {
    const Sdna &sdna = f_.sdna();
    const std::string_view st = sdna.struct_at(s).name;
    for (const Member &m : sdna.members(s)) {
      if (skipped(st, m.decl.id)) {
        continue;
      }
      const int64_t n = m.decl.array_len();
      if (m.kind == MemberKind::Pointer) {
        if (m.decl.paren_pointer) {
          continue;
        }
        const bool array = m.decl.pointer_depth >= 2;
        const int pointee = sdna.struct_for_type(m.type_index);
        if (!array && pointee >= 0 && !f_.is_id_struct(pointee)) {
          continue; /* typed DATA: never an ID */
        }
        for (int64_t k = 0; k < n; k++) {
          out.append({m.offset + k * m.elem_size, array});
        }
      } else if (m.kind == MemberKind::Struct) {
        const util::Vector<Slot, 4> &sub = get(m.struct_index);
        for (int64_t k = 0; k < n; k++) {
          for (const Slot &sl : sub) {
            out.append({m.offset + k * m.elem_size + sl.offset, sl.array});
          }
        }
      }
    }
  }

  const BlendFile &f_;
  util::Vector<uint8_t, 16> built_;
  util::Vector<util::Vector<Slot, 4>, 16> slots_;
};

class Walker {
public:
  Walker(Libraries &libs, LinkClosure &out) : libs_(libs), out_(out)
  {
  }

  void run()
  {
    const BlendFile &main = libs_.main();
    for (int32_t b : main.id_blocks()) {
      const BlockInfo &info = main.blocks()[b];
      if (info.library < 0 || weak(main, b)) {
        continue;
      }
      reach(main, b);
    }
    for (size_t i = 0; i < out_.ids.size(); i++) {
      const LinkedId id = out_.ids[i];
      scan(id.entry, id.block);
    }
  }

private:
  bool weak(const BlendFile &f, int32_t b)
  {
    const StructView v = id_view(f, b);
    const std::optional<FieldView> flag = v.valid() ? v.field("flag") : std::nullopt;
    return flag && (flag->as_int() & ID_FLAG_INDIRECT_WEAK_LINK) != 0;
  }

  /* An ID block of `f` that something points to: a placeholder to follow, or a real ID
   * of a library. IDs of the main file are not linked data. */
  void reach(const BlendFile &f, int32_t b)
  {
    if (f.blocks()[b].library >= 0) {
      const Followed fw = libs_.follow(f, b);
      if (fw.entry > 0) {
        note_library(fw.entry);
      }
      if (fw.result == Followed::Result::Found) {
        add(fw.entry, fw.block);
      }
      return;
    }
    if (f.libraries() == &libs_ && f.library_entry() > 0) {
      add(f.library_entry(), b);
    }
  }

  void note_library(int e)
  {
    for (int x : out_.libraries) {
      if (x == e) {
        return;
      }
    }
    out_.libraries.append(e);
  }

  void add(int entry, int32_t block)
  {
    while (int(seen_.size()) <= entry) {
      seen_.append(util::Vector<uint8_t, 4>());
    }
    util::Vector<uint8_t, 4> &seen = seen_[entry];
    if (seen.size() == 0) {
      seen.resize(libs_.entry(entry).file->blocks().size());
      for (size_t i = 0; i < seen.size(); i++) {
        seen[i] = 0;
      }
    }
    if (seen[size_t(block)]) {
      return;
    }
    seen[size_t(block)] = 1;
    out_.ids.append({entry, block});
  }

  SlotTable &table(int entry)
  {
    while (int(tables_.size()) <= entry) {
      tables_.append(nullptr);
    }
    if (!tables_[entry]) {
      tables_[entry] = alloc::New<SlotTable>("bx::SlotTable", libs_.open(entry));
    }
    return *tables_[entry];
  }

  void follow_pointer(const BlendFile &f, int32_t id_block, uint64_t old)
  {
    const Resolved r = f.resolve(old, id_block, true);
    if (r.state != Resolved::State::Found || r.block == id_block) {
      return;
    }
    const BlockInfo &t = f.blocks()[r.block];
    if (!t.code.is_id() || t.code == codes::LI) {
      return;
    }
    reach(f, r.block);
  }

  /* Every ID pointer in the ID block and the DATA blocks it owns. */
  void scan(int entry, int32_t id_block)
  {
    const BlendFile &f = *libs_.open(entry);
    SlotTable &slots = table(entry);
    const EndianReader &rd = f.reader();
    const int psize = f.header().pointer_size;
    const BlockList &blocks = f.blocks();
    for (int32_t b = id_block; b < int32_t(blocks.size()); b++) {
      const BlockInfo &info = blocks[b];
      if (b != id_block && (info.code != codes::DATA || info.owner != id_block)) {
        break;
      }
      const int s = info.sdna_index;
      if (s <= 0 || s >= f.sdna().struct_count()) {
        continue; /* raw data: only `**` members say what it holds */
      }
      const int64_t size = f.sdna().struct_at(s).size;
      if (size <= 0) {
        continue;
      }
      int64_t count = info.length / size;
      count = count < info.count ? count : info.count;
      for (const Slot &sl : slots.get(s)) {
        for (int64_t k = 0; k < count; k++) {
          const uint64_t old =
              rd.pointer(size_t(info.offset + k * size + sl.offset), psize);
          if (old == 0) {
            continue;
          }
          if (!sl.array) {
            follow_pointer(f, id_block, old);
            continue;
          }
          const Resolved arr = f.resolve(old, id_block, false);
          if (arr.state != Resolved::State::Found ||
              blocks[arr.block].code != codes::DATA)
          {
            continue;
          }
          const BlockInfo &a = blocks[arr.block];
          for (int64_t i = 0; i + psize <= a.length; i += psize) {
            follow_pointer(f, id_block, rd.pointer(size_t(a.offset + i), psize));
          }
        }
      }
    }
  }

public:
  ~Walker()
  {
    for (SlotTable *t : tables_) {
      alloc::Delete(t);
    }
  }

private:
  Libraries &libs_;
  LinkClosure &out_;
  util::Vector<util::Vector<uint8_t, 4>, 8> seen_;
  util::Vector<SlotTable *, 8> tables_;
};

} // namespace

void collect_linked(Libraries &libs, LinkClosure &out)
{
  if (!libs.following()) {
    return;
  }
  Walker w(libs, out);
  w.run();
}

void reported_libraries(Libraries &libs, util::Vector<int, 8> &out)
{
  if (!libs.following()) {
    for (int e = 1; e < libs.size(); e++) {
      libs.open(e); /* marks it `not_opened` */
      out.append(e);
    }
    return;
  }
  LinkClosure closure;
  collect_linked(libs, closure);
  out = closure.libraries;
}

} // namespace bx
