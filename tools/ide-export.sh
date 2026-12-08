#!/usr/bin/env bash
# ide-export.sh: runs inside the toolchain container (tools/ide-setup.sh starts
# it). Gathers what an IDE needs to understand src/ outside the container:
#
#   $OUT/mysql    MySQL's headers (the source tree, without storage/vdb)
#   $OUT/build    the headers MySQL's build generates (my_config.h, vdb.pb.h, ...)
#   $OUT/sysroot  the container's system and C++ standard library headers
#   $OUT/compile_commands.json  vdb.so's compile commands, rewritten for clang
#                 on the host: host paths, the container's headers, no GCC-only flags
#
# Environment: SRC, BLD, VDB_SRC as in build/build.sh; OUT (default /ide);
# HOST_SRC (this repository's src/ on the host) and HOST_IDE (OUT on the host).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="${SRC:-/work/mysql}"
BLD="${BLD:-/work/build}"
OUT="${OUT:-/ide}"
: "${HOST_SRC:?HOST_SRC required}" "${HOST_IDE:?HOST_IDE required}"

[ -f "$BLD/CMakeCache.txt" ] || {
  echo "ide-export.sh: no configured mysqld build in $BLD; run build/dev.sh server first" >&2
  exit 1
}

# Have CMake write compile_commands.json (no compile flag changes, so nothing
# of mysqld rebuilds), then build vdb.so so its generated headers exist.
cmake "$BLD" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null
if [ -z "${SKIP_PLUGIN_BUILD:-}" ]; then
  "$HERE/../build/build.sh" plugin >/dev/null
fi
[ -f "$BLD/compile_commands.json" ] || { echo "ide-export.sh: CMake wrote no compile_commands.json" >&2; exit 1; }

copy_headers() {  # copy_headers <from> <to> [find exclusions...]
  local from="$1" to="$2"
  shift 2
  mkdir -p "$to"
  (cd "$from" && find . "$@" -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.hh' -o -name '*.inc' \
    -o -name '*.ic' -o -name '*.ipp' -o -name '*.def' \) -print0 | tar --null -T - -cf -) | tar -xf - -C "$to"
}

rm -rf "${OUT:?}/mysql" "$OUT/build" "$OUT/sysroot"
copy_headers "$SRC" "$OUT/mysql" -path ./storage/vdb -prune -o
copy_headers "$BLD" "$OUT/build"

# The system headers, laid out as a sysroot so clang finds the C++ standard
# library the way GCC does here (crtbegin.o is how clang recognises the GCC
# installation; it holds no headers).
triple="$(gcc -dumpmachine)"
gccdir="$(dirname "$(gcc -print-libgcc-file-name)")"
mkdir -p "$OUT/sysroot/usr" "$OUT/sysroot$gccdir"
cp -a /usr/include "$OUT/sysroot/usr/"
cp -a "$gccdir/include" "$OUT/sysroot$gccdir/"
cp "$gccdir/crtbegin.o" "$OUT/sysroot$gccdir/" 2>/dev/null || touch "$OUT/sysroot$gccdir/crtbegin.o"

# vdb.so's own entries, rewritten for the host.
TRIPLE="$triple" SRC="$SRC" BLD="$BLD" OUT="$OUT" HOST_SRC="$HOST_SRC" HOST_IDE="$HOST_IDE" \
  perl -MJSON::PP -e '
  my ($src, $bld, $hsrc, $hide, $triple) = @ENV{qw(SRC BLD HOST_SRC HOST_IDE TRIPLE)};
  local $/;
  open my $in, "<", "$bld/compile_commands.json" or die "compile_commands.json: $!";
  my $all = decode_json(<$in>);
  # GCC-only flags clang does not know, and ones that only matter for the object file.
  my %drop = map { $_ => 1 } qw(-flto=auto -ffat-lto-objects -Wlogical-op -Wstringop-truncation
    -Wimplicit-fallthrough=5 -Wmissing-include-dirs);
  my @out;
  for my $e (@$all) {
    my $file = $e->{file};
    next unless $file =~ m{^\Q$src\E/storage/vdb/(.+)$} && $file !~ m{/generated/};
    my $rel = $1;
    my @args = split " ", $e->{command};
    shift @args;  # the compiler
    my @new = ("clang++", "--target=$triple", "--sysroot=$hide/sysroot", "-I$hide/vdb-root");
    for (my $i = 0; $i < @args; $i++) {
      my $a = $args[$i];
      if ($a eq "-o" || $a eq "-c") { $i++; next; }
      next if $drop{$a} || $a =~ /^-ffile-prefix-map=/;
      $a =~ s{\Q$bld\E}{$hide/build}g;
      $a =~ s{\Q$src\E}{$hide/mysql}g;
      push @new, $a;
    }
    my $dir = $e->{directory};
    $dir =~ s{^\Q$bld\E}{$hide/build};
    push @new, "-c", "$hsrc/$rel";
    push @out, { directory => $dir, file => "$hsrc/$rel", arguments => \@new };
  }
  die "no vdb.so entries in compile_commands.json\n" unless @out;
  open my $o, ">", "$ENV{OUT}/compile_commands.json" or die $!;
  print $o JSON::PP->new->canonical->pretty->encode(\@out);
  printf STDERR "ide-export.sh: %d source files\n", scalar @out;
'

# Hand the files to the host user (on Linux the container writes them as root).
if [ -n "${HOST_UID:-}" ]; then chown -R "$HOST_UID:${HOST_GID:-$HOST_UID}" "$OUT"; fi
