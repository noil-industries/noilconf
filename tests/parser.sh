#!/usr/bin/env bash
set -euo pipefail
bin=${1:?Pass the path to noilconf}
project=$(cd "$(dirname "$0")/.." && pwd -P)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
mkdir -p config/sub
export NOILPM_ROOT="$scratch/root"
# Detect any package manager invocation during validation or empty apply.
mkdir probe
cat > probe/noilpm <<'SH'
#!/bin/sh
echo unexpected > calls
exit 1
SH
chmod +x probe/noilpm
export PATH="$scratch/probe:$PATH"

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
test ! -e calls
printf 'noilconf parser and include checks passed.\n'
