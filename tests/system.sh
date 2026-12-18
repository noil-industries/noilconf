#!/usr/bin/env bash
set -euo pipefail
bin=${1:?Pass the absolute path to noilconf}
project=$(cd "$(dirname "$0")/.." && pwd -P)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
export NOILPM_ROOT="$scratch/root"
dir=$NOILPM_ROOT/etc/noil
state=$dir/system.conf
mkdir -p "$dir" "$NOILPM_ROOT/usr/share/zoneinfo/Pacific" bin
printf 'TZif' > "$NOILPM_ROOT/usr/share/zoneinfo/Pacific/Auckland"
cat > bin/noilpm <<'PM'
#!/bin/sh
printf '%s\n' "$@" > called
exit 17
PM
chmod +x bin/noilpm
export PATH="$scratch/bin:$PATH"
expect() {
    local want=$1 code=0
    shift
    "$bin" "$@" >output 2>errors || code=$?
    if [[ $code != "$want" ]]; then
        cat errors >&2
        printf 'Unexpected exit %s for %s, expected %s\n' "$code" "$*" "$want" >&2
        exit 1
    fi
}
cp "$project/examples/system.conf" base
printf 'INCLUDE "base"\nENVIRONMENT = ["NOTE=one two # three", "LITERAL=$(touch injected)"]\n' > index
expect 0 check --json index
grep -F '"HOSTNAME":"noil-workstation"' output >/dev/null
grep -F '"USERS":["alex:developers"]' output >/dev/null
cp output expected
expect 0 fmt index
cp output formatted
expect 0 check --json formatted
cmp output expected
expect 0 plan index
expect 3 status index
test ! -e "$state"
expect 0 apply index
grep -Fx 'HOSTNAME=noil-workstation' "$state"
grep -Fx 'ENVIRONMENT=LITERAL=$(touch injected)' "$state"
grep -Fx 'ENVIRONMENT=NOTE=one two # three' "$state"
test ! -e injected
expect 0 status --json index
grep -F '"configured":true' output >/dev/null
expect 0 apply index
grep -Fx 'System settings unchanged' output
cp "$state" saved

for line in 'HOSTNAME = "bad host"' 'HOSTNAME = "x;reboot"' 'TIMEZONE = "../etc/passwd"' \
    'LOCALE = "bad/value"' 'KEYBOARD = "bogus"' 'INTERFACE = "lo"' 'NETWORK = "static"' \
    'NETWORK = "bootp"' 'GATEWAY = "10.0.0.1"' 'DNS = "bad"' 'ADDRESS = "127.0.0.1/33"' \
    'USERS = ["root"]' 'USERS = ["a:root"]' 'USERS = ["../name"]' 'USERS = ["a:absent"]' \
    'GROUPS = ["bad:group"]' 'ENVIRONMENT = ["bad"]' 'ENVIRONMENT = ["A=1","A=2"]' \
    'SERVICES = ["../rcS"]' 'HOSTNAME = ["oops"]' 'SERVICES = "network"'; do
    printf 'PACKAGES = ["nano"]\n%s\n' "$line" > invalid
    expect 1 apply invalid
    test -s errors
    cmp "$state" saved
done
printf 'HOSTNAME="one"\nHOSTNAME="two"\n' > invalid
expect 1 check invalid
printf 'TIMEZONE="Region/Missing"\nPACKAGES=["nano"]\n' > invalid
expect 1 apply invalid
test ! -e called
printf 'HOSTNAME="different"\nPACKAGES=["nano"]\n' > mixed
expect 17 apply mixed
grep -Fx ensure called
cmp "$state" saved
printf 'NETWORK="static"\nADDRESS="192.0.2.2/24"\nGATEWAY="192.0.2.1"\nDNS="192.0.2.53"\n' > fixed
expect 0 apply fixed
grep -Fx 'ADDRESS=192.0.2.2/24' "$state"
printf 'SERVICES=[]\nNETWORK="off"\n' > disabled
expect 0 apply disabled
grep -Fx 'SERVICES=' "$state"
mv "$state" original
ln -s "$scratch/saved" "$state"
expect 1 apply fixed
test -L "$state"
printf 'noilconf system settings checks passed.\n'
