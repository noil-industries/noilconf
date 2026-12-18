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
# Check nested diagnostics, including the final line without a newline.
printf '  INCLUDE "sub/middle"\n' > config/index
printf '# comment\n INCLUDE "last"\n' > config/sub/middle
printf '\nPACKAGES = "nano, bad name, vim"' > config/sub/last
reject apply config/index
grep -Fx "noilconf: config/sub/last:2:19: invalid package name 'bad name'" errors >/dev/null
grep -Fx '  included from config/sub/middle:2:2' errors >/dev/null
grep -Fx '  included from config/index:1:3' errors >/dev/null
rm config/sub/last
reject check config/index
grep -F 'config/sub/last:' errors >/dev/null
grep -F 'included from config/sub/middle:2:2' errors >/dev/null
printf 'PACKAGES="vim" extra\n' > bad
reject check bad
grep -F "bad:1:16: unexpected text after quoted value 'extra'" errors >/dev/null
printf '#abc\0ignored\n' > bad
reject check bad
grep -F 'bad:1:5: unexpected NUL byte' errors >/dev/null

# Exercise both sides of each limit, including repeated reads of the same file.
for ((i=1; i<64; i++)); do
    printf 'INCLUDE "%s"\n' "$((i+1))" > "$i"
done
printf 'PACKAGES="last"' > 64
test "$("$bin" check 1)" = last
printf 'INCLUDE "65"\n' > 64
touch 65
reject apply 1
grep -F 'nesting exceeds 64' errors >/dev/null

: > blank
awk 'BEGIN { for (i=1; i<1024; i++) print "INCLUDE \"blank\"" }' > many
"$bin" check many
printf 'INCLUDE "blank"\n' >> many
reject apply many
grep -F '1024 configuration files' errors >/dev/null

printf '#%65535s' '' > long
"$bin" check long
printf x >> long
reject apply long
grep -F 'long:1:65537: line exceeds' errors >/dev/null
for ((i=0; i<64; i++)); do printf '#%65534s\n' ''; done > large
"$bin" check large
printf '\n' >> large
reject apply large
grep -F 'exceeds 4 MiB' errors >/dev/null

awk 'BEGIN { for (i=1; i<=4096; i++) print "pkg" i }' > expected
awk '{ print "PACKAGES=\"" $1 "," $1 "\"" }' expected > names
"$bin" check names > actual
cmp expected actual
printf 'PACKAGES="overflow"\n' >> names
reject apply names
grep -F '4096 distinct packages' errors >/dev/null
test ! -e calls
printf 'noilconf parser and include checks passed.\n'

# Offline commands, output channels and argument errors.
expect_status() {
    local expected_status=$1 status=0
    shift
    "$bin" "$@" > output 2> errors || status=$?
    test "$status" -eq "$expected_status"
}
expect_status 0 --help
for word in check apply init plan status explain --verbose --quiet --version; do
    grep -F -- "$word" output >/dev/null
done
expect_status 0 --version
grep -E '^noilconf [0-9]+\.[0-9]+\.[0-9]+' output >/dev/null
expect_status 2 --verbose --quiet check "$sample"
test ! -s output && test -s errors
expect_status 2 explain
expect_status 2 explain ../bad
expect_status 2 init one two
expect_status 2 --unknown
expect_status 0 init starter
cp starter original
expect_status 1 init starter
cmp starter original
ln -s nonexistent symlink
expect_status 1 init symlink
test ! -e nonexistent
expect_status 0 check --quiet starter
test ! -s output
test ! -s errors
expect_status 1 --quiet check bad
test ! -s output
test -s errors
expect_status 0 -q init -- -starter
test ! -s output
expect_status 0 check -- -starter
printf '%s\n' nano vim > expected
cmp expected output
printf 'INCLUDE "sub/profile"\nPACKAGES="nano"\n' > config/index
printf '# test\nPACKAGES="vim, nano"\n' > config/sub/profile
expect_status 0 check -v config/index
printf '%s\n' vim nano > expected
cmp expected output
grep -F 'reading config/sub/profile' errors >/dev/null
expect_status 0 explain nano config/index
grep -Fx 'nano config/sub/profile:2:16' output >/dev/null
expect_status 3 explain other config/index
test ! -s output
grep -F 'not requested' errors >/dev/null
printf 'INVALID\n' >> config/index
expect_status 1 explain nano config/index
test ! -s output
test ! -e calls
printf 'noilconf offline command checks passed.\n'

