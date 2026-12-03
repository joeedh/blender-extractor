#include "export/document.h"

#include "blend/libraries.h"
#include "blend/links.h"
#include "blend/view.h"
#include "export/fields.h"

#include <cstdio>

namespace bx::exporter {

namespace {

bool is_local(const BlendFile &f, int32_t b, const IdKind &kind)
{
  const BlockInfo &info = f.blocks()[b];
  return info.library < 0 && f.block_struct_name(info) == kind.struct_name;
}

void write_library(JsonWriter &w, const BlendFile &f, int32_t b)
{
  const std::string_view lib = id_library(f, b);
  if (!lib.empty()) {
    w.field("library", lib);
  }
}

/* Finds the local ID called `want`, or explains why it can't be exported. */
Status find(const BlendFile &f, const IdKind &kind, std::string_view want, int32_t &found)
{
  found = -1;
  for (int32_t b : f.id_blocks()) {
    if (is_kind(f, b, kind) && is_local(f, b, kind) && id_name(f, b) == want) {
      found = b;
      break;
    }
  }
  if (found < 0) {
    return Status::error(ErrorCode::Query,
                         "no local %s named '%.*s'; list them with the query "
                         "'%s[*].name'",
                         kind.word,
                         int(want.size()),
                         want.data(),
                         kind.word);
  }
  const int32_t ref = override_reference(f, found);
  if (ref >= 0) {
    const BlockInfo &ri = f.blocks()[ref];
    const std::string_view lib =
        ri.library >= 0 ? library_label(f, ri.library) : std::string_view();
    return Status::error(ErrorCode::Query,
                         "%s '%.*s' is a library override of '%.*s' in %.*s; Blender "
                         "rebuilds its data from there, so export it from that file",
                         kind.word,
                         int(want.size()),
                         want.data(),
                         int(id_name(f, ref).size()),
                         id_name(f, ref).data(),
                         int(lib.size()),
                         lib.data());
  }
  return Status::ok();
}

} // namespace

std::string_view id_name(const BlendFile &f, int32_t block)
{
  const std::string_view full = f.id_name(f.blocks()[block]);
  return full.size() >= 2 ? full.substr(2) : full;
}

int32_t override_reference(const BlendFile &f, int32_t block)
{
  const StructView me = id_view(f, block);
  std::optional<FieldView> id = me.field("id");
  if (!id || id->kind() != MemberKind::Struct) {
    return -1;
  }
  const Target ov = get_ptr(id->as_struct(), "override_library");
  if (ov.shape != Target::Shape::Structs) {
    return -1;
  }
  const Target ref = get_ptr(target_struct(f, ov, 0), "reference");
  return ref.found() ? ref.block : -1;
}

bool is_kind(const BlendFile &f, int32_t block, const IdKind &kind)
{
  return f.id_code(f.blocks()[block]) == BlockCode::id(kind.code[0], kind.code[1]);
}

bool is_exportable(const BlendFile &f, int32_t block, const IdKind &kind)
{
  return is_kind(f, block, kind) && is_local(f, block, kind) &&
         override_reference(f, block) < 0;
}

Status choose(const BlendFile &f,
              const IdKind &kind,
              std::span<const std::string_view> names,
              util::Vector<int32_t, 16> &chosen)
{
  for (std::string_view want : names) {
    int32_t found;
    if (Status st = find(f, kind, want, found); !st.is_ok()) {
      return st;
    }
    chosen.append(found);
  }
  if (names.empty()) {
    for (int32_t b : f.id_blocks()) {
      if (is_exportable(f, b, kind)) {
        chosen.append(b);
      }
    }
  }
  return Status::ok();
}

void begin_document(JsonWriter &w, const BlendFile &f, std::string_view file_label)
{
  w.begin_object();
  w.field("file", file_label);
  char ver[32];
  const int v = f.header().version;
  const int sub = f.global().subversion;
  /* Files from before 2.42 or so have no subversion (no FileGlobal). */
  if (sub >= 0) {
    snprintf(ver, sizeof(ver), "%d.%d.%d", v / 100, v % 100, sub);
  } else {
    snprintf(ver, sizeof(ver), "%d.%d", v / 100, v % 100);
  }
  w.field("blender", std::string_view(ver));
}

void write_linked(JsonWriter &w, const BlendFile &f, const IdKind &kind, bool all)
{
  w.key("linked");
  w.begin_array();
  if (all) {
    for (int32_t b : f.id_blocks()) {
      if (!is_kind(f, b, kind) || is_exportable(f, b, kind)) {
        continue;
      }
      w.begin_object();
      w.field("name", id_name(f, b));
      write_library(w, f, b);
      const int32_t ref = is_local(f, b, kind) ? override_reference(f, b) : -1;
      if (ref >= 0) {
        w.key("override_of");
        w.begin_object();
        w.field("name", id_name(f, ref));
        write_library(w, f, ref);
        w.end_object();
      }
      w.end_object();
    }
  }
  w.end_array();
}

void write_id_ref(JsonWriter &w, const BlendFile &f, int32_t block)
{
  if (id_library(f, block).empty()) {
    w.value(id_name(f, block));
    return;
  }
  w.begin_object();
  w.field("name", id_name(f, block));
  write_library(w, f, block);
  w.end_object();
}

void linked_entries(const BlendFile &f,
                    const IdKind &kind,
                    util::Vector<LinkedEntry, 16> &out)
{
  Libraries *libs = f.libraries();
  if (!libs || f.library_entry() != 0) {
    return;
  }
  LinkClosure closure;
  collect_linked(*libs, closure);
  for (const LinkedId &id : closure.ids) {
    const BlendFile &lf = *libs->entry(id.entry).file;
    if (is_exportable(lf, id.block, kind)) {
      out.append({&lf, id.block});
    }
  }
}

void write_entry_library(JsonWriter &w, const BlendFile &f)
{
  const std::string_view lib = file_label(f);
  if (!lib.empty()) {
    w.field("library", lib);
  }
}

void write_libraries(JsonWriter &w, const BlendFile &f)
{
  w.key("libraries");
  w.begin_array();
  Libraries *libs = f.libraries();
  if (libs) {
    util::Vector<int, 8> entries;
    reported_libraries(*libs, entries);
    for (int e : entries) {
      const LibraryEntry &le = libs->entry(e);
      w.begin_object();
      w.field("path", libs->label(e));
      w.field("status", library_state_name(le.state));
      if (le.message.size() > 0) {
        w.field("message", std::string_view(le.message.c_str(), le.message.size()));
      }
      w.end_object();
    }
  }
  w.end_array();
}

} // namespace bx::exporter
