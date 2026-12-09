/* write.cc: writes (product doc 10 §2). write_row sends the whole row with
   the sort image of every index; duplicates come back with the index that
   collided, so mysqld sees each at the row where it occurs. Bulk inserts are
   buffered and sent in batches when the statement has no IGNORE, REPLACE or
   ON DUPLICATE KEY handling. update_row and delete_row send back the
   reference of the row the read returned, with its whole old row; between
   mysqld's start_bulk_update/start_bulk_delete and their end, a statement's
   updates and deletes go in UpdateBatch and DeleteBatch requests when
   vdb-mysql allows it for the table. */
#include "sql/handler.h"
#include "sql/sql_class.h"
#include "sql/sql_lex.h"
#include "sql/table.h"
#include "sql/table_trigger_dispatcher.h"
#include "sql/trigger_def.h"
#include "common/errors.h"
#include "storage/ha_vdb.h"

namespace {
constexpr int kInsertBatch = 1000;
}

void ha_vdb_mysql_storage::start_bulk_insert(ha_rows) {
  THD *thd = ha_thd();
  LEX *lex = thd->lex;
  bulk = lex != nullptr && lex->duplicates == DUP_ERROR && !lex->is_ignore();
  bulk_req.Clear();
}

int ha_vdb_mysql_storage::flush_bulk() {
  if (bulk_req.rows_size() == 0) return 0;
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  bulk_req.set_table(tid);
  vdb::InsertReply r;
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_INSERT_BATCH, bulk_req, &r, &e);
  vdb_bump(vdb_st_requests);
  bulk_req.Clear();
  if (rc != 0) return fail(rc, e);
  for (const auto &res : r.results())
    if (!res.ok()) return fail(1, res.error());
  return 0;
}

int ha_vdb_mysql_storage::end_bulk_insert() {
  const int e = flush_bulk();
  bulk = false;
  return e;
}

int ha_vdb_mysql_storage::write_row(uchar *buf) {
  if (table->next_number_field && buf == table->record[0]) {
    if (const int e = update_auto_increment()) return e;
  }
  if (bulk) {
    encode_row(buf, bulk_req.add_rows());
    row_images(buf, bulk_req.add_images());
    if (bulk_req.rows_size() >= kInsertBatch) return flush_bulk();
    return 0;
  }
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  vdb::Insert m;
  m.set_table(tid);
  encode_row(buf, m.mutable_row());
  row_images(buf, m.mutable_images());
  vdb::InsertReply r;
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_INSERT, m, &r, &e);
  vdb_bump(vdb_st_requests);
  if (rc != 0) return fail(rc, e);
  if (r.results_size() > 0 && !r.results(0).ok()) return fail(1, r.results(0).error());
  return 0;
}

int ha_vdb_mysql_storage::update_row(const uchar *old_data, uchar *new_data) {
  /* Rows buffered for a bulk insert go first; their error is this call's. */
  if (bulk) {
    if (const int e = flush_bulk()) return e;
  }
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  vdb::Update m;
  m.set_table(tid);
  *m.mutable_old() = cur_ref;
  m.mutable_old()->clear_whole();
  encode_row(old_data, m.mutable_old()->mutable_whole());
  encode_row(new_data, m.mutable_row());
  row_images(new_data, m.mutable_images());
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_UPDATE, m, nullptr, &e);
  vdb_bump(vdb_st_requests);
  if (rc != 0) return fail(rc, e);
  return 0;
}

int ha_vdb_mysql_storage::delete_row(const uchar *buf) {
  /* Rows buffered for a bulk insert go first; their error is this call's. */
  if (bulk) {
    if (const int e = flush_bulk()) return e;
  }
  if (dbulk) {
    vdb::Delete *m = dbulk_req.add_rows();
    m->set_table(tid);
    *m->mutable_old() = cur_ref;
    m->mutable_old()->clear_whole();
    encode_row(buf, m->mutable_old()->mutable_whole());
    if (static_cast<uint32_t>(dbulk_req.rows_size()) >= batch_rows) return flush_dbulk();
    return 0;
  }
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  vdb::Delete m;
  m.set_table(tid);
  *m.mutable_old() = cur_ref;
  m.mutable_old()->clear_whole();
  encode_row(buf, m.mutable_old()->mutable_whole());
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_DELETE, m, nullptr, &e);
  vdb_bump(vdb_st_requests);
  if (rc != 0) return fail(rc, e);
  return 0;
}

/* Batched updates and deletes. mysqld calls start_bulk_* only for a
   single-table UPDATE or DELETE without AFTER triggers; a request is sent
   every batch_rows rows and at exec_bulk_update/end_bulk_delete, and
   vdb-mysql applies the rows in order and stops at the first error, as one
   request per row would. Batching stays off where a buffered row could be
   seen before it is sent: IGNORE (each row's error must be downgraded on its
   own), any trigger for the statement's event, and stored routines (they
   can read the table). vdb-mysql turns it off for tables whose writes
   cascade to other rows. Returns whether this statement may batch. */
bool ha_vdb_mysql_storage::batch_allowed(int event) {
  if (batch_rows == 0) return false;
  THD *thd = ha_thd();
  const LEX *lex = thd->lex;
  if (lex == nullptr || lex->is_ignore() || lex->uses_stored_routines()) return false;
  const auto ev = static_cast<enum_trigger_event_type>(event);
  if (table->triggers != nullptr &&
      (table->triggers->has_triggers(ev, TRG_ACTION_BEFORE) || table->triggers->has_triggers(ev, TRG_ACTION_AFTER)))
    return false;
  return true;
}

