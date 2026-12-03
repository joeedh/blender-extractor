/* Writing query results: one item, and the whole stream (`run_query`). */

#include "blend/libraries.h"
#include "export/kinds.h"
#include "query/eval.h"
#include "query/parser.h"
#include "value/schema.h"

#include <cstdio>

namespace bx::query {

namespace {

int prim_bytes(Prim p)
{
  switch (p) {
  case Prim::I16:
  case Prim::U16:
    return 2;
  case Prim::I32:
  case Prim::U32:
  case Prim::F32:
    return 4;
  case Prim::I64:
  case Prim::U64:
  case Prim::F64:
    return 8;
  default:
    return 1;
  }
}

void write_prim(JsonWriter &w, const EndianReader &r, Prim p, size_t off)
{
  switch (p) {
  case Prim::F32:
    w.value_f32(r.f32(off));
    return;
  case Prim::F64:
    w.value(r.f64(off));
    return;
  case Prim::Bool:
    w.value(r.u8(off) != 0);
    return;
  case Prim::U64:
    w.value(r.u64(off));
    return;
  case Prim::I64:
    w.value(r.i64(off));
    return;
  case Prim::I32:
    w.value(int64_t(r.i32(off)));
    return;
  case Prim::U32:
    w.value(int64_t(r.u32(off)));
    return;
  case Prim::I16:
    w.value(int64_t(r.i16(off)));
    return;
  case Prim::U16:
    w.value(int64_t(r.u16(off)));
    return;
  case Prim::Char:
  case Prim::I8:
    w.value(int64_t(int8_t(r.u8(off))));
    return;
  default:
    w.value(int64_t(r.u8(off)));
    return;
  }
}

/* The block whose payload contains file offset `off`, or -1. */
int32_t block_at(const BlendFile &f, size_t off)
{
  const BlockList &blocks = f.blocks();
  int32_t lo = 0, hi = int32_t(blocks.size()) - 1, found = -1;
  while (lo <= hi) {
    const int32_t mid = (lo + hi) / 2;
    if (size_t(blocks[mid].offset) <= off) {
      found = mid;
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  if (found >= 0 && off < size_t(blocks[found].offset + blocks[found].length)) {
    return found;
  }
  return -1;
}

void write_version(JsonWriter &w, const char *key, int v)
{
  char buf[16];
  snprintf(buf, sizeof(buf), v < 300 ? "%d.%02d" : "%d.%d", v / 100, v % 100);
  w.field(key, std::string_view(buf));
}

void write_file_summary(JsonWriter &w, const BlendFile &f)
{
  w.begin_object();
  write_version(w, "blender", f.header().version);
  w.field("file_version", f.header().version);
  w.field("subversion", f.global().subversion);
  w.field("pointer_size", f.header().pointer_size);
  w.field("endian", f.header().endian == Endian::Little ? "little" : "big");
  w.field("compression",
          f.compression() == Compression::Gzip   ? "gzip"
          : f.compression() == Compression::Zstd ? "zstd"
                                                 : "none");
  w.field("size", int64_t(f.size()));
  w.field("blocks", int64_t(f.blocks().size()));
  /* ID counts per code, local and linked, in first-seen order. */
  struct Count {
    BlockCode code;
    int64_t local = 0;
    int64_t linked = 0;
  };
  util::Vector<Count, 32> counts;
  for (int32_t b : f.id_blocks()) {
    const BlockInfo &info = f.blocks()[b];
    const BlockCode code = f.id_code(info);
    Count *c = nullptr;
    for (Count &e : counts) {
      if (e.code == code) {
        c = &e;
      }
    }
    if (!c) {
      Count e;
      e.code = code;
      counts.append(e);
      c = &counts[counts.size() - 1];
    }
    (info.library >= 0 ? c->linked : c->local)++;
  }
  w.key("ids");
  w.begin_object();
  for (const Count &c : counts) {
    char code[5];
    c.code.to_string(code);
    w.key(code);
    if (c.linked == 0) {
      w.value(c.local);
    } else {
      w.begin_object();
      w.field("local", c.local);
      w.field("linked", c.linked);
      w.end_object();
    }
  }
  w.end_object();
  w.end_object();
}

} // namespace

void write_item(const Evaluator &ev,
                Materializer &main_m,
                JsonWriter &w,
                const Item &it,
                const MaterializeOptions &opts)
{
  /* Items from a library file are written with a materializer for that file. */
  const BlendFile &f = ev.file_of(it);
  Materializer lib_m(f, w, opts);
  Materializer &m = &f == &ev.file() ? main_m : lib_m;
  switch (it.kind) {
  case Item::Kind::Struct:
    m.write_struct(it.s, opts.depth);
    return;
  case Item::Kind::Field:
    m.write_field(it.f, opts.depth);
    return;
  case Item::Kind::Target:
    if (it.t.found()) {
      m.write_target(it.t, opts.depth);
    } else {
      m.write_ref(it.t);
    }
    return;
  case Item::Kind::List:
    m.write_list(it.s, opts.depth + 1);
    return;
  case Item::Kind::PrimElem:
    if (it.comps == 1) {
      write_prim(w, f.reader(), it.prim, it.offset);
      return;
    }
    w.begin_array(true);
    for (int c = 0; c < it.comps; c++) {
      write_prim(w, f.reader(), it.prim, it.offset + size_t(c * prim_bytes(it.prim)));
    }
    w.end_array();
    return;
  case Item::Kind::Int:
    if (it.hex) {
      char buf[24];
      snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)it.i);
      w.value(std::string_view(buf));
      return;
    }
    w.value(it.i);
    return;
  case Item::Kind::Float:
    w.value(it.d);
    return;
  case Item::Kind::String:
    w.value(it.str);
    return;
  case Item::Kind::Bool:
    w.value(it.i != 0);
    return;
  case Item::Kind::Null:
    w.null();
    return;
  case Item::Kind::Block: {
    const BlockInfo &b = f.blocks()[it.index];
    char code[5];
    b.code.to_string(code);
    char old[24];
    snprintf(old, sizeof(old), "0x%llx", (unsigned long long)b.old);
    w.begin_object();
    w.field("index", it.index);
    w.field("code", std::string_view(code));
    w.field("struct", f.block_struct_name(b));
    w.field("count", b.count);
    w.field("length", b.length);
    w.field("old", std::string_view(old));
    w.key("owner");
    if (b.owner >= 0) {
      char ref[600];
      const int n = Materializer::ref_text(f, b.owner, ref, int(sizeof(ref)));
      w.value(std::string_view(ref, size_t(n < int(sizeof(ref)) ? n : 0)));
    } else {
      w.null();
    }
    w.end_object();
    return;
  }
  case Item::Kind::DnaStruct: {
    const StructDef &def = f.sdna().struct_at(it.index);
    w.begin_object();
    w.field("name", def.name);
    w.field("size", def.size);
    w.field("members", def.member_count);
    w.end_object();
    return;
  }
  case Item::Kind::Schema:
    write_struct_schema(w, f.sdna(), it.index);
    return;
  case Item::Kind::Library: {
    const Libraries &libs = *ev.file().libraries();
    const LibraryEntry &e = libs.entry(it.index);
    w.begin_object();
    w.field("path", libs.label(it.index));
    w.field("resolved", std::string_view(e.key.c_str(), e.key.size()));
    w.field("status", library_state_name(e.state));
    if (e.message.size() > 0) {
      w.field("message", std::string_view(e.message.c_str(), e.message.size()));
    }
    w.end_object();
    return;
  }
  case Item::Kind::Keys:
    w.begin_array(true);
    for (const Member &mem : f.sdna().members(it.index)) {
      w.value(mem.decl.id);
    }
    w.end_array();
    return;
  case Item::Kind::Raw: {
    const int64_t cap = opts.full ? it.size : int64_t(opts.max_items) * 4;
    const int64_t shown = it.size < cap ? it.size : cap;
    std::span<const uint8_t> bytes = f.reader().slice(it.offset, size_t(shown));
    util::Vector<char, 512> hex;
    static const char digits[] = "0123456789abcdef";
    for (uint8_t b : bytes) {
      hex.append(digits[b >> 4]);
      hex.append(digits[b & 15]);
    }
    const int32_t block = block_at(f, it.offset);
    w.begin_object();
    w.field("offset", int64_t(it.offset));
    w.field("size", it.size);
    w.key("block");
    if (block >= 0) {
      char ref[600];
      const int n = Materializer::ref_text(f, block, ref, int(sizeof(ref)));
      w.value(std::string_view(ref, size_t(n < int(sizeof(ref)) ? n : 0)));
    } else {
      w.null();
    }
    w.field("hex", std::string_view(hex.data(), hex.size()));
    if (shown < it.size) {
      w.field("elided", true);
    }
    w.end_object();
    return;
  }
  case Item::Kind::File:
    write_file_summary(w, f);
    return;
  case Item::Kind::Export: {
    mesh::JsonOptions jo;
    jo.max_items = opts.full ? -1 : opts.max_items;
    jo.all_normals = (it.i & k_export_normals) != 0;
    exporter::write_one(w, f, exporter::Kind(it.i & ~k_export_normals), it.index, jo);
    return;
  }
  }
}

Status run_query(const BlendFile &file,
                 std::string_view text,
                 const MaterializeOptions &opts,
                 JsonWriter &w)
{
  Result<Query> q = parse(text);
  if (!q.is_ok()) {
    return q.status();
  }
  Evaluator ev(file, *q);
  Stream stream;
  if (Status st = ev.run(stream); !st.is_ok()) {
    return st;
  }

  Materializer m(file, w, opts);
  const int64_t n = int64_t(stream.items.size());
  if (!stream.plural && n <= 1) {
    if (n == 0) {
      w.null();
    } else {
      write_item(ev, m, w, stream.items[0], opts);
    }
    w.finish();
    return Status::ok();
  }
  /* A plural result, or a singular one that mapped over an array. */
  const int64_t shown = opts.full || n <= opts.max_items ? n : opts.max_items;
  w.begin_array();
  for (int64_t i = 0; i < shown; i++) {
    write_item(ev, m, w, stream.items[i], opts);
  }
  if (shown < n) {
    w.begin_object();
    w.field("$elided", n - shown);
    w.end_object();
  }
  w.end_array();
  w.finish();
  return Status::ok();
}

} // namespace bx::query
