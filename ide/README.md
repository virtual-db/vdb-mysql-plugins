# ide/: headers for editors, not for builds

`vdb.so` compiles inside MySQL's source tree, so an editor opening this repository on its own finds none of
MySQL's headers (`sql/handler.h`, `mysql/plugin.h`, ...) and reports hundreds of errors. This folder holds a copy
of every header `src/` reads, and `compile_flags.txt` at the repository root points clangd at it. Any editor that
uses clangd (Zed, VS Code with the clangd extension, CLion, Neovim, ...) is then clean on a plain open, with
nothing to run first.

- `mysql/`: MySQL 8.4.13's own headers (the source tree), as `src/` includes them, plus the rest of `include/`,
  `libs/`, `sql/*.h`, `sql/auth`, `sql/dd` and `sql/join_optimizer`.
- `mysql-build/`: the headers MySQL's build generates (`my_config.h`, `mysqld_error.h`, ...) and
  `storage/vdb/generated/vdb.pb.h`, the protocol code generated from `src/common/vdb.proto`.
- `sysroot/`: the Linux system and C++ standard library headers (GCC 13). clangd reads `src/` as Linux code
  (`--target=x86_64-linux-gnu`) on any machine, because mysqld and `vdb.so` only build for Linux.

The builds never read this folder: `build/build.sh` compiles against the real MySQL tree.

## When to refresh it

- **`src/common/vdb.proto` changed**: copy the regenerated `vdb.pb.h` from a build
  (`/work/build/storage/vdb/generated/vdb.pb.h` in the `build/dev.sh` volume) to
  `mysql-build/storage/vdb/generated/`. CI's Test check fails until it matches.
- **The default mysqld release in `build/mysql-releases.txt` changed**, or `src/` includes a MySQL header that is
  not here: copy the headers again from that release's source and build trees.
