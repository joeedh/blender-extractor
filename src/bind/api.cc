#include "bind/api.h"

#include "base/byte_sink.h"
#include "blend/info.h"
#include "blend/links.h"
#include "export/kinds.h"
#include "export/mesh/model.h"
#include "query/eval.h"
#include "value/json_writer.h"

#include "litestl/binding/foreign.h"
#include "litestl/util/alloc.h"

namespace blendex {

namespace alloc = litestl::alloc;
namespace foreign = litestl::binding::foreign;
using litestl::binding::BindingManager;

namespace {

util::string g_last_error;

void set_error(const bx::Status &st)
{
  bx::JsonWriter w(false);
  bx::write_error(w, st);
  g_last_error = bx::mesh::make_string(w.text());
}

/* Forwards a document to a JS `Output` through foreign dispatch. After the first
 * failure (the JS method threw, say) it drops the rest and remembers why. Releases the
 * handle's count when destroyed, as foreign::call's contract asks. */
class ForeignSink : public bx::ByteSink {
public:
  explicit ForeignSink(uint32_t handle) : handle_(handle)
  {
  }
  ~ForeignSink() override
  {
    foreign::release(handle_);
  }

  void text(std::span<const uint8_t> bytes) override
  {
    send("text", bytes);
  }
  void binary(std::span<const uint8_t> bytes) override
  {
    send("binary", bytes);
  }
  bool failed() const override
  {
    return failed_;
  }

  /** The failure as a Status, prefixed with what was being written. */
  bx::Status status() const
  {
    return bx::Status::error(bx::ErrorCode::Io, "output failed: %s", error_.c_str());
  }

private:
  void send(const char *slot, std::span<const uint8_t> bytes)
  {
    if (failed_) {
      return;
    }
    const types::Method *m = Output::defineBindings()->findMethod(slot);
    void *args[1] = {&bytes};
    failed_ = !foreign::call(handle_, m, args, nullptr, &error_);
  }

