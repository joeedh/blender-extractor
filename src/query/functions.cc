/* The functions applied after `|`: count, first, len, keys, values, schema, raw, as(),
 * export(). */

#include "export/kinds.h"
#include "format/aliases.h"
#include "query/eval.h"

namespace bx::query {

namespace {

Item make_int(int64_t v)
{
  Item it;
  it.kind = Item::Kind::Int;
  it.i = v;
  return it;
}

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

} // namespace

Status Evaluator::functions(Stream &io)
{
  for (const Func &fn : q_.funcs) {
    const std::string_view name = q_.str(fn.name);
    ItemList out;
    if (fn.has_arg2 && name != "export") {
      return error(fn.col, "only export takes a second argument");
    }

    if (name == "count") {
      out.append(make_int(int64_t(io.items.size())));
      io.plural = false;
    } else if (name == "first") {
      if (io.items.size() > 0) {
        out.append(io.items[0]);
      }
      io.plural = false;
    } else if (name == "len") {
      for (const Item &it : io.items) {
        int64_t n = 1;
        if (is_array_like(it)) {
          n = element_count(it);
        } else if (it.kind == Item::Kind::String) {
          n = int64_t(it.str.size());
        } else if (it.kind == Item::Kind::Field && it.f.is_string()) {
          n = int64_t(it.f.as_string().size());
        } else if (it.kind == Item::Kind::Target && it.t.shape == Target::Shape::Bytes) {
          n = it.t.count;
        } else if (it.kind == Item::Kind::Null) {
          n = 0;
        }
        out.append(make_int(n));
      }
    } else if (name == "keys" || name == "values" || name == "schema") {
      for (const Item &it : io.items) {
        int struct_index = -1;
        if (it.kind == Item::Kind::Struct) {
          struct_index = it.s.struct_index();
        } else if ((it.kind == Item::Kind::DnaStruct || it.kind == Item::Kind::Schema) &&
                   name != "values")
        {
          struct_index = it.index;
        } else if (it.kind == Item::Kind::Target &&
                   it.t.shape == Target::Shape::Structs && name != "values")
        {
          struct_index = it.t.struct_index;
        }
        if (struct_index < 0) {
          return error(fn.col,
                       "'%.*s' needs a struct, not %s",
                       int(name.size()),
                       name.data(),
                       it.kind == Item::Kind::Null ? "null" : "this value");
        }
        if (name == "values") {
          for (const Member &m : it.s.members()) {
            Item fi;
            fi.kind = Item::Kind::Field;
            fi.f = it.s.field_at(m);
            out.append(normalize(fi));
          }
          io.plural = true;
          continue;
        }
        Item k;
        k.kind = name == "keys" ? Item::Kind::Keys : Item::Kind::Schema;
        k.index = struct_index;
        k.s = it.s;
        out.append(k);
      }
    } else if (name == "raw") {
      for (const Item &it : io.items) {
        Item r;
        r.kind = Item::Kind::Raw;
        r.file = &file_of(it);
        switch (it.kind) {
        case Item::Kind::Struct:
          r.offset = it.s.offset();
          r.size = it.s.def().size;
          break;
        case Item::Kind::Field:
          r.offset = it.f.offset();
          r.size = it.f.byte_size();
          break;
        case Item::Kind::Target:
          if (!it.t.found()) {
            return error(fn.col, "'raw' of a null or dangling pointer");
          }
          r.offset = it.t.offset;
          r.size = it.t.file->blocks()[it.t.block].length;
          break;
        case Item::Kind::PrimElem:
          r.offset = it.offset;
          r.size = int64_t(prim_bytes(it.prim)) * it.comps;
          break;
        case Item::Kind::Block:
          r.offset = size_t(file_.blocks()[it.index].offset);
          r.size = file_.blocks()[it.index].length;
          break;
        default:
          return error(fn.col, "'raw' needs data from the file");
        }
        out.append(r);
      }
    } else if (name == "as") {
      if (!fn.has_arg) {
        return error(fn.col, "'as' needs a struct name: as(Mesh)");
      }
      for (const Item &it : io.items) {
        const BlendFile &f = file_of(it);
        const int s = find_struct_any(f.sdna(), q_.str(fn.arg));
        if (s == -1) {
          return error(fn.col,
                       "this file's DNA has no struct named '%.*s'",
                       int(fn.arg.len),
                       q_.str(fn.arg).data());
        }
        const int64_t size = f.sdna().struct_at(s).size;
        Item r;
        if (it.kind == Item::Kind::Target && it.t.found()) {
          /* Reinterpret the whole block. */
          r.kind = Item::Kind::Target;
          r.t = it.t;
          r.t.shape = Target::Shape::Structs;
          r.t.struct_index = s;
          r.t.count = size > 0 ? f.blocks()[it.t.block].length / size : 0;
          out.append(normalize(r));
          continue;
        }
        if (it.kind == Item::Kind::Struct || it.kind == Item::Kind::Field) {
          const size_t off =
              it.kind == Item::Kind::Struct ? it.s.offset() : it.f.offset();
          const int32_t owner =
              it.kind == Item::Kind::Struct ? it.s.owner() : it.f.owner();
          r.kind = Item::Kind::Struct;
          r.s = StructView(&f, s, off, owner);
          out.append(r);
          continue;
        }
        return error(fn.col, "'as' needs data from the file");
      }
    } else if (name == "export") {
      const std::string_view what = fn.has_arg ? q_.str(fn.arg) : std::string_view();
      exporter::Kind kind;
      if (!exporter::parse_kind(what, kind)) {
        return error(fn.col,
                     "export needs a type: export(mesh), export(object), "
                     "export(armature) or export(material)");
      }
      bool normals = false;
      if (fn.has_arg2) {
        normals = q_.str(fn.arg2) == "normals" && kind == exporter::Kind::Mesh;
        if (!normals) {
          return error(
              fn.col,
              "export's only option is normals, for meshes: export(mesh, normals)");
        }
      }
      const exporter::IdKind &idk = exporter::id_kind(kind);
      for (const Item &it : io.items) {
        const BlendFile &f = file_of(it);
        const int32_t b = it.kind == Item::Kind::Struct ? it.s.owner() : -1;
        const bool is_id = b >= 0 && it.s.offset() == size_t(f.blocks()[b].offset);
        if (!is_id || !exporter::is_kind(f, b, idk)) {
          return error(fn.col,
                       "export(%s) takes %s IDs, such as %s[*]",
                       idk.word,
                       idk.word,
                       idk.word);
        }
        if (!exporter::is_exportable(f, b, idk)) {
          return error(fn.col,
                       "%s '%.*s' is linked or a library override; it has no data of its "
                       "own in this file",
                       idk.word,
                       int(f.id_name(f.blocks()[b]).size()) - 2,
                       f.id_name(f.blocks()[b]).data() + 2);
        }
        Item r;
        r.kind = Item::Kind::Export;
        r.file = &f;
        r.index = b;
        r.i = int64_t(kind) | (normals ? k_export_normals : 0);
        out.append(r);
      }
    } else {
      return error(fn.col,
                   "unknown function '%.*s'; the functions are: count, first, len, keys, "
                   "values, schema, raw, as(Struct), export(KIND)",
                   int(name.size()),
                   name.data());
    }
    io.items = std::move(out);
  }
  return Status::ok();
}

} // namespace bx::query
