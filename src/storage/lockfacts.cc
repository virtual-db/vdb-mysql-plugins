/* lockfacts.cc: the raw values mysqld gives a table handle where InnoDB
   decides a read's lock (store_lock, external_lock, start_stmt,
   init_table_handle_for_HANDLER), recorded for vdb-mysql (handoff #18).
   vdb.so decides nothing here: vdb-mysql-engine's internal/innodb replays
   InnoDB's select_lock_type rule on these facts. The switches translate
   mysqld's named constants 1:1 into the protocol's pinned enums, so the
   compiler checks them against the mysqld this is built with. */
#include "my_sqlcommand.h"
#include "mysql/plugin.h"
#include "sql/handler.h"
#include "sql/table.h"
#include "storage/vdb/storage/ha_vdb.h"

namespace {
vdb::ThrLockType thr_lock_of(thr_lock_type lt) {
  switch (lt) {
    case TL_IGNORE:
      return vdb::TL_IGNORE;
    case TL_UNLOCK:
      return vdb::TL_UNLOCK;
    case TL_READ_DEFAULT:
      return vdb::TL_READ_DEFAULT;
    case TL_READ:
      return vdb::TL_READ;
    case TL_READ_WITH_SHARED_LOCKS:
      return vdb::TL_READ_WITH_SHARED_LOCKS;
    case TL_READ_HIGH_PRIORITY:
      return vdb::TL_READ_HIGH_PRIORITY;
    case TL_READ_NO_INSERT:
      return vdb::TL_READ_NO_INSERT;
    case TL_WRITE_ALLOW_WRITE:
      return vdb::TL_WRITE_ALLOW_WRITE;
    case TL_WRITE_CONCURRENT_DEFAULT:
      return vdb::TL_WRITE_CONCURRENT_DEFAULT;
    case TL_WRITE_CONCURRENT_INSERT:
      return vdb::TL_WRITE_CONCURRENT_INSERT;
    case TL_WRITE_DEFAULT:
      return vdb::TL_WRITE_DEFAULT;
    case TL_WRITE_LOW_PRIORITY:
      return vdb::TL_WRITE_LOW_PRIORITY;
    case TL_WRITE:
      return vdb::TL_WRITE;
    case TL_WRITE_ONLY:
      return vdb::TL_WRITE_ONLY;
  }
  return vdb::THR_LOCK_UNSPECIFIED;
}

vdb::SqlCommand sql_command_of(THD *thd) {
  switch (static_cast<enum_sql_command>(thd_sql_command(thd))) {
    case SQLCOM_SELECT:
      return vdb::SQL_COMMAND_SELECT;
    case SQLCOM_INSERT_SELECT:
      return vdb::SQL_COMMAND_INSERT_SELECT;
    case SQLCOM_REPLACE_SELECT:
      return vdb::SQL_COMMAND_REPLACE_SELECT;
    case SQLCOM_UPDATE:
      return vdb::SQL_COMMAND_UPDATE;
    case SQLCOM_CREATE_TABLE:
      return vdb::SQL_COMMAND_CREATE_TABLE;
    case SQLCOM_CHECKSUM:
      return vdb::SQL_COMMAND_CHECKSUM;
    case SQLCOM_LOCK_TABLES:
      return vdb::SQL_COMMAND_LOCK_TABLES;
    case SQLCOM_FLUSH:
      return vdb::SQL_COMMAND_FLUSH;
    case SQLCOM_DROP_TABLE:
      return vdb::SQL_COMMAND_DROP_TABLE;
    case SQLCOM_INSERT:
      return vdb::SQL_COMMAND_INSERT;
    case SQLCOM_DELETE:
      return vdb::SQL_COMMAND_DELETE;
    case SQLCOM_REPLACE:
      return vdb::SQL_COMMAND_REPLACE;
    case SQLCOM_UPDATE_MULTI:
      return vdb::SQL_COMMAND_UPDATE_MULTI;
    case SQLCOM_DELETE_MULTI:
      return vdb::SQL_COMMAND_DELETE_MULTI;
    case SQLCOM_HA_READ:
      return vdb::SQL_COMMAND_HA_READ;
    default:
      return vdb::SQL_COMMAND_OTHER;
  }
}
}  // namespace

/* store_lock: kept only for a lock type other than TL_IGNORE, as InnoDB
   keeps its state on TL_IGNORE; the type as mysqld passed it. */
void ha_vdb_mysql_storage::note_store_lock(THD *thd, thr_lock_type lt) {
  if (lt == TL_IGNORE) return;
  lock_facts.set_store_lock_type(thr_lock_of(lt));
  lock_facts.set_store_sql_command(sql_command_of(thd));
  lock_facts.set_store_in_lock_tables(thd_in_lock_tables(thd));
}

/* external_lock (F_RDLCK or F_WRLCK): a new statement, or LOCK TABLES. The
   start_stmt and HANDLER values belong to the calls after it. */
void ha_vdb_mysql_storage::note_external_lock(int lock_type) {
  lock_facts.set_external_lock(lock_type == F_WRLCK ? vdb::EXTERNAL_LOCK_WRITE : vdb::EXTERNAL_LOCK_READ);
  lock_facts.set_start_stmt(false);
  lock_facts.clear_start_stmt_type();
  lock_facts.clear_start_stmt_sql_command();
  lock_facts.set_for_handler(false);
}

/* start_stmt: a statement under LOCK TABLES; the command read again here. */
void ha_vdb_mysql_storage::note_start_stmt(THD *thd, thr_lock_type lt) {
  lock_facts.set_start_stmt(true);
  lock_facts.set_start_stmt_type(thr_lock_of(lt));
  lock_facts.set_start_stmt_sql_command(sql_command_of(thd));
}

void ha_vdb_mysql_storage::init_table_handle_for_HANDLER() { lock_facts.set_for_handler(true); }
