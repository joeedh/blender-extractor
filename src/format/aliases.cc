#include "format/aliases.h"

namespace bx {

namespace {

struct StructAlias {
  const char *stored;
  const char *current;
};
struct MemberAlias {
  const char *struct_current;
  const char *stored;
  const char *current;
};

#define BX_STRUCT_ALIAS_TABLE_BEGIN const StructAlias k_struct_aliases[] = {
#define BX_STRUCT_ALIAS_TABLE_END                                                        \
  }                                                                                      \
  ;
#define BX_MEMBER_ALIAS_TABLE_BEGIN const MemberAlias k_member_aliases[] = {
#define BX_MEMBER_ALIAS_TABLE_END                                                        \
  }                                                                                      \
  ;
#include "format/dna_aliases.inc"

} // namespace

std::string_view current_struct_name(std::string_view stored)
{
  for (const StructAlias &a : k_struct_aliases) {
    if (stored == a.stored) {
      return a.current;
    }
  }
  return stored;
}

std::string_view current_member_name(std::string_view struct_stored,
                                     std::string_view member)
{
  const std::string_view struct_current = current_struct_name(struct_stored);
  for (const MemberAlias &a : k_member_aliases) {
    if (struct_current == a.struct_current && member == a.stored) {
      return a.current;
    }
  }
  return member;
}

int find_struct_any(const Sdna &sdna, std::string_view name)
{
  const int direct = sdna.find_struct(name);
  if (direct != -1) {
    return direct;
  }
  for (const StructAlias &a : k_struct_aliases) {
    if (name == a.current) {
      const int s = sdna.find_struct(a.stored);
      if (s != -1) {
        return s;
      }
    }
  }
  return -1;
}

const Member *find_member_any(const Sdna &sdna, int struct_index, std::string_view id)
{
  if (const Member *m = sdna.find_member(struct_index, id)) {
    return m;
  }
  const std::string_view struct_current =
      current_struct_name(sdna.struct_at(struct_index).name);
  for (const MemberAlias &a : k_member_aliases) {
    if (struct_current == a.struct_current && id == a.current) {
      if (const Member *m = sdna.find_member(struct_index, a.stored)) {
        return m;
      }
    }
  }
  return nullptr;
}

} // namespace bx
