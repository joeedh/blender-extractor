/* `blendex info FILE`: what a file is, without decoding any data block. */

#include "blend/blend_file.h"
#include "cli/commands.h"
#include "value/json_writer.h"

#include <cstdio>

namespace bx::cli {

namespace {

/* "2.82" for 282, "4.3" for 403: Blender's own display convention. */
void format_version(int version, char out[16])
{
  const int major = version / 100;
  const int minor = version % 100;
  if (major < 3) {
    snprintf(out, 16, "%d.%02d", major, minor);
  } else {
    snprintf(out, 16, "%d.%d", major, minor);
  }
}

struct IdGroup {
  BlockCode code;
  std::string_view type;
  util::Vector<int32_t, 8> blocks;
};

void write_id_groups(JsonWriter &w,
                     const BlendFile &f,
                     const util::Vector<IdGroup, 16> &groups,
                     const CommonOptions &opts)
{
  w.begin_array();
  for (const IdGroup &g : groups) {
    char code[5];
    g.code.to_string(code);
    w.begin_object();
    w.field("code", code);
    if (!g.type.empty()) {
      w.field("type", g.type);
    }
    w.field("count", int64_t(g.blocks.size()));
    w.key("names");
    w.begin_array(true);
    const int shown =
        int(g.blocks.size()) < opts.max_items ? int(g.blocks.size()) : opts.max_items;
    for (int i = 0; i < shown; i++) {
      const std::string_view name = f.id_name(f.blocks()[g.blocks[i]]);
      /* Drop the two-character code prefix ("MECube" -> "Cube"). */
      w.value(name.size() >= 2 ? name.substr(2) : name);
    }
    w.end_array();
    if (shown < int(g.blocks.size())) {
      w.field("elided", true);
    }
    w.end_object();
  }
  w.end_array();
}

/* Groups by the ID's own type code, so linked placeholders (block code `ID`) are listed
 * under their real type. A placeholder's struct is the bare `ID`, so its type name is
 * borrowed from a local ID of the same code when there is one. */
IdGroup &group_for(util::Vector<IdGroup, 16> &groups,
                   const util::Vector<IdGroup, 16> *type_source,
                   const BlendFile &f,
                   const BlockInfo &b)
{
  const BlockCode code = f.id_code(b);
  for (IdGroup &g : groups) {
    if (g.code == code) {
      return g;
    }
  }
  IdGroup &g = groups.grow_one();
  g.code = code;
  g.type = f.block_struct_name(b);
  if (type_source && b.code == codes::ID) {
    g.type = id_code_struct_name(code);
    for (const IdGroup &src : *type_source) {
      if (src.code == code) {
        g.type = src.type;
      }
    }
  }
  return g;
}

} // namespace

Status run_info(int argc, char **argv)
{
  util::Vector<const char *, 8> args;
  CommonOptions opts;
  if (Status st = parse_common(argc, argv, args, opts); !st.is_ok()) {
    return st;
  }
  if (args.size() != 1) {
    return Status::error(ErrorCode::Usage, "usage: blendex info FILE [--compact]");
  }
  Result<BlendFile> opened = BlendFile::open(args[0]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  const BlendFile &f = opened.value();
  const FileHeader &h = f.header();

  JsonWriter w(stdout, opts.pretty);
  w.begin_object();
  w.field("file", args[0]);
  w.field("compression", compression_name(f.compression()));
  w.field("stored_size", uint64_t(f.stored_size()));
  w.field("size", uint64_t(f.size()));

  char version[16];
  format_version(h.version, version);
  w.key("blender");
  w.begin_object();
  w.field("version", version);
  w.field("file_version", h.version);
  w.field("subversion", f.global().subversion);
  if (f.global().min_version >= 0) {
    char min_version[16];
    format_version(f.global().min_version, min_version);
    w.field("min_version", min_version);
    w.field("min_subversion", f.global().min_subversion);
  }
  if (!f.global().build_hash.empty()) {
    w.field("build_hash", f.global().build_hash);
  }
  w.end_object();

  w.key("header");
  w.begin_object();
  w.field("pointer_size", h.pointer_size);
  w.field("endian", h.endian == Endian::Little ? "little" : "big");
  w.field("format_version", h.format_version);
  w.field("block_header", bhead_kind_name(h.bhead));
  w.end_object();

  int64_t data_blocks = 0;
  util::Vector<IdGroup, 16> local;
  util::Vector<int32_t, 8> libraries;
  for (int i = 0; i < int(f.blocks().size()); i++) {
    const BlockInfo &b = f.blocks()[i];
    if (b.code == codes::DATA) {
      data_blocks++;
    } else if (b.code == codes::LI) {
      libraries.append(i);
    } else if (b.code.is_id() && b.library == -1) {
      group_for(local, nullptr, f, b).blocks.append(i);
    }
  }

  w.key("blocks");
  w.begin_object();
  w.field("total", int64_t(f.blocks().size()));
  w.field("data", data_blocks);
  w.end_object();

  w.key("dna");
  w.begin_object();
  w.field("structs", f.sdna().struct_count());
  w.field("types", f.sdna().type_count());
  w.field("names", f.sdna().name_count());
  w.end_object();

  w.key("ids");
  write_id_groups(w, f, local, opts);

  w.key("libraries");
  w.begin_array();
  for (int32_t li : libraries) {
    util::Vector<IdGroup, 16> linked;
    for (int i = li + 1; i < f.blocks().size(); i++) {
      const BlockInfo &b = f.blocks()[i];
      if (b.code.is_id() && b.library == li) {
        group_for(linked, &local, f, b).blocks.append(i);
      }
    }
    w.begin_object();
    w.field("path", f.library_path(f.blocks()[li]));
    w.key("ids");
    write_id_groups(w, f, linked, opts);
    w.end_object();
  }
  w.end_array();

  if (f.bad_sdna_index_count() || f.sdna().size_mismatch_count()) {
    w.key("warnings");
    w.begin_array();
    if (f.bad_sdna_index_count()) {
      w.value("some blocks have an SDNA index outside the struct table");
    }
    if (f.sdna().size_mismatch_count()) {
      w.value("some SDNA struct sizes differ from the sum of their members");
    }
    w.end_array();
  }

  w.end_object();
  w.finish();
  return Status::ok();
}

} // namespace bx::cli
