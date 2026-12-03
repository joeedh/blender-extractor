#pragma once

/** \file The mesh model as JSON (docs/data-model.md). */

#include "base/byte_sink.h"
#include "export/mesh/model.h"
#include "value/json_writer.h"

namespace bx::mesh {

struct JsonOptions {
  /** Elide bulk arrays longer than this; -1 writes everything. Ignored in buffer mode. */
  int max_items = -1;
  /** Buffer mode: bulk arrays go to this binary stream, and the JSON refers to them by
   * offset (docs/output-format.md). Null writes them as JSON. */
  BinaryOut *buffer = nullptr;
  /** Build option: `corner_normals` for every mesh, not only those with custom normals.
   */
  bool all_normals = false;
};

void write_mesh_json(JsonWriter &w, const Mesh &m, const JsonOptions &opts);

/** A typed bulk envelope `{"$t","n","data"[,"elided","stats"]}` over host memory. */
void write_bulk(JsonWriter &w,
                const char *type_name,
                Prim prim,
                int comps,
                int64_t count,
                const void *data,
                const JsonOptions &opts);

} // namespace bx::mesh
