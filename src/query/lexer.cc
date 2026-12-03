#include "query/lexer.h"

#include <cstdlib>
#include <cstring>

namespace bx::query {

const char *tok_name(Tok t)
{
  switch (t) {
  case Tok::End:
    return "end of query";
  case Tok::Ident:
    return "a name";
  case Tok::Var:
    return "a $variable";
  case Tok::Int:
    return "an integer";
  case Tok::Float:
    return "a number";
  case Tok::String:
    return "a string";
  case Tok::Dot:
    return "'.'";
  case Tok::LBracket:
    return "'['";
  case Tok::RBracket:
    return "']'";
  case Tok::LParen:
    return "'('";
  case Tok::RParen:
    return "')'";
  case Tok::Colon:
    return "':'";
  case Tok::Comma:
    return "','";
  case Tok::Pipe:
    return "'|'";
  case Tok::Star:
    return "'*'";
  case Tok::Op:
    return "a comparison";
  }
  return "?";
}

namespace {

bool is_ident_start(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool is_digit(char c)
{
  return c >= '0' && c <= '9';
}
bool is_ident(char c)
{
  return is_ident_start(c) || is_digit(c);
}

StrRef pool_add(Query &q, std::string_view s)
{
  StrRef r;
  r.off = uint32_t(q.chars.size());
  r.len = uint32_t(s.size());
  for (char c : s) {
    q.chars.append(c);
  }
  return r;
}

} // namespace

Status tokenize(std::string_view text, Query &q, util::Vector<Token, 32> &out)
{
  size_t i = 0;
  const size_t n = text.size();
  auto err = [&](size_t at, const char *what) {
    return Status::error(ErrorCode::Query, "column %d: %s", int(at) + 1, what);
  };

  while (true) {
    while (i < n &&
           (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r'))
    {
      i++;
    }
    Token t;
    t.col = int(i) + 1;
    if (i >= n) {
      t.kind = Tok::End;
      out.append(t);
      return Status::ok();
    }
    const char c = text[i];
    const size_t start = i;

    if (is_ident_start(c)) {
      while (i < n && is_ident(text[i])) {
        i++;
      }
      t.kind = Tok::Ident;
      t.text = text.substr(start, i - start);
      t.s = pool_add(q, t.text);
    } else if (c == '$') {
      i++;
      while (i < n && is_ident(text[i])) {
        i++;
      }
      if (i == start + 1) {
        return err(start, "expected a name after '$'");
      }
      t.kind = Tok::Var;
      t.text = text.substr(start + 1, i - start - 1);
    } else if (is_digit(c) || (c == '-' && i + 1 < n && is_digit(text[i + 1]))) {
      if (c == '-') {
        i++;
      }
      if (text[i] == '0' && i + 1 < n && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        i += 2;
        const size_t digits = i;
        uint64_t v = 0;
        while (i < n &&
               ((text[i] >= '0' && text[i] <= '9') ||
                (text[i] >= 'a' && text[i] <= 'f') || (text[i] >= 'A' && text[i] <= 'F')))
        {
          const char h = text[i];
          v = v * 16 + uint64_t(h <= '9' ? h - '0' : (h | 0x20) - 'a' + 10);
          i++;
        }
        if (i == digits) {
          return err(start, "expected hex digits after '0x'");
        }
        t.kind = Tok::Int;
        t.i = c == '-' ? -int64_t(v) : int64_t(v);
      } else {
        bool is_float = false;
        while (i < n && is_digit(text[i])) {
          i++;
        }
        if (i + 1 < n && text[i] == '.' && is_digit(text[i + 1])) {
          is_float = true;
          i++;
          while (i < n && is_digit(text[i])) {
            i++;
          }
        }
        if (i < n && (text[i] == 'e' || text[i] == 'E')) {
          size_t j = i + 1;
          if (j < n && (text[j] == '+' || text[j] == '-')) {
            j++;
          }
          if (j < n && is_digit(text[j])) {
            is_float = true;
            i = j;
            while (i < n && is_digit(text[i])) {
              i++;
            }
          }
        }
        char buf[64];
        const size_t len = i - start < sizeof(buf) - 1 ? i - start : sizeof(buf) - 1;
        memcpy(buf, text.data() + start, len);
        buf[len] = 0;
        if (is_float) {
          t.kind = Tok::Float;
          t.f = strtod(buf, nullptr);
        } else {
          t.kind = Tok::Int;
          t.i = strtoll(buf, nullptr, 10);
        }
      }
      if (i < n && is_ident_start(text[i])) {
        return err(i, "unexpected letter after a number");
      }
      t.text = text.substr(start, i - start);
    } else if (c == '"' || c == '\'') {
      i++;
      t.kind = Tok::String;
      t.s.off = uint32_t(q.chars.size());
      bool closed = false;
      while (i < n) {
        char d = text[i++];
        if (d == c) {
          closed = true;
          break;
        }
        /* Only quotes and backslashes are escaped; anything else stays literal, so
         * Windows paths such as `..\rig.blend` survive. */
        if (d == '\\' && i < n && (text[i] == '"' || text[i] == '\'' || text[i] == '\\'))
        {
          d = text[i++];
        }
        q.chars.append(d);
      }
      if (!closed) {
        return err(start, "unterminated string");
      }
      t.s.len = uint32_t(q.chars.size()) - t.s.off;
      t.text = text.substr(start, i - start);
    } else {
      i++;
      t.text = text.substr(start, 1);
      switch (c) {
      case '.':
        t.kind = Tok::Dot;
        break;
      case '[':
        t.kind = Tok::LBracket;
        break;
      case ']':
        t.kind = Tok::RBracket;
        break;
      case '(':
        t.kind = Tok::LParen;
        break;
      case ')':
        t.kind = Tok::RParen;
        break;
      case ':':
        t.kind = Tok::Colon;
        break;
      case ',':
        t.kind = Tok::Comma;
        break;
      case '|':
        t.kind = Tok::Pipe;
        break;
      case '*':
        t.kind = Tok::Star;
        break;
      case '~':
        t.kind = Tok::Op;
        t.op = CmpOp::Contains;
        break;
      case '=':
      case '!':
      case '<':
      case '>': {
        const bool eq = i < n && text[i] == '=';
        if (c == '=' || c == '!') {
          if (!eq) {
            return err(start, c == '=' ? "use '==' to compare" : "expected '!='");
          }
          t.op = c == '=' ? CmpOp::Eq : CmpOp::Ne;
        } else {
          t.op = c == '<' ? (eq ? CmpOp::Le : CmpOp::Lt) : (eq ? CmpOp::Ge : CmpOp::Gt);
        }
        if (eq) {
          i++;
        }
        t.kind = Tok::Op;
        t.text = text.substr(start, i - start);
        break;
      }
      default:
        return err(start, "unexpected character");
      }
    }
    out.append(t);
  }
}

} // namespace bx::query
