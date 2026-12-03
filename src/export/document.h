#pragma once

/** \file
 * What every export document shares: the `file` and `blender` header, choosing IDs by
 * name, the `linked` list of IDs that can't be exported from this file, and references
 * to other IDs (`IdRef` in docs/data-model.md).
 */

#include "base/status.h"
#include "blend/blend_file.h"
#include "value/json_writer.h"

#include "litestl/util/vector.h"

#include <span>
#include <string_view>

namespace bx::exporter {

/** One kind of exportable ID. */
struct IdKind {
  char code[2];            ///< ID code, e.g. "ME"
  const char *struct_name; ///< the ID's struct, e.g. "Mesh"
  const char *word;        ///< in messages and queries, e.g. "mesh"
};

/** The ID's name without its two-letter code. */
std::string_view id_name(const BlendFile &f, int32_t block);

/**
 * If the ID in `block` is a library override, the ID block it overrides (one linked from
 * another file), else -1. Blender rebuilds an override from that reference when it loads
 * the file.
 */
int32_t override_reference(const BlendFile &f, int32_t block);

bool is_kind(const BlendFile &f, int32_t block, const IdKind &kind);

/** True for an ID of `kind` stored with its own data: local, and not a library override.
 */
bool is_exportable(const BlendFile &f, int32_t block, const IdKind &kind);

/**
 * The blocks to export: the IDs named in `names`, in that order, or every exportable ID
 * of `kind` in file order when `names` is empty. A name that is not a local ID of `kind`,
 * or that is a library override, is an error.
 */
Status choose(const BlendFile &f,
              const IdKind &kind,
              std::span<const std::string_view> names,
              util::Vector<int32_t, 16> &chosen);

/** Opens the document object and writes `file` and `blender`. */
void begin_document(JsonWriter &w, const BlendFile &f, std::string_view file_label);

/** Writes `"linked": [...]`: the IDs of `kind` that are linked, or library overrides.
 * Empty unless `all` (an export of every ID rather than of named ones). */
void write_linked(JsonWriter &w, const BlendFile &f, const IdKind &kind, bool all);

/** Writes an IdRef: the name for a local ID of the main file, or `{"name", "library"}`
 * for a linked one or one that lives in a library file. */
void write_id_ref(JsonWriter &w, const BlendFile &f, int32_t block);

/** An ID to export from a library file. */
struct LinkedEntry {
  const BlendFile *file = nullptr;
  int32_t block = -1;
};

/**
 * With `--linked`: the IDs of `kind` that Blender would load from `f`'s libraries
 * (blend/links.h) and that have their own data there, in the walk's order. Empty when
 * `f` has no library set or following is off.
 */
void linked_entries(const BlendFile &f,
                    const IdKind &kind,
                    util::Vector<LinkedEntry, 16> &out);

/** Writes `"library"` for an entry exported from a library file; nothing for the main
 * file. */
void write_entry_library(JsonWriter &w, const BlendFile &f);

/** Writes `"libraries": [...]`: the libraries `f` needs, with their state. */
void write_libraries(JsonWriter &w, const BlendFile &f);

} // namespace bx::exporter