# Mixed formats and profiles must keep their original order and locations.
mkdir profiles
printf 'PACKAGES="vim, nano"\n' > profiles/base.conf
cat > index.conf <<'CONF'
# Editors
 VERSION=1 # first
INCLUDE   "profiles/base.conf"
PACKAGES=[ "nano", "extra", # tools
  # command
 "noil-info"
] # done
INCLUDE_OPTIONAL "profiles/local.conf"
PACKAGES="   vim,extra "
PACKAGES=[]
CONF
printf '%s\n' vim nano extra noil-info > expected
"$bin" check index.conf > actual
cmp expected actual
expect_status 0 --json check index.conf
grep -Fx '{"version":1,"packages":["vim","nano","extra","noil-info"]}' output >/dev/null
expect_status 0 explain --json noil-info index.conf
grep -Fx '{"package":"noil-info","file":"index.conf","line":6,"column":3}' output >/dev/null
cp index.conf original
"$bin" fmt index.conf > formatted
cmp original index.conf
grep -Fx 'VERSION = 1 # first' formatted >/dev/null
grep -Fx '    "extra", # tools' formatted >/dev/null
grep -Fx '    # command' formatted >/dev/null
grep -Fx '] # done' formatted >/dev/null
grep -Fx 'INCLUDE_OPTIONAL "profiles/local.conf"' formatted >/dev/null
"$bin" fmt formatted > second
cmp formatted second
"$bin" check formatted > actual
cmp expected actual
printf 'VERSION=1\r\nPACKAGES=[\r\n"local",\r\n]' > profiles/local.conf
printf 'local\n' >> expected
"$bin" check formatted > actual
cmp expected actual
printf 'PACKAGES = ["bad name"]\n' > profiles/local.conf
reject fmt index.conf
test ! -s output
grep -F 'profiles/local.conf:1:14:' errors >/dev/null
reject apply index.conf
printf 'INCLUDE_OPTIONAL "../index.conf"\n' > profiles/local.conf
reject check index.conf
grep -F cycle errors >/dev/null
for line in 'VERSION=2' 'VERSION=10' 'VERSION="1"' 'VERSION=1 trailing' \
    'PACKAGES=[vim]' 'PACKAGES=["vim" "nano"]' 'PACKAGES=[,]' \
    'PACKAGES=["vim",,]' 'PACKAGES=["a,b"]' 'PACKAGES=[""]' \
    'PACKAGES=["vim"' 'PACKAGES=[] extra' 'INCLUDE_OPTIONAL ""' \
    'INCLUDE_OPTIONAL "profiles"'; do
    printf '%s\n' "$line" > invalid
    reject apply invalid
    reject fmt invalid
    test ! -s output
done
printf 'VERSION=1\nVERSION=1\n' > invalid
reject check invalid
printf 'PACKAGES=[]\nVERSION=1\n' > invalid
reject check invalid
expect_status 2 --json apply index.conf
expect_status 2 --json fmt index.conf
expect_status 2 --json init new
test ! -e new
printf 'PACKAGES="a"#%65523s\n' '' > wide
"$bin" check wide >/dev/null
reject fmt wide
grep -F 'formatted line exceeds' errors >/dev/null
test ! -s output
test ! -e calls
printf 'noilconf arrays, profiles, formatting and JSON checks passed.\n'
