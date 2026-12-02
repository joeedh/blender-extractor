#include "query/id_types.h"

namespace bx::query {

namespace {

struct Entry {
  const char *word;
  char a, b;
};

/* The first word for a code is the preferred one. */
const Entry k_words[] = {
    {"scene", 'S', 'C'},      {"library", 'L', 'I'},    {"object", 'O', 'B'},
    {"mesh", 'M', 'E'},       {"curve", 'C', 'U'},      {"metaball", 'M', 'B'},
    {"material", 'M', 'A'},   {"texture", 'T', 'E'},    {"image", 'I', 'M'},
    {"lattice", 'L', 'T'},    {"light", 'L', 'A'},      {"lamp", 'L', 'A'},
    {"camera", 'C', 'A'},     {"shapekey", 'K', 'E'},   {"key", 'K', 'E'},
    {"world", 'W', 'O'},      {"screen", 'S', 'R'},     {"font", 'V', 'F'},
    {"text", 'T', 'X'},       {"speaker", 'S', 'K'},    {"sound", 'S', 'O'},
    {"collection", 'G', 'R'}, {"group", 'G', 'R'},      {"armature", 'A', 'R'},
    {"action", 'A', 'C'},     {"nodetree", 'N', 'T'},   {"brush", 'B', 'R'},
    {"particle", 'P', 'A'},   {"gpencil", 'G', 'D'},    {"windowmanager", 'W', 'M'},
    {"movieclip", 'M', 'C'},  {"mask", 'M', 'S'},       {"linestyle", 'L', 'S'},
    {"palette", 'P', 'L'},    {"paintcurve", 'P', 'C'}, {"cachefile", 'C', 'F'},
    {"workspace", 'W', 'S'},  {"lightprobe", 'L', 'P'}, {"curves", 'C', 'V'},
    {"pointcloud", 'P', 'T'}, {"volume", 'V', 'O'},     {"greasepencil", 'G', 'P'},
};

} // namespace

bool lookup_id_type(std::string_view word, BlockCode &out)
{
  for (const Entry &e : k_words) {
    if (word == e.word) {
      out = BlockCode::id(e.a, e.b);
      return true;
    }
  }
  if (word.size() == 2) {
    for (const Entry &e : k_words) {
      if (word[0] == e.a && word[1] == e.b) {
        out = BlockCode::id(e.a, e.b);
        return true;
      }
    }
    if (word == "SN") { /* the legacy block code of screens */
      out = BlockCode::id('S', 'R');
      return true;
    }
  }
  /* DNA struct names: `Mesh`, `Object`, `bArmature`, and the old `Lamp`. */
  for (const Entry &e : k_words) {
    const BlockCode code = BlockCode::id(e.a, e.b);
    if (word == id_code_struct_name(code)) {
      out = code;
      return true;
    }
  }
  if (word == "Lamp") {
    out = BlockCode::id('L', 'A');
    return true;
  }
  return false;
}

const char *id_type_word(BlockCode code)
{
  for (const Entry &e : k_words) {
    if (code.c[0] == e.a && code.c[1] == e.b && code.c[2] == 0) {
      return e.word;
    }
  }
  return "";
}

} // namespace bx::query