  uint32_t handle_;
  bool failed_ = false;
  util::string error_;
};

/* Finishes a call: a sink failure outranks success, and either way the error is
 * recorded for lastError(). */
bool finish(const bx::Status &st, const ForeignSink &sink)
{
  if (!st.is_ok()) {
    set_error(st);
    return false;
  }
  if (sink.failed()) {
    set_error(sink.status());
    return false;
  }
  return true;
}

std::string_view view_of(const util::string &s)
{
  return {s.c_str(), size_t(s.size())};
}

} // namespace

/* ---- InputBuffer ---- */

InputBuffer::InputBuffer(uint32_t size)
{
  bx::Result<bx::ByteBuffer> r = bx::ByteBuffer::allocate(size);
  if (r.is_ok()) {
    bytes_ = r.take();
  }
}

void *InputBuffer::data()
{
  return bytes_.data();
}

uint32_t InputBuffer::size() const
{
  return uint32_t(bytes_.size());
}

bx::ByteBuffer InputBuffer::take()
{
  return std::move(bytes_);
}

const types::Struct<InputBuffer> *InputBuffer::defineBindings()
{
  static types::Struct<InputBuffer> *st = nullptr;
  if (st) {
    return st;
  }
  alloc::PermanentGuard guard;
  st = new types::Struct<InputBuffer>("blendex::InputBuffer", sizeof(InputBuffer));
  BIND_STRUCT_CONSTRUCTOR(st, "main", uint32_t);
  BIND_STRUCT_METHOD(st, data, MARGS());
  BIND_STRUCT_METHOD(st, size, MARGS());
  return st;
}

/* ---- Output ---- */

void Output::text(std::span<const uint8_t>) const
{
}

void Output::binary(std::span<const uint8_t>) const
{
}

const types::Struct<Output> *Output::defineBindings()
{
  static types::Struct<Output> *st = nullptr;
  if (st) {
    return st;
  }
  alloc::PermanentGuard guard;
  st = new types::Struct<Output>("blendex::Output", sizeof(Output));
  st->isInterface = true;
  BIND_STRUCT_METHOD(st, text, MARGS("bytes"));
  BIND_STRUCT_METHOD(st, binary, MARGS("bytes"));
  return st;
}

/* ---- Blend ---- */

Blend::Blend(bx::BlendFile &&file, const util::string &name)
    : file_(std::move(file)), name_(name), libs_(file_, view_of(name_), &loader_)
{
}

util::string Blend::libraryRequests()
{
  loader_.clear_requests();
  libs_.retry_missing();
  bx::LinkClosure closure;
  bx::collect_linked(libs_, closure);
  bx::JsonWriter w(false);
  w.begin_array();
  for (const util::string &r : loader_.requests()) {
    w.value(view_of(r));
  }
  w.end_array();
  return bx::mesh::make_string(w.text());
}

void Blend::provideLibrary(const util::string &path, InputBuffer &input)
{
  loader_.provide(view_of(path), input.take());
}

void Blend::refuseLibrary(const util::string &path)
{
  loader_.refuse(view_of(path));
}

bool Blend::info(uint32_t out, bool pretty, int32_t maxItems)
{
  g_last_error = util::string();
  ForeignSink sink(out);
  {
    bx::JsonWriter w(&sink, pretty);
    bx::write_info(w, file_, view_of(name_), maxItems < 0 ? 0 : maxItems);
    w.finish();
  }
  return finish(bx::Status::ok(), sink);
}

bool Blend::query(uint32_t out,
                  const util::string &expr,
                  int32_t depth,
                  int32_t maxItems,
                  bool full,
                  bool pretty)
{
  g_last_error = util::string();
  ForeignSink sink(out);
  bx::Status st;
  {
    bx::MaterializeOptions mopts;
    mopts.depth = depth < 0 ? 0 : depth;
    mopts.max_items = maxItems < 0 ? 0 : maxItems;
    mopts.full = full;
    bx::JsonWriter w(&sink, pretty);
    st = bx::query::run_query(file_, view_of(expr), mopts, w);
  }
  return finish(st, sink);
}

bool Blend::exportData(uint32_t out,
                       const util::string &kind,
                       const util::string &names,
                       int32_t maxItems,
                       bool pretty,
                       bool buffers,
                       bool allNormals,
                       bool linked)
{
  g_last_error = util::string();
  bx::exporter::Kind k;
  if (!bx::exporter::parse_kind(view_of(kind), k)) {
    return finish(bx::Status::error(bx::ErrorCode::Usage,
                                    "unknown export kind '%s'; the kinds are %s",
                                    kind.c_str(),
                                    bx::exporter::kind_list()),
                  ForeignSink(out));
  }
  if (allNormals && k != bx::exporter::Kind::Mesh) {
    return finish(
        bx::Status::error(bx::ErrorCode::Usage, "normals apply to mesh exports only"),
        ForeignSink(out));
  }
  if (buffers && k != bx::exporter::Kind::Mesh) {
    return finish(
        bx::Status::error(bx::ErrorCode::Usage, "buffers apply to mesh exports only"),
        ForeignSink(out));
  }
  util::Vector<std::string_view, 8> list;
  const std::string_view all = view_of(names);
  for (size_t at = 0; at < all.size();) {
    const size_t end = std::min(all.find('\0', at), all.size());
    list.append(all.substr(at, end - at));
    at = end + 1;
  }
  ForeignSink sink(out);
  bx::BinaryOut binary(sink);
  bx::mesh::JsonOptions jopts;
  jopts.max_items = maxItems;
  jopts.buffer = buffers ? &binary : nullptr;
  jopts.all_normals = allNormals;
  bx::Status st;
  {
    bx::JsonWriter w(&sink, pretty);
    st = bx::exporter::write_document(
        w, file_, k, view_of(name_), {list.data(), size_t(list.size())}, linked, jopts);
    if (st.is_ok()) {
      w.finish();
    }
  }
  return finish(st, sink);
}

const types::Struct<Blend> *Blend::defineBindings()
{
  static types::Struct<Blend> *st = nullptr;
  if (st) {
    return st;
  }
  alloc::PermanentGuard guard;
  st = new types::Struct<Blend>("blendex::Blend", sizeof(Blend));
  BIND_STRUCT_METHOD(st, info, MARGS("out", "pretty", "maxItems"));
  BIND_STRUCT_METHOD(
      st, query, MARGS("out", "expr", "depth", "maxItems", "full", "pretty"));
  BIND_STRUCT_METHOD(st,
                     exportData,
                     MARGS("out",
                           "kind",
                           "names",
                           "maxItems",
                           "pretty",
                           "buffers",
                           "allNormals",
                           "linked"));
  BIND_STRUCT_METHOD(st, libraryRequests, MARGS());
  BIND_STRUCT_METHOD(st, provideLibrary, MARGS("path", "input"));
  BIND_STRUCT_METHOD(st, refuseLibrary, MARGS("path"));
  return st;
}

/* ---- functions ---- */

Blend *open(InputBuffer &input, const util::string &name)
{
  g_last_error = util::string();
  bx::Result<bx::BlendBytes> bytes = bx::load_blend_bytes(input.take());
  if (!bytes.is_ok()) {
    set_error(bytes.status());
    return nullptr;
  }
  bx::Result<bx::BlendFile> file = bx::BlendFile::from_bytes(bytes.take());
  if (!file.is_ok()) {
    set_error(file.status());
    return nullptr;
  }
  return alloc::New<Blend>("blendex::Blend", file.take(), name);
}

util::string lastError()
{
  return g_last_error;
}

BindingManager *manager()
{
  static BindingManager *mgr = nullptr;
  if (!mgr) {
    alloc::PermanentGuard guard;
    mgr = alloc::New<BindingManager>("blendex BindingManager");
    mgr->add(litestl::binding::Bind<InputBuffer>());
    mgr->add(litestl::binding::Bind<Output>());
    mgr->add(litestl::binding::Bind<Blend>());
    BIND_FUNCTION(mgr, "blendex::open", open, MARGS("input", "name")).returnsOwned();
    BIND_FUNCTION(mgr, "blendex::lastError", lastError, MARGS());
    mgr->validate();
  }
  return mgr;
}

} // namespace blendex
