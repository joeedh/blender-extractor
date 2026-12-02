#pragma once

/** \file
 * Writes views as JSON, following the conventions in docs/output-format.md:
 *
 * - A struct is an object with `$type` (and `$id` for an ID), then its members, under
 *   their stored names.
 * - Pointers to IDs are always references (`{"$ref":"ME:Cube"}`), never expanded, so
 *   one ID never pulls in the whole graph. Other pointers expand while depth remains,
 *   and become `{"$ref":"ME:Cube/0x…"}` once it runs out.
 * - Arrays reached through a pointer are typed envelopes: `{"$t","n","data"}`. Longer
 *   than `max_items`, `data` keeps the head and tail and `elided` names the omitted index
 *   range; primitive envelopes then also carry per-component `stats`.
 * - CustomData layer data is typed from the CD type table (see format/cd_types.h).
 */

#include "blend/view.h"
#include "value/json_writer.h"

namespace bx {

struct MaterializeOptions {
  /** Levels of nested structs, pointers and lists to expand. */
  int depth = 2;
  /** Array elements to show before eliding. */
  int max_items = 64;
  /** Never elide. */
  bool full = false;
};

class Materializer {
public:
  Materializer(const BlendFile &file, JsonWriter &w, const MaterializeOptions &opts)
      : file_(file), w_(w), opts_(opts)
  {
  }

  /** A struct value and its members, expanding `depth` more levels. */
  void write_struct(const StructView &s, int depth);
  /** A member value. */
  void write_field(const FieldView &f, int depth);
  /** What a pointer leads to: null, a reference, or (depth permitting) the data. */
  void write_pointer(const Target &t, int depth);
  /** The data a resolved pointer leads to. IDs are written in full. */
  void write_target(const Target &t, int depth);
  /** The items of a ListBase value. */
  void write_list(const StructView &listbase, int depth);
  /** `{"$ref":...}`, `{"$dangling":...}` or null. */
  void write_ref(const Target &t);

  /** Writes the reference text of block `block` ("ME:Cube", "ME:Cube/0x1a2b") into
   * `buf`, returning its length. */
  static int ref_text(const BlendFile &file, int32_t block, char *buf, int cap);

private:
  void write_scalar(const FieldView &f);
  void write_prims(const Target &t);
  void write_cd_layer_data(const StructView &layer, const FieldView &data, int depth);
  void write_elided_range(int64_t n, int64_t &head, int64_t &tail) const;

  const BlendFile &file_;
  JsonWriter &w_;
  MaterializeOptions opts_;
};

} // namespace bx
