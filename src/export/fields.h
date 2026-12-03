#pragma once

/** \file
 * Reading single members of a struct view, with fallbacks for members a file's version
 * does not have. Shared by every exporter.
 */

#include "blend/view.h"

#include "litestl/util/vector.h"

#include <string_view>

namespace bx::exporter {

/** An integer member of `s`, or `fallback` when the member does not exist. */
int64_t get_int(const StructView &s, std::string_view name, int64_t fallback = 0);
/** A float or double member of `s`, or `fallback`. */
double get_double(const StructView &s, std::string_view name, double fallback = 0);
/**
 * Up to `n` values of a numeric member into `out`: all elements of an array member (a
 * `float[3]`, or a `float[4][4]` flattened in storage order), or one scalar. Returns how
 * many were read; `out` is untouched past that.
 */
int get_floats(const StructView &s, std::string_view name, float *out, int n);
/** A char-array member of `s` as a string, or "". */
std::string_view get_str(const StructView &s, std::string_view name);
/** The target of pointer member `name`, or a null target. */
Target get_ptr(const StructView &s, std::string_view name);
/** An embedded struct member, or an invalid view. */
StructView get_struct(const StructView &s, std::string_view name);
/**
 * Item `i` of the pointer array that pointer member `name` points to (`Material **mat`):
 * the block of the ID it points to, or -1 when the array is short, the item is null, or
 * it does not resolve to an ID.
 */
int32_t pointer_array_id(const StructView &s, std::string_view name, int64_t i);
/**
 * Item `i` of a pointer array of data blocks (`bNodeTreeInterfaceItem **items_array`), as
 * the struct its block was written as. Invalid when out of range, null or dangling.
 */
StructView pointer_array_struct(const StructView &s, std::string_view name, int64_t i);
/** The ID block that pointer member `name` points to, or -1. */
int32_t get_id(const StructView &s, std::string_view name);
/** Appends the items of `ListBase` view `list` to `out`, in order. Nothing for an
 * invalid view. */
void list_items(const BlendFile &f,
                const StructView &list,
                util::Vector<StructView, 16> &out);
/** True if the struct definition has member `name` (stored or current name). */
bool has_member(const StructView &s, std::string_view name);

} // namespace bx::exporter
