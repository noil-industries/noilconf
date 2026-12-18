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
    printf 'Package tests require noilpm with ensure, plan and status on PATH.\n' >&2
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

# Preview and status must work without creating package state.
report() {
    local expected_status=$1 status=0
    shift
    "$bin" "$@" > output 2> errors || status=$?
    test "$status" -eq "$expected_status"
}
report 0 plan "$sample"
printf '%s\n' 'Install nano' 'Install vim' '2 to install, 0 installed, 0 unavailable' > expected
cmp expected output
report 3 status "$sample"
grep -Fx 'Missing nano' output >/dev/null
report 3 --quiet status "$sample"
test ! -s output
printf 'PACKAGES="nano, missing"\n' > partial
report 3 plan partial
grep -Fx 'Unavailable missing' output >/dev/null
report 3 plan --json partial
grep -Fx '{"packages":[{"name":"nano","state":"Install"},{"name":"missing","state":"Unavailable"}],"summary":{"installed":0,"install":1,"unavailable":1}}' output >/dev/null
report 3 plan -q partial
test ! -s output
printf 'PACKAGES=""\n' > empty
report 0 plan empty
grep -Fx '0 to install, 0 installed, 0 unavailable' output >/dev/null
report 0 status empty
report 0 --json status empty
grep -Fx '{"packages":[],"summary":{"installed":0,"missing":0,"unrequested":0}}' output >/dev/null
test ! -e "$NOILPM_ROOT/opt"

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
report 0 status "$sample"
grep -Fx '2 installed, 0 missing, 0 unrequested' output >/dev/null
report 0 status empty
grep -Fx 'Unrequested nano' output >/dev/null
grep -Fx 'Unrequested vim' output >/dev/null
report 0 --quiet apply "$sample"
test ! -s output
report 0 --verbose plan "$sample"
grep -Fx 'noilconf: running noilpm plan' errors >/dev/null
grep -Fx '0 to install, 2 installed, 0 unavailable' output >/dev/null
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
printf 'VERSION = 1\nPACKAGES = [\n    "extra", "vim",\n]\n' > 'config/sub/child #1.conf'
report 0 plan config/index
grep -Fx 'Install extra' output >/dev/null
report 3 status config/index
grep -Fx 'Missing extra' output >/dev/null
grep -Fx 'Unrequested nano' output >/dev/null
report 3 --json status config/index
grep -Fx '{"packages":[{"name":"vim","state":"Installed"},{"name":"extra","state":"Missing"},{"name":"nano","state":"Unrequested"}],"summary":{"installed":1,"missing":1,"unrequested":1}}' output >/dev/null
test ! -L "$installed/extra"
test "$(readlink "$state/current")" = "$snapshot"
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
report 0 plan additional
grep -Fx 'Installed nano' output >/dev/null
grep -Fx 'Install work' output >/dev/null
test ! -L "$installed/work"
"$bin" apply additional
test -x "$installed/work"

# Mixed requests stage system settings only after the package request succeeds.
mkdir -p "$NOILPM_ROOT/etc/noil"
saved="$NOILPM_ROOT/etc/noil/system.conf"
printf 'HOSTNAME="mixed"\nPACKAGES=["work","unknown"]\n' > combined
report 3 plan --json combined
grep -F '"configured":false' output >/dev/null
grep -F '"state":"Unavailable"' output >/dev/null
reject apply combined
test ! -e "$saved"
printf 'HOSTNAME="mixed"\nPACKAGES=["work"]\n' > combined
report 0 apply combined
grep -Fx 'HOSTNAME=mixed' "$saved" >/dev/null
report 0 status --json combined
grep -F '"configured":true' output >/dev/null
grep -F '"name":"work","state":"Installed"' output >/dev/null
report 0 apply additional
grep -Fx 'HOSTNAME=mixed' "$saved" >/dev/null

# Exercise the same name corpus through both CLIs in a separate package root.
export NOILPM_ROOT="$scratch/names"
repository="$NOILPM_ROOT/usr/share/noilpm/repository"
long=$(printf '%080d' 1)
for name in 0 a.b+c_d-9 "$long"; do
    mkdir -p "$repository/$name/files"
    printf '1\n' > "$repository/$name/revision"
    cp "$installed/nano" "$repository/$name/files/$name"
    printf 'PACKAGES="%s"\n' "$name" > names.conf
    test "$("$bin" check names.conf)" = "$name"
done
"$bin" apply names.conf > output
"$scratch/bin/noilpm" ensure 0 a.b+c_d-9 "$long" > output
for name in .bad +bad _bad -bad Upper a/b 'a b' 'a@b' "${long}0"; do
    printf 'PACKAGES="%s"\n' "$name" > names.conf
    reject check names.conf
    grep -F 'invalid package name' errors >/dev/null
    if "$scratch/bin/noilpm" ensure "$name" > output 2> errors; then
        printf 'noilpm accepted invalid name %s\n' "$name" >&2
        exit 1
    fi
    grep -F 'invalid package name' errors >/dev/null
done
printf 'noilconf package integration checks passed.\n'
