#include "query/parser.h"

#include "query/id_types.h"
#include "query/lexer.h"

namespace bx::query {

namespace {

class Parser {
public:
  Parser(Query &q, const util::Vector<Token, 32> &toks) : q_(q), toks_(toks)
  {
  }

  Status parse_query()
  {
    if (Status st = parse_source(); !st.is_ok()) {
      return st;
    }
    while (peek().kind == Tok::Dot || peek().kind == Tok::LBracket) {
      if (Status st = parse_step(); !st.is_ok()) {
        return st;
      }
    }
    while (peek().kind == Tok::Pipe) {
      next();
      if (Status st = parse_func(); !st.is_ok()) {
        return st;
      }
    }
    if (peek().kind != Tok::End) {
      return unexpected("'.member', '[selector]', '| function' or the end of the query");
    }
    return Status::ok();
  }

private:
  const Token &peek(int ahead = 0) const
  {
    const int i = pos_ + ahead;
    return toks_[i < int(toks_.size()) ? i : int(toks_.size()) - 1];
  }
  const Token &next()
  {
    const Token &t = peek();
    if (pos_ < int(toks_.size()) - 1) {
      pos_++;
    }
    return t;
  }
  Status unexpected(const char *expected) const
  {
    const Token &t = peek();
    if (t.kind == Tok::End) {
      return Status::error(ErrorCode::Query,
                           "column %d: expected %s, found the end of the query",
                           t.col,
                           expected);
    }
    return Status::error(ErrorCode::Query,
                         "column %d: expected %s, found '%.*s'",
                         t.col,
                         expected,
                         int(t.text.size()),
                         t.text.data());
  }
  Status expect(Tok kind, const char *expected)
  {
    if (peek().kind != kind) {
      return unexpected(expected);
    }
    next();
    return Status::ok();
  }
  bool is_word(const Token &t, std::string_view w) const
  {
    return t.kind == Tok::Ident && t.text == w;
  }

  Status parse_source()
  {
    const Token &t = next();
    Source &src = q_.source;
    src.col = t.col;
    if (t.kind == Tok::Var) {
      if (t.text == "file") {
        src.kind = Source::Kind::File;
      } else if (t.text == "blocks") {
        src.kind = Source::Kind::Blocks;
      } else if (t.text == "dna") {
        src.kind = Source::Kind::Dna;
        if (peek().kind == Tok::Dot && peek(1).kind == Tok::Ident) {
          next();
          src.dna_struct = next().s;
          src.has_dna_struct = true;
        }
      } else if (t.text == "libraries") {
        src.kind = Source::Kind::Libraries;
      } else if (t.text == "linked") {
        src.kind = Source::Kind::Linked;
      } else {
        return Status::error(
            ErrorCode::Query,
            "column %d: unknown source '$%.*s'; expected $file, $blocks, $dna, "
            "$libraries or $linked",
            t.col,
            int(t.text.size()),
            t.text.data());
      }
    } else if (t.kind == Tok::Ident) {
      src.kind = Source::Kind::Ids;
      src.type_name = t.s;
      if (!lookup_id_type(t.text, src.code)) {
        return Status::error(
            ErrorCode::Query,
            "column %d: unknown ID type '%.*s'; use a name such as mesh, "
            "object, material, scene, or a 2-letter code such as ME",
            t.col,
            int(t.text.size()),
            t.text.data());
      }
    } else {
      pos_--;
      return unexpected("an ID type (mesh, object, ...) or $file, $blocks, $dna");
    }
    if (peek().kind == Tok::LBracket && !src.has_dna_struct) {
      next();
      src.has_sel = true;
      return parse_selector(src.sel);
    }
    return Status::ok();
  }

  Status parse_step()
  {
    Step s;
    const Token &t = next();
    s.col = t.col;
    if (t.kind == Tok::Dot) {
      if (peek().kind != Tok::Ident) {
        return unexpected("a member name after '.'");
      }
      s.kind = Step::Kind::Member;
      s.name = next().s;
    } else {
      s.kind = Step::Kind::Select;
      if (Status st = parse_selector(s.sel); !st.is_ok()) {
        return st;
      }
    }
    q_.steps.append(s);
    return Status::ok();
  }

  /* After '['; consumes the closing ']'. */
  Status parse_selector(Selector &sel)
  {
    sel.col = peek().col;
    const Token &t = peek();
    if (t.kind == Tok::Star) {
      next();
      sel.kind = Selector::Kind::All;
    } else if (t.kind == Tok::String) {
      sel.kind = Selector::Kind::Name;
      sel.s1 = next().s;
    } else if (is_word(t, "lib") && peek(1).kind == Tok::Colon) {
      next();
      next();
      sel.kind = Selector::Kind::Lib;
      if (peek().kind != Tok::String) {
        return unexpected("a library path string after 'lib:'");
      }
      sel.s1 = next().s;
      if (Status st = expect(Tok::Colon, "':' between the library path and the ID name");
          !st.is_ok())
      {
        return st;
      }
      if (peek().kind != Tok::String) {
        return unexpected("an ID name string");
      }
      sel.s2 = next().s;
    } else if ((t.kind == Tok::Int &&
                (peek(1).kind == Tok::RBracket || peek(1).kind == Tok::Colon)) ||
               t.kind == Tok::Colon)
    {
      if (t.kind == Tok::Int) {
        sel.a = next().i;
        sel.has_a = true;
      }
      if (peek().kind == Tok::Colon) {
        next();
        sel.kind = Selector::Kind::Slice;
        if (peek().kind == Tok::Int) {
          sel.b = next().i;
          sel.has_b = true;
        }
      } else {
        sel.kind = Selector::Kind::Index;
      }
    } else {
      sel.kind = Selector::Kind::Pred;
      Result<int> p = parse_or();
      if (!p.is_ok()) {
        return p.status();
      }
      sel.pred = *p;
    }
    return expect(Tok::RBracket, "']'");
  }

