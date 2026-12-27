# Contributing to vdb-mysql-plugins

> [!IMPORTANT]
> ### Public Contributions Are Not Yet Open
>
> VirtualDB is not currently accepting public pull requests. Please open an issue instead.

## What belongs here

Only the C++ plug-ins (`src/`) and the scripts that build `mysqld` with them (`build/`, `Dockerfile`). Logic that
decides anything (visibility, pushdown, logins, privileges, which clause to remove) belongs in `vdb-mysql`, its libraries or
`vdb-core`; the C++ calls MySQL's functions and forwards results.

## Rules

- One file per concern, with a header comment saying what it does and which plan section it implements.
- `.clang-format` (Google, as MySQL's tree; checked with clang-format 23.1.5: `pip install clang-format==23.1.5`); no exceptions; errors are `HA_ERR_*` and `CR_*` codes.
- `.clang-tidy` lists the checks `src/` passes. Editors that use clangd (Zed, VS Code, CLion) show them and compile
  errors as you type, with no setup: `compile_flags.txt` points clangd at the headers in `ide/` (`ide/README.md`).
- Include this repository's headers by their path in `src/` (`#include "common/conn.h"`).
- No C++ unit tests: behaviour is tested from Go in `vdb-tests` (the ENGINE, STATS, ALTER, STATEMENTS, PROTO and FAIL
  suites).
- `src/common/vdb.proto` is a copy of `vdb-mysql-storage/protocol/vdb.proto`, and `daemon.proto` of
  `vdb-mysql-daemon/protocol/daemon.proto`; change them there and copy them here.
- CI builds `vdb.so` with `VDB_WERROR=ON`: any compiler warning in `src/` fails the Test check. MySQL's own warnings
  do not.