bool ha_vdb_mysql_storage::start_bulk_update() {
  if (!batch_update_ok || !batch_allowed(TRG_EVENT_UPDATE)) return true;
  if (bulk) flush_bulk();
  ubulk = true;
  ubulk_req.Clear();
  ubulk_recs.clear();
  return false;
}

int ha_vdb_mysql_storage::bulk_update_row(const uchar *old_data, uchar *new_data, uint *dup_key_found) {
  *dup_key_found = 0;
  if (!ubulk) return update_row(old_data, new_data);
  vdb::Update *m = ubulk_req.add_rows();
  m->set_table(tid);
  *m->mutable_old() = cur_ref;
  m->mutable_old()->clear_whole();
  encode_row(old_data, m->mutable_old()->mutable_whole());
  encode_row(new_data, m->mutable_row());
  row_images(new_data, m->mutable_images());
  ubulk_recs.emplace_back();
  keep_record(new_data, &ubulk_recs.back());
  if (static_cast<uint32_t>(ubulk_req.rows_size()) >= batch_rows) return flush_ubulk();
  return 0;
}

int ha_vdb_mysql_storage::exec_bulk_update(uint *dup_key_found) {
  *dup_key_found = 0;
  return flush_ubulk();
}

void ha_vdb_mysql_storage::end_bulk_update() {
  /* mysqld calls exec_bulk_update first; rows still here were never sent,
     so send them, and fail the statement if they fail. */
  if (const int e = flush_ubulk()) print_error(e, MYF(0));
  ubulk = false;
  ubulk_recs.clear();
}

bool ha_vdb_mysql_storage::start_bulk_delete() {
  if (!batch_delete_ok || !batch_allowed(TRG_EVENT_DELETE)) return true;
  if (bulk) flush_bulk();
  dbulk = true;
  dbulk_req.Clear();
  return false;
}

int ha_vdb_mysql_storage::end_bulk_delete() {
  const int e = flush_dbulk();
  dbulk = false;
  return e;
}

/* Sends the buffered updates. A row's error puts that row's new record in
   record[0] for mysqld's message; rows after it were not applied. */
int ha_vdb_mysql_storage::flush_ubulk() {
  if (ubulk_req.rows_size() == 0) return 0;
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  ubulk_req.set_table(tid);
  vdb::InsertReply r;
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_UPDATE_BATCH, ubulk_req, &r, &e);
  vdb_bump(vdb_st_requests);
  ubulk_req.Clear();
  int out = 0;
  if (rc != 0) {
    out = fail(rc, e);
  } else {
    for (int i = 0; i < r.results_size(); i++) {
      if (r.results(i).ok()) continue;
      if (static_cast<size_t>(i) < ubulk_recs.size()) put_back_record(ubulk_recs[i]);
      out = fail(1, r.results(i).error());
      break;
    }
  }
  if (out == 0) ubulk_recs.clear();
  return out;
}

int ha_vdb_mysql_storage::flush_dbulk() {
  if (dbulk_req.rows_size() == 0) return 0;
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return err;
  dbulk_req.set_table(tid);
  vdb::InsertReply r;
  vdb::Error e;
  const int rc = c->call(vdb_proto::OP_DELETE_BATCH, dbulk_req, &r, &e);
  vdb_bump(vdb_st_requests);
  dbulk_req.Clear();
  if (rc != 0) return fail(rc, e);
  for (const auto &res : r.results())
    if (!res.ok()) return fail(1, res.error());
  return 0;
}

/* A record and the values of its BLOB, TEXT and JSON fields, which the
   record only points to. */
void ha_vdb_mysql_storage::keep_record(const uchar *rec, Saved_record *out) {
  out->rec.assign(reinterpret_cast<const char *>(rec), table->s->reclength);
  const ptrdiff_t off = rec - table->record[0];
  for (uint i = 0; i < table->s->blob_fields; i++) {
    auto *b = down_cast<Field_blob *>(table->field[table->s->blob_field[i]]);
    if (b->is_real_null(off)) {
      out->blobs.emplace_back();
      continue;
    }
    const uint32 len = b->get_length(off);
    const uchar *data = b->get_blob_data(off);
    out->blobs.emplace_back(reinterpret_cast<const char *>(data), len);
  }
}

void ha_vdb_mysql_storage::put_back_record(const Saved_record &in) {
  memcpy(table->record[0], in.rec.data(), in.rec.size());
  for (uint i = 0; i < table->s->blob_fields && i < in.blobs.size(); i++) {
    auto *b = down_cast<Field_blob *>(table->field[table->s->blob_field[i]]);
    if (b->is_real_null()) continue;
    b->set_ptr(static_cast<uint32>(in.blobs[i].size()), reinterpret_cast<const uchar *>(in.blobs[i].data()));
  }
}

/* A block of auto-increment values from vdb-core (D-15). */
void ha_vdb_mysql_storage::get_auto_increment(ulonglong, ulonglong, ulonglong nb_desired, ulonglong *first,
                                              ulonglong *nb_reserved) {
  *first = ~static_cast<ulonglong>(0);
  *nb_reserved = 0;
  int err = 0;
  Vdb_conn *c = conn(&err);
  if (c == nullptr) return;
  vdb::AutoIncrement m;
  m.set_table(tid);
  m.set_count(nb_desired == 0 ? 1 : nb_desired);
  vdb::AutoIncrementReply r;
  vdb::Error e;
  if (c->call(vdb_proto::OP_AUTO_INCREMENT, m, &r, &e) != 0) return;
  *first = r.first();
  *nb_reserved = r.granted();
}
