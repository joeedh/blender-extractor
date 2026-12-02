#include "blend/blend_file.h"

#include <algorithm>

namespace bx {

#ifndef WASM
Result<BlendFile> BlendFile::open(const char *path)
{
  Result<BlendBytes> bytes = load_blend_file(path);
  if (!bytes.is_ok()) {
    return bytes.status();
  }
  return from_bytes(bytes.take());
}
#endif

Result<BlendFile> BlendFile::from_bytes(BlendBytes &&bytes)
{
  BlendFile f;
  f.bytes_ = std::move(bytes);
  if (Status st = f.index(); !st.is_ok()) {
    return st;
  }
  return f;
}

Status BlendFile::index()
{
  const std::span<const uint8_t> all = bytes_.bytes.span();
  Result<FileHeader> header = parse_header(all);
  if (!header.is_ok()) {
    return header.status();
  }
  header_ = header.value();
  reader_ = EndianReader(all, header_.endian);

  Result<BlockList> blocks = scan_blocks(header_, reader_);
  if (!blocks.is_ok()) {
    return blocks.status();
  }
  blocks_ = blocks.take();

  /* DNA1 is written near the end of the file, so it is found only after the scan. */
  int dna_block = -1;
  int glob_block = -1;
  for (int i = 0; i < int(blocks_.size()); i++) {
    if (blocks_[i].code == codes::DNA1) {
      dna_block = i;
    } else if (blocks_[i].code == codes::GLOB && glob_block == -1) {
      glob_block = i;
    }
  }
  if (dna_block == -1) {
    return Status::error(ErrorCode::Format, "no DNA1 block: the file has no schema");
  }
  const BlockInfo &dna = blocks_[dna_block];
  Result<Sdna> sdna = Sdna::parse(reader_.slice(size_t(dna.offset), size_t(dna.length)),
                                  header_.endian,
                                  header_.pointer_size);
  if (!sdna.is_ok()) {
    Status st = sdna.status();
    return Status::error_at(st.code(),
                            dna.offset + (st.offset() < 0 ? 0 : st.offset()),
                            "%s",
                            st.message().c_str());
  }
  sdna_ = sdna.take();

  for (int i = 0; i < int(blocks_.size()); i++) {
    const BlockInfo &b = blocks_[i];
    if (b.sdna_index < 0 || b.sdna_index >= sdna_.struct_count()) {
      /* DNA1/ENDB/REND/TEST carry no meaningful index; only typed blocks count. */
      if (b.code == codes::DATA || b.code.is_id() || b.code == codes::GLOB) {
        bad_sdna_indices_++;
      }
    }
    if (b.code.is_id()) {
      id_blocks_.append(i);
    }
  }

  /* The address index. */
  for (int32_t i = 0; i < int32_t(blocks_.size()); i++) {
    const BlockInfo &b = blocks_[i];
    if (b.code == codes::DATA && b.owner != -1) {
      addr_index_.append({b.owner, i, b.old});
    } else if (b.code.is_id()) {
      addr_index_.append({-1, i, b.old});
    }
  }
  AddrEntry *addr_first = addr_index_.data();
  std::sort(addr_first,
            addr_first + addr_index_.size(),
            [](const AddrEntry &x, const AddrEntry &y) {
              if (x.owner != y.owner) {
                return x.owner < y.owner;
              }
              if (x.old != y.old) {
                return x.old < y.old;
              }
              return x.block < y.block;
            });

  id_struct_ = sdna_.find_struct("ID");
  id_structs_.resize(size_t(sdna_.struct_count()));
  for (int s = 0; s < sdna_.struct_count(); s++) {
    std::span<const Member> members = sdna_.members(s);
    id_structs_[s] =
        id_struct_ != -1 &&
        (s == id_struct_ || (!members.empty() && members[0].struct_index == id_struct_));
  }
  if (id_struct_ != -1) {
    if (const Member *m = sdna_.find_member(id_struct_, "name")) {
      id_name_member_ = *m;
    }
  }
  /* `Library.name` is the file path; files keep that old name even after the rename to
   * `filepath`, but accept either. */
  const int lib_struct = sdna_.find_struct("Library");
  if (lib_struct != -1) {
    const Member *m = sdna_.find_member(lib_struct, "name");
    if (!m) {
      m = sdna_.find_member(lib_struct, "filepath");
    }
    if (m) {
      library_name_member_ = *m;
    }
  }

  if (glob_block != -1) {
    const BlockInfo &g = blocks_[glob_block];
    const int fg = sdna_.find_struct("FileGlobal");
    if (fg != -1 && g.length >= sdna_.struct_at(fg).size) {
      auto read_short = [&](const char *id) -> int {
        const Member *m = sdna_.find_member(fg, id);
        if (!m || m->kind != MemberKind::Primitive || m->elem_size != 2) {
          return -1;
        }
        return reader_.i16(size_t(g.offset + m->offset));
      };
      global_.subversion = read_short("subversion");
      global_.min_version = read_short("minversion");
      global_.min_subversion = read_short("minsubversion");
      if (const Member *m = sdna_.find_member(fg, "build_hash")) {
        global_.build_hash = read_char_array(g.offset, *m);
      }
    }
  }
  return Status::ok();
}

int32_t BlendFile::owner_of(int32_t block_index) const
{
  if (block_index < 0 || block_index >= int32_t(blocks_.size())) {
    return -1;
  }
  const BlockInfo &b = blocks_[block_index];
  if (b.code == codes::DATA) {
    return b.owner;
  }
  return b.code.is_id() ? block_index : -1;
}

int32_t BlendFile::find_addr(int32_t owner, uint64_t old) const
{
  const AddrEntry *first = addr_index_.data();
  const AddrEntry *last = first + addr_index_.size();
  const AddrEntry *it = std::lower_bound(first,
                                         last,
                                         AddrEntry{owner, -1, old},
                                         [](const AddrEntry &x, const AddrEntry &key) {
                                           return x.owner != key.owner
                                                      ? x.owner < key.owner
                                                      : x.old < key.old;
                                         });
  return it != last && it->owner == owner && it->old == old ? it->block : -1;
}

Resolved BlendFile::resolve(uint64_t old, int32_t owner, bool prefer_id) const
{
  Resolved r;
  if (old == 0) {
    return r;
  }
  const bool scoped = owner >= 0 && owner < int32_t(blocks_.size());
  int32_t target = -1;
  if (prefer_id || !scoped) {
    target = find_addr(-1, old);
    if (target == -1 && scoped) {
      target = find_addr(owner, old);
    }
  } else {
    target = find_addr(owner, old);
    if (target == -1) {
      target = find_addr(-1, old);
    }
  }
  r.state = target == -1 ? Resolved::State::Dangling : Resolved::State::Found;
  r.block = target;
  return r;
}

std::string_view BlendFile::read_char_array(int64_t base, const Member &m) const
{
  if (m.kind != MemberKind::Primitive || m.elem_size != 1) {
    return {};
  }
  std::span<const uint8_t> raw = reader_.slice(size_t(base + m.offset), size_t(m.size));
  size_t n = 0;
  while (n < raw.size() && raw[n] != 0) {
    n++;
  }
  return std::string_view(reinterpret_cast<const char *>(raw.data()), n);
}

std::string_view BlendFile::block_struct_name(const BlockInfo &block) const
{
  if (block.sdna_index < 0 || block.sdna_index >= sdna_.struct_count()) {
    return {};
  }
  return sdna_.struct_at(block.sdna_index).name;
}

std::string_view BlendFile::id_name(const BlockInfo &block) const
{
  if (!block.code.is_id() || !id_name_member_ || block.sdna_index < 0 ||
      block.sdna_index >= sdna_.struct_count())
  {
    return {};
  }
  /* Every ID struct starts with an `ID id` member; placeholders are a bare ID. */
  int64_t id_offset = 0;
  if (block.sdna_index != id_struct_) {
    std::span<const Member> members = sdna_.members(block.sdna_index);
    if (members.empty() || members[0].struct_index != id_struct_) {
      return {};
    }
    id_offset = members[0].offset;
  }
  if (block.length < id_offset + id_name_member_->offset + id_name_member_->size) {
    return {};
  }
  return read_char_array(block.offset + id_offset, *id_name_member_);
}

BlockCode BlendFile::id_code(const BlockInfo &block) const
{
  const std::string_view name = id_name(block);
  if (name.size() < 2) {
    return block.code;
  }
  return BlockCode::id(name[0], name[1]);
}

std::string_view BlendFile::library_path(const BlockInfo &block) const
{
  if (block.code != codes::LI || !library_name_member_) {
    return {};
  }
  if (block.length < library_name_member_->offset + library_name_member_->size) {
    return {};
  }
  return read_char_array(block.offset, *library_name_member_);
}

} // namespace bx
