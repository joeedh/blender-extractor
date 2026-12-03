#include "blend/libraries.h"

#include "blend/lib_path.h"
#include "fileio/file_bytes.h"

#include "litestl/util/alloc.h"

#include <algorithm>

namespace bx {

namespace alloc = litestl::alloc;

namespace {

std::string_view sv(const util::string &s)
{
  return std::string_view(s.c_str(), s.size());
}

util::string ustr(std::string_view v)
{
  util::string out;
  for (char c : v) {
    out += c;
  }
  return out;
}

bool is_relative(std::string_view stored)
{
  return stored.size() >= 2 && stored[0] == '/' && stored[1] == '/';
}

/* Types Blender never links by name: shape keys, libraries, window managers. Placeholders
 * (block code `ID`) are excluded by their block code. */
bool linkable(BlockCode code)
{
  return code != BlockCode::id('K', 'E') && code != codes::LI &&
         code != BlockCode::id('W', 'M');
}

} // namespace

#ifndef WASM
Result<BlendFile> DiskLoader::load(std::string_view key)
{
  const util::string path = ustr(key);
  return BlendFile::open(path.c_str());
}
#endif

void ProvidedLoader::provide(std::string_view key, ByteBuffer &&bytes)
{
  Provided p;
  p.key = ustr(key);
  p.bytes = std::move(bytes);
  files_.append(std::move(p));
}

void ProvidedLoader::refuse(std::string_view key)
{
  Provided p;
  p.key = ustr(key);
  p.refused = true;
  files_.append(std::move(p));
}

Result<BlendFile> ProvidedLoader::load(std::string_view key)
{
  for (Provided &p : files_) {
    if (!libpath::same(sv(p.key), key)) {
      continue;
    }
    if (p.refused || p.bytes.size() == 0) {
      return Status::error(ErrorCode::Io, "not provided");
    }
    /* Each file is opened once by the set, so the bytes can be handed over. */
    Result<BlendBytes> bytes = load_blend_bytes(std::move(p.bytes));
    if (!bytes.is_ok()) {
      return bytes.status();
    }
    return BlendFile::from_bytes(bytes.take());
  }
  for (const util::string &r : requests_) {
    if (libpath::same(sv(r), key)) {
      return Status::error(ErrorCode::Io, "not provided");
    }
  }
  requests_.append(ustr(key));
  return Status::error(ErrorCode::Io, "not provided");
}

const char *library_state_name(LibraryState s)
{
  switch (s) {
  case LibraryState::Unopened:
    return "unopened";
  case LibraryState::Open:
    return "open";
  case LibraryState::Missing:
    return "missing";
  case LibraryState::Failed:
    return "failed";
  case LibraryState::NotOpened:
    return "not_opened";
  }
  return "unopened";
}

const char *followed_reason(Followed::Result r)
{
  switch (r) {
  case Followed::Result::Found:
    return "found";
  case Followed::Result::MissingLibrary:
    return "missing_library";
  case Followed::Result::MissingId:
    return "missing_id";
  case Followed::Result::MainFile:
    return "main_file";
  }
  return "missing_library";
}

Libraries::Libraries(BlendFile &main, std::string_view main_path, LibraryLoader *loader)
    : loader_(loader)
{
  LibraryEntry *e = alloc::New<LibraryEntry>("bx::LibraryEntry");
  if (!libpath::normalize(main_path, e->key)) {
    e->key = ustr(main_path);
  }
  e->state = LibraryState::Open;
  e->file = &main;
  entries_.append(e);
  main.attach(this, 0);
  /* The main file's own libraries first, so their labels are the paths it stores. */
  for (int32_t b : main.id_blocks()) {
    if (main.blocks()[b].code == codes::LI) {
      entry_for(main, b);
    }
  }
}

Libraries::~Libraries()
{
  for (int i = 0; i < int(entries_.size()); i++) {
    LibraryEntry *e = entries_[i];
    if (i == 0) {
      e->file->attach(nullptr, 0);
    } else {
      alloc::Delete(e->file);
    }
    alloc::Delete(e);
  }
}

int Libraries::entry_for(const BlendFile &f, int32_t li_block)
{
  const int from = f.libraries() == this ? f.library_entry() : 0;
  for (const Route &r : routes_) {
    if (r.from == from && r.li_block == li_block) {
      return r.entry;
    }
  }
  const std::string_view stored = f.library_path(f.blocks()[li_block]);
  util::string key;
  const bool ok = libpath::resolve(stored, sv(entries_[from]->key), key);
  if (!ok) {
    key = ustr(stored);
  }
  int found = -1;
  for (int i = 0; i < int(entries_.size()) && ok; i++) {
    if (libpath::same(sv(entries_[i]->key), sv(key))) {
      found = i;
      break;
    }
  }
  if (found < 0) {
    LibraryEntry *e = alloc::New<LibraryEntry>("bx::LibraryEntry");
    e->key = std::move(key);
    if (from == 0 || !is_relative(stored)) {
      e->label = ustr(stored);
    } else {
      e->label = libpath::relative_to(sv(e->key), sv(entries_[0]->key));
    }
    if (!ok) {
      e->state = LibraryState::Failed;
      e->message = "the path climbs above the root of the file that stores it";
    }
    entries_.append(e);
    found = int(entries_.size()) - 1;
  }
  routes_.append({from, li_block, found});
  return found;
}

const BlendFile *Libraries::open(int i)
{
  LibraryEntry &e = *entries_[i];
  if (e.state == LibraryState::Unopened) {
    if (!loader_) {
      e.state = LibraryState::NotOpened;
      return nullptr;
    }
    Result<BlendFile> r = loader_->load(sv(e.key));
    if (!r.is_ok()) {
      e.state = r.status().code() == ErrorCode::Io ? LibraryState::Missing
                                                   : LibraryState::Failed;
      e.message = r.status().message();
      return nullptr;
    }
    e.file = alloc::New<BlendFile>("bx::BlendFile", r.take());
    e.file->attach(this, i);
    e.state = LibraryState::Open;
    index_names(e);
  }
  return e.state == LibraryState::Open ? e.file : nullptr;
}

void Libraries::index_names(LibraryEntry &e)
{
  const BlendFile &f = *e.file;
  for (int32_t b : f.id_blocks()) {
    const BlockInfo &info = f.blocks()[b];
    if (info.code == codes::ID || !linkable(info.code)) {
      continue;
    }
    const std::string_view name = f.id_name(info);
    if (name.size() > 2) {
      e.names.append({name, b});
    }
  }
  /* Stable, so the first block of a name stays first, as in Blender's map. */
  auto *first = e.names.data();
  std::stable_sort(first, first + e.names.size(), [](const auto &x, const auto &y) {
    return x.first < y.first;
  });
}

void Libraries::retry_missing()
{
  for (LibraryEntry *e : entries_) {
    if (e->state == LibraryState::Missing) {
      e->state = LibraryState::Unopened;
      e->message = util::string();
    }
  }
}

Followed Libraries::follow(const BlendFile &f, int32_t block)
{
  Followed out;
  const int32_t li = f.blocks()[block].library;
  if (li < 0) {
    return out;
  }
  out.entry = entry_for(f, li);
  if (out.entry == 0 || (f.libraries() == this && out.entry == f.library_entry())) {
    out.result = Followed::Result::MainFile;
    return out;
  }
  const BlendFile *lib = open(out.entry);
  if (!lib) {
    out.result = Followed::Result::MissingLibrary;
    return out;
  }
  const std::string_view name = f.id_name(f.blocks()[block]);
  const LibraryEntry &e = *entries_[out.entry];
  auto find = [&](std::string_view want) -> int32_t {
    const auto *first = e.names.data();
    const auto *last = first + e.names.size();
    const auto *it = std::lower_bound(
        first, last, want, [](const auto &x, std::string_view k) { return x.first < k; });
    return it != last && it->first == want ? it->second : -1;
  };
  int32_t hit = find(name);
  if (hit < 0 && name.size() > 2 && name[0] == 'G' && name[1] == 'P') {
    /* Grease Pencil linked from a library older than 4.3, stored as `GD`. */
    util::string legacy("GD");
    for (char c : name.substr(2)) {
      legacy += c;
    }
    hit = find(sv(legacy));
  }
  if (hit < 0) {
    out.result = Followed::Result::MissingId;
    return out;
  }
  out.result = Followed::Result::Found;
  out.file = lib;
  out.block = hit;
  return out;
}

std::string_view library_label(const BlendFile &f, int32_t li_block)
{
  if (Libraries *libs = f.libraries()) {
    return libs->label(libs->entry_for(f, li_block));
  }
  return f.library_path(f.blocks()[li_block]);
}

std::string_view file_label(const BlendFile &f)
{
  const Libraries *libs = f.libraries();
  return libs && f.library_entry() > 0 ? libs->label(f.library_entry())
                                       : std::string_view();
}

std::string_view id_library(const BlendFile &f, int32_t block)
{
  const int32_t li = f.blocks()[block].library;
  return li >= 0 ? library_label(f, li) : file_label(f);
}

} // namespace bx
