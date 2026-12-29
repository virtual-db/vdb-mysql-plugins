/* eventpool.cc: the event connections (doc 08 §5, product doc 04 §2.3).
   Four connections serve synchronous calls (Rewrite, Ping, DdlCaptured,
   QueryReceived, Connect); a fifth carries asynchronous Events from a bounded queue.
   When it is full a statement waits for room: an event is not dropped while
   vdb-mysql can be reached. */
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "statements/statements.h"

unsigned long long vdb_st_events_dropped, vdb_st_rewrites;

namespace {
constexpr int kSync = 4;
constexpr size_t kQueueCap = 10000;

struct Slot {
  std::mutex mu;
  Vdb_conn conn;
};
Slot slots[kSync];

/* Constructed when mysqld loads vdb.so; an allocation failure there cannot be
   reported anywhere, so the checks for it are off. */
std::mutex qmu;
std::condition_variable qcv;
std::condition_variable qroom;  // NOLINT(cert-err58-cpp)
std::deque<std::string> queue;  // NOLINT(cert-err58-cpp)
bool stopping = false;
std::thread worker;

void run_worker() {
  Vdb_conn conn;
  std::string err;
  for (;;) {
    std::string body;
    {
      std::unique_lock<std::mutex> l(qmu);
      qcv.wait(l, [] { return stopping || !queue.empty(); });
      if (stopping && queue.empty()) return;
      body = std::move(queue.front());
      queue.pop_front();
      qroom.notify_one();
    }
    if (!conn.is_open() && !conn.connect(vdb::daemon::CONN_EVENT, 0, &err)) {
      vdb_bump(vdb_st_events_dropped);
      continue;
    }
    vdb::daemon::Event e;
    e.ParseFromString(body);
    if (!conn.send(vdb_proto::OP_EVENT, e)) vdb_bump(vdb_st_events_dropped);
  }
}
}  // namespace

namespace {
/* Borrow the next synchronous connection, connected, and run fn on it with
   the slot locked. Returns -1 with *err set when vdb-mysql is unreachable. */
template <typename Fn>
int with_slot(vdb::Error *err, Fn fn) {
  static std::atomic<unsigned> next{0};
  Slot &s = slots[next.fetch_add(1) % kSync];
  const std::lock_guard<std::mutex> l(s.mu);
  std::string why;
  if (!s.conn.is_open() && !s.conn.connect(vdb::daemon::CONN_EVENT, 0, &why)) {
    if (err) err->set_message(why);
    return -1;
  }
  return fn(s.conn);
}
}  // namespace

int vdb_event_call(vdb_proto::Op op, const google::protobuf::MessageLite &req, google::protobuf::MessageLite *reply,
                   vdb::Error *err, bool *query_intercept) {
  return with_slot(err, [&](Vdb_conn &c) {
    if (query_intercept) *query_intercept = c.query_intercept();
    return c.call(op, req, reply, err);
  });
}

bool vdb_event_query_intercept() {
  bool on = false;
  with_slot(nullptr, [&](Vdb_conn &c) {
    on = c.query_intercept();
    return 0;
  });
  return on;
}

void vdb_event_send(const vdb::daemon::Event &e) {
  std::unique_lock<std::mutex> l(qmu);
  qroom.wait(l, [] { return stopping || queue.size() < kQueueCap; });
  if (stopping) {
    vdb_bump(vdb_st_events_dropped);
    return;
  }
  queue.push_back(e.SerializeAsString());
  qcv.notify_one();
}

void vdb_events_start() {
  const std::lock_guard<std::mutex> l(qmu);
  stopping = false;
  worker = std::thread(run_worker);
}

void vdb_events_stop() {
  {
    const std::lock_guard<std::mutex> l(qmu);
    stopping = true;
  }
  qcv.notify_all();
  qroom.notify_all();
  if (worker.joinable()) worker.join();
  for (Slot &s : slots) {
    const std::lock_guard<std::mutex> l(s.mu);
    s.conn.close();
  }
}
