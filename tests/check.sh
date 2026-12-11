#!/usr/bin/env bash
set -euo pipefail
bin=${1:?Pass the path to noilconf}
project=$(cd "$(dirname "$0")/.." && pwd -P)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir "$scratch/bin"
if [[ $# -eq 2 ]]; then
    ln -s "$2" "$scratch/bin/noilpm"
elif [[ -f $project/../noilpm/noilpm.c ]]; then
    "${CC:-cc}" -std=c99 -Wall -Wextra -Werror "$project/../noilpm/noilpm.c" -o "$scratch/bin/noilpm"
elif pm=$(type -P noilpm); then
    ln -s "$(cd "$(dirname "$pm")" && pwd -P)/noilpm" "$scratch/bin/noilpm"
else
    printf 'Package tests require noilpm with the ensure command on PATH.\n' >&2
    exit 1
fi
export PATH="$scratch/bin:$PATH"
export NOILPM_ROOT="$scratch/root"
cd "$scratch"
mkdir -p "$NOILPM_ROOT/usr/share/noilpm/repository" config/sub
repository="$NOILPM_ROOT/usr/share/noilpm/repository"
installed="$NOILPM_ROOT/opt/noilpm/bin"
for pkg in nano vim extra; do
    mkdir -p "$repository/$pkg/files"
    printf '1\n' > "$repository/$pkg/revision"
    printf '#!/bin/sh\necho %s\n' "$pkg" > "$repository/$pkg/files/$pkg"
    chmod +x "$repository/$pkg/files/$pkg"
done

sample="$project/tests/etc/noil/conf/index.conf"
printf '%s\n' nano vim > expected
"$bin" check "$sample" > actual
cmp expected actual
if [[ -d $project/../rootfs ]]; then
    "$bin" check "$project/../rootfs/etc/noil/conf/index.conf" > actual
    cmp expected actual
fi
test ! -e "$NOILPM_ROOT/opt"

printf 'INCLUDE "sub/child #1.conf" # comment\r\nPACKAGES="extra,vim"\r\n' > config/index
printf '  INCLUDE "%s"\n' "$sample" > 'config/sub/child #1.conf'
printf '%s\n' nano vim extra > expected
"$bin" check config/index > actual
cmp expected actual

reject() {
    if "$bin" "$@" > output 2> errors; then
        printf 'noilconf unexpectedly accepted: %s\n' "$*" >&2
        exit 1
    fi
    test -s errors
}
reject check missing
reject apply config
reject bogus
reject check "$sample" extra
for line in 'PACKAGES = "vim, "' 'PACKAGES = "-q"' 'PACKAGES = "a b"' \
    'PACKAGES = "$(id)"' 'PACKAGES = "a/b"' 'PACKAGES "a"' 'PACKAGES = vim' \
    'PACKAGES = "vim' 'PACKAGES = "vim" trailing' 'OTHER = "x"' 'INCLUDE ""'; do
    printf 'PACKAGES = "nano"\n%s\n' "$line" > bad
    reject apply bad
    grep -F 'bad:2:' errors >/dev/null
done
printf 'PACKAGES = "vim"\0ignored\n' > bad
reject apply bad
printf 'INCLUDE "missing"\n' > bad
reject apply bad
grep -F missing errors >/dev/null
ln -s index config/alias
printf 'INCLUDE "../alias"\n' > 'config/sub/child #1.conf'
reject apply config/index
grep -F cycle errors >/dev/null
printf 'PACKAGES = ""\n' > empty
"$bin" apply empty
test ! -e "$NOILPM_ROOT/opt"
PATH="$scratch" reject apply "$sample"
grep -F 'running noilpm' errors >/dev/null

"$bin" apply "$sample" > first &
pid=$!
"$bin" apply "$sample" > second
wait "$pid"
test "$("$installed/nano")" = nano
test "$("$installed/vim")" = vim
"$bin" apply "$sample" > repeated
grep -Fx 'Already installed nano' repeated >/dev/null
grep -Fx 'Already installed vim' repeated >/dev/null
printf 'PACKAGES="extra, missing"\n' > unavailable
reject apply unavailable
grep -F missing errors >/dev/null
test ! -e "$installed/extra"

# A configured snapshot remains usable offline. An unlisted package stays installed.
mv "$repository" offline
printf 'PACKAGES="extra"\n' > additional
"$bin" apply additional
test "$("$installed/extra")" = extra
test "$("$installed/nano")" = nano
# A user-selected repository also takes precedence over the bundled one.
mkdir -p custom/work/files
printf '1\n' > custom/work/revision
cp "$installed/nano" custom/work/files/work
"$scratch/bin/noilpm" update "$scratch/custom"
printf 'PACKAGES="work, nano"\n' > additional
"$bin" apply additional
test -x "$installed/work"
printf 'noilconf parsing, includes and package application passed.\n'
