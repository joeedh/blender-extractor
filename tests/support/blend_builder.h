#pragma once

/* Builds synthetic .blend files in memory, for tests: any byte order, pointer size and
 * header variant, a hand-written SDNA, and arbitrary blocks. The SDNA encoder here is
 * deliberately independent of src/format so the two can check each other. */

#include "base/byte_buffer.h"
#include "fileio/endian_reader.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>

namespace bx::test {

namespace util = litestl::util;

/* Appends primitive values in a chosen byte order. */
class BytesOut {
public:
  explicit BytesOut(Endian endian) : swap_(endian != host_endian())
  {
  }

  template <typename T> BytesOut &put(T v)
  {
    if (swap_) {
      v = byteswap_value(v);
    }
    uint8_t b[sizeof(T)];
    memcpy(b, &v, sizeof(T));
    for (uint8_t c : b) {
      data.append(c);
    }
    return *this;
  }
  BytesOut &raw(const void *p, size_t n)
  {
    for (size_t i = 0; i < n; i++) {
      data.append(static_cast<const uint8_t *>(p)[i]);
    }
    return *this;
  }
  /* A string in a fixed-size char array, zero padded. */
  BytesOut &fixed_str(std::string_view s, size_t size)
  {
    for (size_t i = 0; i < size; i++) {
      data.append(i < s.size() ? uint8_t(s[i]) : uint8_t(0));
    }
    return *this;
  }
  BytesOut &cstr(std::string_view s)
  {
    raw(s.data(), s.size());
    data.append(0);
    return *this;
  }
  BytesOut &zeros(size_t n)
  {
    for (size_t i = 0; i < n; i++) {
      data.append(0);
    }
    return *this;
  }
  BytesOut &align4()
  {
    while (data.size() % 4) {
      data.append(0);
    }
    return *this;
  }

  util::Vector<uint8_t, 64> data;

private:
  bool swap_;
};

enum class HeaderStyle { Legacy, New17 };

class BlendBuilder {
public:
  BlendBuilder(Endian endian, int pointer_size, HeaderStyle style = HeaderStyle::Legacy)
      : endian_(endian), ptr_(pointer_size), style_(style)
  {
    for (auto [name, size] : {std::pair{"char", 1},
                              {"uchar", 1},
                              {"short", 2},
                              {"int", 4},
                              {"float", 4},
                              {"double", 8},
                              {"int64_t", 8},
                              {"uint64_t", 8},
                              {"void", 0}})
    {
      add_type(name, size);
    }
  }

  Endian endian() const
  {
    return endian_;
  }
  int pointer_size() const
  {
    return ptr_;
  }
  /** The three-digit version in a legacy header ("280"); the default is "405". */
  void set_version(const char *v)
  {
    memcpy(version_, v, 3);
  }
  BytesOut out() const
  {
    return BytesOut(endian_);
  }

  /* Declares a struct. Members are (type, declarator) pairs; types must exist already. */
  int add_struct(const char *name,
                 std::initializer_list<std::pair<const char *, const char *>> members)
  {
    StructSpec s;
    int64_t size = 0;
    for (auto [type, decl] : members) {
      const int t = find_type(type);
      s.members.append({t, add_name(decl)});
      size += member_size(t, decl);
    }
    s.type = add_type(name, int(size));
    structs_.append(s);
    return int(structs_.size()) - 1;
  }

  int struct_index(const char *name) const
  {
    for (int i = 0; i < int(structs_.size()); i++) {
      if (types_[structs_[i].type].name == util::string(name)) {
        return i;
      }
    }
    return -1;
  }

  int64_t struct_size(const char *name) const
  {
    return types_[structs_[struct_index(name)].type].size;
  }

  void block(
      const char code[4], int sdna, int64_t count, uint64_t old, const BytesOut &payload)
  {
    Block b;
    memcpy(b.code, code, 4);
    b.sdna = sdna;
    b.count = count;
    b.old = old;
    for (uint8_t c : payload.data) {
      b.payload.append(c);
    }
    blocks_.append(std::move(b));
  }

