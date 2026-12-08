# IDE setup

`vdb.so` only compiles inside MySQL's source tree (`build/build.sh plugin` copies `src/` to `storage/vdb`), inside the
build container. Opened on its own, `src/` has none of that: an IDE finds neither MySQL's headers (`sql/handler.h`,
...) nor this repository's own `#include "storage/vdb/..."` paths, so it marks nearly every line as an error. Those
errors are the IDE's, not the code's: CI compiles `src/` with every warning an error.

`tools/ide-setup.sh` gives the IDE what the compiler sees:

```sh
build/dev.sh server        # once: builds mysqld in the Docker volume (long)
tools/ide-setup.sh         # copies the headers out, writes compile_commands.json
```

It copies MySQL's headers, the headers its build generates (`my_config.h`, `vdb.pb.h`, ...) and the container's
system headers to `~/.cache/vdb/ide` (about 270 MB), and writes `compile_commands.json` at the repository root (not
committed). That file has the exact compile command of each `src/` file, rewritten for clang on your machine.
`VOL` picks another build volume than `vdb-mysql-work`.

Run it again after a change to `build/` or a new default mysqld release. A change to `src/` needs nothing.

## Editors

The editor needs clangd, the C++ language server from LLVM, or CLion (which bundles it).

- **VS Code**: install the `clangd` extension (`llvm-vs-code-extensions.vscode-clangd`). If Microsoft's C/C++
  extension is installed, let clangd turn off its IntelliSense when it asks. Reload the window after
  `tools/ide-setup.sh`.
- **CLion**: open the repository folder; CLion finds `compile_commands.json` and loads it as the project.
- **Zed, Neovim, Emacs, Sublime**: anything using clangd reads `compile_commands.json` the same way.

clangd also runs the checks in `.clang-tidy` as you type, and formats with `.clang-format` (the CI Lint check uses
clang-format 23.1.5: `pip install clang-format==23.1.5`).

## Running the checks by hand

```sh
run-clang-tidy -p . src/                     # the .clang-tidy checks, every file
clang-format --dry-run --Werror src/*/*.cc   # what the Lint check runs
```