  int add_pred(const PredNode &n)
  {
    q_.preds.append(n);
    return int(q_.preds.size()) - 1;
  }

  Result<int> parse_or()
  {
    Result<int> a = parse_and();
    if (!a.is_ok()) {
      return a;
    }
    int left = *a;
    while (is_word(peek(), "or")) {
      PredNode n;
      n.kind = PredNode::Kind::Or;
      n.col = next().col;
      Result<int> b = parse_and();
      if (!b.is_ok()) {
        return b;
      }
      n.a = left;
      n.b = *b;
      left = add_pred(n);
    }
    return left;
  }

  Result<int> parse_and()
  {
    Result<int> a = parse_atom();
    if (!a.is_ok()) {
      return a;
    }
    int left = *a;
    while (is_word(peek(), "and")) {
      PredNode n;
      n.kind = PredNode::Kind::And;
      n.col = next().col;
      Result<int> b = parse_atom();
      if (!b.is_ok()) {
        return b;
      }
      n.a = left;
      n.b = *b;
      left = add_pred(n);
    }
    return left;
  }

  Result<int> parse_atom()
  {
    const Token &t = peek();
    /* `not` is a keyword unless it is used as a member name (`not == 1`). */
    if (is_word(t, "not") && peek(1).kind != Tok::Op && peek(1).kind != Tok::Dot) {
      PredNode n;
      n.kind = PredNode::Kind::Not;
      n.col = next().col;
      Result<int> a = parse_atom();
      if (!a.is_ok()) {
        return a;
      }
      n.a = *a;
      return add_pred(n);
    }
    if (t.kind == Tok::LParen) {
      next();
      Result<int> inner = parse_or();
      if (!inner.is_ok()) {
        return inner;
      }
      if (Status st = expect(Tok::RParen, "')'"); !st.is_ok()) {
        return st;
      }
      return inner;
    }

    PredNode n;
    n.kind = PredNode::Kind::Cmp;
    n.col = t.col;
    if (t.kind != Tok::Ident) {
      return unexpected("a member name, 'not' or '(' in the condition");
    }
    n.path_first = int(q_.path.size());
    while (true) {
      PathSeg seg;
      seg.name = next().s;
      if (peek().kind == Tok::LBracket) {
        next();
        if (peek().kind != Tok::Int) {
          return unexpected("an integer index inside a condition");
        }
        seg.has_index = true;
        seg.index = next().i;
        if (Status st = expect(Tok::RBracket, "']'"); !st.is_ok()) {
          return st;
        }
      }
      q_.path.append(seg);
      if (peek().kind != Tok::Dot) {
        break;
      }
      next();
      if (peek().kind != Tok::Ident) {
        return unexpected("a member name after '.'");
      }
    }
    n.path_count = int(q_.path.size()) - n.path_first;
    if (is_word(peek(), "contains")) {
      next();
      n.op = CmpOp::Contains;
    } else if (peek().kind == Tok::Op) {
      n.op = next().op;
    } else {
      return unexpected("a comparison (==, !=, <, <=, >, >=, ~ or contains)");
    }

    const Token &v = next();
    switch (v.kind) {
    case Tok::Int:
      n.lit.kind = Literal::Kind::Int;
      n.lit.i = v.i;
      n.lit.f = double(v.i);
      break;
    case Tok::Float:
      n.lit.kind = Literal::Kind::Float;
      n.lit.f = v.f;
      break;
    case Tok::String:
      n.lit.kind = Literal::Kind::String;
      n.lit.s = v.s;
      break;
    case Tok::Ident:
      if (v.text == "true" || v.text == "false") {
        n.lit.kind = Literal::Kind::Bool;
        n.lit.b = v.text == "true";
        n.lit.f = n.lit.b ? 1 : 0;
        break;
      }
      if (v.text == "null") {
        n.lit.kind = Literal::Kind::Null;
        break;
      }
      [[fallthrough]];
    default:
      pos_--;
      return unexpected("a value (number, \"string\", true, false or null)");
    }
    return add_pred(n);
  }

  Status parse_func()
  {
    if (peek().kind != Tok::Ident) {
      return unexpected("a function name after '|'");
    }
    Func f;
    f.col = peek().col;
    f.name = next().s;
    if (peek().kind == Tok::LParen) {
      next();
      if (peek().kind != Tok::Ident && peek().kind != Tok::String) {
        return unexpected("an argument");
      }
      f.arg = next().s;
      f.has_arg = true;
      if (peek().kind == Tok::Comma) {
        next();
        if (peek().kind != Tok::Ident) {
          return unexpected("an option name");
        }
        f.arg2 = next().s;
        f.has_arg2 = true;
      }
      if (Status st = expect(Tok::RParen, "')'"); !st.is_ok()) {
        return st;
      }
    }
    q_.funcs.append(f);
    return Status::ok();
  }

  Query &q_;
  const util::Vector<Token, 32> &toks_;
  int pos_ = 0;
};

} // namespace

Result<Query> parse(std::string_view text)
{
  Query q;
  util::Vector<Token, 32> toks;
  if (Status st = tokenize(text, q, toks); !st.is_ok()) {
    return st;
  }
  Parser p(q, toks);
  if (Status st = p.parse_query(); !st.is_ok()) {
    return st;
  }
  return q;
}

} // namespace bx::query
