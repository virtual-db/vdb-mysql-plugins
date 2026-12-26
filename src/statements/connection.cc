/* connection.cc: MYSQL_AUDIT_CONNECTION_CONNECT and _DISCONNECT (doc 08 §5).
   A login is reported before the client is told it succeeded, and waits for
   the answer: vdb-mysql can refuse it. A disconnect is an Event,
   asynchronously. */
#include "my_sys.h"
#include "mysqld_error.h"
#include "statements/statements.h"

int vdb_on_connection(MYSQL_THD thd, const mysql_event_connection *ev) {
  const bool login = ev->event_subclass == MYSQL_AUDIT_CONNECTION_CONNECT;
  if (!login && ev->event_subclass != MYSQL_AUDIT_CONNECTION_DISCONNECT) return 0;
  if (vdb_statements_skip(thd)) return 0;
  vdb::daemon::Event e;
  e.set_kind(login ? vdb::daemon::EVENT_CONNECT : vdb::daemon::EVENT_DISCONNECT);
  e.set_conn_id(ev->connection_id);
  if (ev->priv_user.str) e.set_account(ev->priv_user.str, ev->priv_user.length);
  if (ev->host.str && ev->host.length)
    e.set_host(ev->host.str, ev->host.length);
  else if (ev->ip.str)
    e.set_host(ev->ip.str, ev->ip.length);
  e.set_error_code(static_cast<uint32_t>(ev->status));
  if (!login) {
    vdb_event_send(e);
    return 0;
  }
  vdb::Error err;
  const int rc = vdb_event_call(vdb_proto::OP_CONNECT, e, nullptr, &err, nullptr);
  /* A login mysqld refused already keeps its own error. */
  if (rc == 0 || ev->status != 0) return 0;
  if (rc == 1)
    my_printf_error(ER_ACCESS_DENIED_ERROR, "VDB: %s", MYF(0), err.message().c_str());
  else
    my_printf_error(ER_UNKNOWN_ERROR, "VDB is unavailable", MYF(0));
  return 1;
}
