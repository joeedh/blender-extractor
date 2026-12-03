#include "blend/lib_path.h"

#include "litestl/util/vector.h"

namespace bx::libpath {

namespace {

char lower(char c)
{
  return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

bool has_drive(std::string_view p)
{
  return p.size() >= 2 && p[1] == ':' && ((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z');
}

/* Length of the root of a path whose separators are already `/`. */
size_t root_length(std::string_view p)
{
  if (has_drive(p)) {
    return p.size() > 2 && p[2] == '/' ? 3 : 2;
  }
  if (p.size() >= 2 && p[0] == '/' && p[1] == '/') {
    return 2;
  }
  return !p.empty() && p[0] == '/' ? 1 : 0;
}

void append(util::string &out, std::string_view s)
{
  for (char c : s) {
    out += c;
  }
}

util::string slashes(std::string_view path)
{
  util::string s;
  for (char c : path) {
    s += c == '\\' ? '/' : c;
  }
  return s;
}

/* Splits the part after the root into segments. */
void segments(std::string_view rest, util::Vector<std::string_view, 16> &out)
{
  size_t start = 0;
  for (size_t i = 0; i <= rest.size(); i++) {
    if (i == rest.size() || rest[i] == '/') {
      if (i > start) {
        out.append(rest.substr(start, i - start));
      }
      start = i + 1;
    }
  }
}

} // namespace

bool normalize(std::string_view path, util::string &out)
{
  const util::string s = slashes(path);
  const std::string_view p(s.c_str(), s.size());
  const size_t root = root_length(p);
  util::Vector<std::string_view, 16> parts, kept;
  segments(p.substr(root), parts);
  for (std::string_view seg : parts) {
    if (seg == ".") {
      continue;
    }
    if (seg == "..") {
      if (kept.size() == 0) {
        return false;
      }
      kept.pop_back();
      continue;
    }
    kept.append(seg);
  }
  out = util::string();
  append(out, p.substr(0, root));
  for (size_t i = 0; i < kept.size(); i++) {
    if (i > 0) {
      out += '/';
    }
    append(out, kept[i]);
  }
  return true;
}

bool resolve(std::string_view stored, std::string_view base_file, util::string &out)
{
  if (stored.size() < 2 || stored[0] != '/' || stored[1] != '/') {
    return normalize(stored, out);
  }
  util::string joined;
  const size_t cut = base_file.find_last_of("/\\");
  if (cut != std::string_view::npos) {
    append(joined, base_file.substr(0, cut + 1));
  }
  append(joined, stored.substr(2));
  return normalize(std::string_view(joined.c_str(), joined.size()), out);
}

bool same(std::string_view a, std::string_view b)
{
  if (a.size() != b.size()) {
    return false;
  }
  if (!has_drive(a)) {
    return a == b;
  }
  for (size_t i = 0; i < a.size(); i++) {
    if (lower(a[i]) != lower(b[i])) {
      return false;
    }
  }
  return true;
}

util::string relative_to(std::string_view target, std::string_view main_file)
{
  const size_t troot = root_length(target);
  const size_t mroot = root_length(main_file);
  if (troot != mroot || !same(target.substr(0, troot), main_file.substr(0, mroot))) {
    util::string out;
    append(out, target);
    return out;
  }
  util::Vector<std::string_view, 16> t, m;
  segments(target.substr(troot), t);
  segments(main_file.substr(mroot), m);
  if (m.size() > 0) {
    m.pop_back(); /* the main file's own name */
  }
  /* Common folders, compared as `same` would compare whole paths. */
  const bool fold = has_drive(target);
  size_t common = 0;
  while (common < m.size() && common + 1 < t.size()) {
    const std::string_view x = t[common], y = m[common];
    bool eq = x.size() == y.size();
    for (size_t i = 0; eq && i < x.size(); i++) {
      eq = fold ? lower(x[i]) == lower(y[i]) : x[i] == y[i];
    }
    if (!eq) {
      break;
    }
    common++;
  }
  util::string out("//");
  for (size_t i = common; i < m.size(); i++) {
    out += "../";
  }
  for (size_t i = common; i < t.size(); i++) {
    if (i > common) {
      out += '/';
    }
    append(out, t[i]);
  }
  return out;
}

} // namespace bx::libpath