  /* Header, the added blocks, DNA1, ENDB. */
  ByteBuffer build() const
  {
    BytesOut o(endian_);
    if (style_ == HeaderStyle::Legacy) {
      o.raw("BLENDER", 7);
      o.put<uint8_t>(ptr_ == 4 ? '_' : '-');
      o.put<uint8_t>(endian_ == Endian::Little ? 'v' : 'V');
      o.raw(version_, 3);
    } else {
      o.raw("BLENDER17-01v0500", 17);
    }
    for (const Block &b : blocks_) {
      write_bhead(o, b.code, b.sdna, b.count, b.old, int64_t(b.payload.size()));
      for (uint8_t c : b.payload) {
        o.data.append(c);
      }
    }
    const BytesOut dna = encode_sdna();
    write_bhead(o, "DNA1", 0, 1, 0, int64_t(dna.data.size()));
    for (uint8_t c : dna.data) {
      o.data.append(c);
    }
    write_bhead(o, "ENDB", 0, 0, 0, 0);

    ByteBuffer buf(size_t(o.data.size()));
    memcpy(buf.data(), o.data.data(), buf.size());
    return buf;
  }

private:
  char version_[4] = "405";
  struct TypeSpec {
    util::string name;
    int size;
  };
  struct MemberSpec {
    int type;
    int name;
  };
  struct StructSpec {
    int type = -1;
    util::Vector<MemberSpec, 8> members;
  };
  struct Block {
    char code[4];
    int sdna;
    int64_t count;
    uint64_t old;
    util::Vector<uint8_t, 16> payload;
  };

  int add_type(const char *name, int size)
  {
    types_.append({util::string(name), size});
    return int(types_.size()) - 1;
  }
  int find_type(const char *name) const
  {
    for (int i = 0; i < int(types_.size()); i++) {
      if (types_[i].name == util::string(name)) {
        return i;
      }
    }
    return -1;
  }
  int add_name(const char *decl)
  {
    for (int i = 0; i < int(names_.size()); i++) {
      if (names_[i] == util::string(decl)) {
        return i;
      }
    }
    names_.append(util::string(decl));
    return int(names_.size()) - 1;
  }

  /* Pointer if the declarator has '*' (or "(*"), times the product of [N] dims, which
   * for "(*x)[N]" belong to the pointee. */
  int64_t member_size(int type, std::string_view decl) const
  {
    const bool paren = !decl.empty() && decl[0] == '(';
    const bool pointer = paren || decl.find('*') != std::string_view::npos;
    int64_t n = 1;
    if (!paren) {
      size_t i = 0;
      while ((i = decl.find('[', i)) != std::string_view::npos) {
        n *= strtol(decl.data() + i + 1, nullptr, 10); /* decl is NUL-terminated */
        i++;
      }
    }
    return (pointer ? ptr_ : types_[type].size) * n;
  }

  void write_bhead(BytesOut &o,
                   const char code[4],
                   int sdna,
                   int64_t count,
                   uint64_t old,
                   int64_t len) const
  {
    o.raw(code, 4);
    if (style_ == HeaderStyle::New17) {
      o.put<int32_t>(sdna).put<uint64_t>(old).put<int64_t>(len).put<int64_t>(count);
    } else if (ptr_ == 4) {
      o.put<int32_t>(int32_t(len)).put<uint32_t>(uint32_t(old));
      o.put<int32_t>(sdna).put<int32_t>(int32_t(count));
    } else {
      o.put<int32_t>(int32_t(len)).put<uint64_t>(old);
      o.put<int32_t>(sdna).put<int32_t>(int32_t(count));
    }
  }

  BytesOut encode_sdna() const
  {
    BytesOut o(endian_);
    o.raw("SDNA", 4).raw("NAME", 4).put<int32_t>(int32_t(names_.size()));
    for (const util::string &n : names_) {
      o.cstr(std::string_view(n.c_str(), size_t(n.size())));
    }
    o.align4().raw("TYPE", 4).put<int32_t>(int32_t(types_.size()));
    for (const TypeSpec &t : types_) {
      o.cstr(std::string_view(t.name.c_str(), size_t(t.name.size())));
    }
    o.align4().raw("TLEN", 4);
    for (const TypeSpec &t : types_) {
      o.put<int16_t>(int16_t(t.size));
    }
    o.align4().raw("STRC", 4).put<int32_t>(int32_t(structs_.size()));
    for (const StructSpec &s : structs_) {
      o.put<int16_t>(int16_t(s.type)).put<int16_t>(int16_t(s.members.size()));
      for (const MemberSpec &m : s.members) {
        o.put<int16_t>(int16_t(m.type)).put<int16_t>(int16_t(m.name));
      }
    }
    return o;
  }

  Endian endian_;
  int ptr_;
  HeaderStyle style_;
  util::Vector<TypeSpec, 16> types_;
  util::Vector<util::string, 16> names_;
  util::Vector<StructSpec, 8> structs_;
  util::Vector<Block, 8> blocks_;
};

} // namespace bx::test
