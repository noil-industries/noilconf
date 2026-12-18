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
printf 'INCLUDE "sub/child #1.conf" # comment\r\nPACKAGES="extra,vim"\r\n' > config/index
printf '  INCLUDE "%s"\n' "$sample" > 'config/sub/child #1.conf'
# Capture the complete invocation and check that apply propagates noilpm's failure.
mkdir probe
cat > probe/noilpm <<'SH'
#!/bin/sh
printf '<%s>\n' "$@" >> calls
echo 'package manager failed' >&2
exit 17
SH
chmod +x probe/noilpm
status=0
PATH="$scratch/probe" "$bin" apply config/index > output 2> errors || status=$?
test "$status" -eq 17
grep -Fx 'package manager failed' errors >/dev/null
printf '<%s>\n' ensure nano vim extra > expected
cmp expected calls

reject() {
    if "$bin" "$@" > output 2> errors; then
        printf 'noilconf unexpectedly accepted: %s\n' "$*" >&2
        exit 1
    fi
    test -s errors
}
PATH="$scratch" reject apply "$sample"
grep -F 'running noilpm' errors >/dev/null

# Concurrent first use must publish just one snapshot and install each name once.
state="$NOILPM_ROOT/opt/noilpm"
test ! -e "$state"
"$bin" apply "$sample" > first &
pid=$!
"$bin" apply "$sample" > second
wait "$pid"
snapshot=$(readlink "$state/current")
test -d "$state/$snapshot"
test "$(find "$state" -type d -name 'snapshot.*' | wc -l)" -eq 1
for pkg in nano vim; do
    test "$(grep -hx "Installed $pkg 1" first second | wc -l)" -eq 1
    test "$(grep -hx "Already installed $pkg" first second | wc -l)" -eq 1
done
test "$("$installed/nano")" = nano
test "$("$installed/vim")" = vim
"$bin" apply "$sample" > repeated
test "$(readlink "$state/current")" = "$snapshot"
grep -Fx 'Already installed nano' repeated >/dev/null
grep -Fx 'Already installed vim' repeated >/dev/null
printf 'PACKAGES="extra, missing"\n' > unavailable
reject apply unavailable
grep -F missing errors >/dev/null
test ! -e "$installed/extra"
test ! -L "$installed/extra"
test "$(readlink "$state/current")" = "$snapshot"

# A configured snapshot remains usable offline. An unlisted package stays installed.
mv "$repository" offline
printf 'PACKAGES="vim"\nINCLUDE "sub/child #1.conf"\n' > config/index
printf 'PACKAGES="extra, vim"\n' > 'config/sub/child #1.conf'
"$bin" apply config/index > mixed
printf '%s\n' 'Already installed vim' 'Installed extra 1' > expected
cmp expected mixed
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
printf 'noilconf package integration checks passed.\n'
