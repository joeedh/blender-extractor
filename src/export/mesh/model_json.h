#pragma once

/** \file The mesh model as JSON (docs/data-model.md). */

#include "export/mesh/model.h"
#include "value/json_writer.h"

namespace bx::mesh {

struct JsonOptions {
  /** Elide bulk arrays longer than this; -1 writes everything. */
  int max_items = -1;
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
