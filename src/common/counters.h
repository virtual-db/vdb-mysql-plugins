/* counters.h: the status counters (SHOW GLOBAL STATUS LIKE 'vdb%') are plain
   unsigned long long variables, because mysqld reads them by address
   (SHOW_LONGLONG). Every increment goes through vdb_bump, which makes it
   atomic without changing the variable's type. */
#ifndef VDB_COMMON_COUNTERS_H
#define VDB_COMMON_COUNTERS_H

#include <atomic>

inline void vdb_bump(unsigned long long &c, unsigned long long n = 1) {
  std::atomic_ref<unsigned long long>(c).fetch_add(n, std::memory_order_relaxed);
}

#endif
