# noilconf

The index is `/etc/noil/conf/index.conf`. To preview the packages it requests,
run `noilconf check` (or just `noilconf`). To install them, run `noilconf apply`
as root. Each command below accepts a file as its last argument.

## Commands

| Command | Behavior |
| --- | --- |
| `noilconf init [FILE]` | Create a starter file with Nano and Vim. The parent directory must exist. Existing files and symlinks are left alone. |
| `noilconf check [FILE]` | Validate offline and print the requested packages and system settings. |
| `noilconf fmt [FILE]` | Validate the full configuration and print the formatted source of the selected file. |
| `noilconf explain NAME [FILE]` | Print the first request as `NAME path:line:column` after validating all includes. |
| `noilconf plan [FILE]` | Preview package availability and changes to saved settings. |
| `noilconf apply [FILE]` | Install missing packages using `noilpm ensure` and save declared settings. |
| `noilconf status [FILE]` | Compare packages and saved settings with the request. |

`plan` and `status` query noilpm without creating a snapshot or changing packages.
The plan uses the active snapshot or the bundled repository. It describes
availability at query time. Apply checks again before installing anything.
Status needs no repository. Unrequested packages are informational and remain
installed.

Use `-v` or `--verbose` to trace reads and actions on standard error. Use
`-q` or `--quiet` to suppress standard output while keeping diagnostics.
Choose one mode. Use `--` before a filename beginning with a dash.

| Exit code | Meaning |
| --- | --- |
| 0 | Success. A plan can include pending installations. |
| 1 | Configuration, file or execution error. |
| 2 | Invalid command or arguments. |
| 3 | Plan found unavailable packages, status found missing requests or differing settings, or explain found no request. |

Commands delegated to noilpm preserve its exit status. For example,
`noilconf status --quiet` returns 3 when requested packages are missing.

## JSON output

Use `--json` with `check`, `explain`, `plan` or `status`. The last two require a
noilpm build with JSON support. Diagnostics and verbose messages stay on
standard error. Exit codes are unchanged. A plan or status report with exit
code 3 still contains JSON. An unsuccessful explanation has no output on
standard output. Combining `--quiet` and `--json` is a usage error.

`noilconf check --json` reports the configuration version and ordered names.

```json
{"version":1,"packages":["nano","vim"]}
```

`explain` returns `package`, `file`, `line` and `column`. Package reports
contain a `packages` array of objects with `name` and `state` plus a `summary`
with counts. Plan states are `Install`, `Installed` and `Unavailable`. Status
states are `Installed`, `Missing` and `Unrequested`.

When system settings are present, `check --json` adds a `system` object.
`plan --json` and `status --json` return `system`, a `configured` flag for
the saved settings and, for mixed requests, a nested `packageReport`.

## System settings

Use the [system example](../examples/system.conf) as a starting point.
System settings use the same includes, arrays and comments as packages.
Repeated list entries are combined in order. Conflicting scalar assignments,
environment values or primary groups are errors. Arrays accept up to 128
distinct values each.

```conf
HOSTNAME = "noil-workstation"
TIMEZONE = "Pacific/Auckland"
LOCALE = "en_NZ.UTF-8"
KEYBOARD = "us"
SERVICES = ["network", "syslog"]
NETWORK = "dhcp"
INTERFACE = "eth0"
GROUPS = ["developers"]
USERS = ["alex:developers"]
ENVIRONMENT = ["EDITOR=vim", "PAGER=less"]
```

| Setting | Behavior |
| --- | --- |
| `HOSTNAME` | Set the kernel hostname on apply and boot. The default is `noil`. |
| `TIMEZONE` | Select a zone from the target's `/usr/share/zoneinfo` and link `/etc/localtime`. Use `Etc/UTC` to return to UTC. |
| `LOCALE` | Export `LANG` at the next login. Translation coverage depends on musl and the application. |
| `KEYBOARD` | Load a console keymap and select the layout for new `noil-x11` sessions. Supported layouts are `us`, `gb`, `de`, `fr`, `es` and `it`. |
| `SERVICES` | Select boot services from `network`, `syslog` and `cron`. Omitting this key enables networking alone. An empty list disables all three. Loopback stays up. |
| `NETWORK` | Choose `dhcp` (default), `static` or `off` on one wired `INTERFACE` (default `eth0`). Network and service changes take effect at boot. |
| `GROUPS` and `USERS` | Create missing groups and password-locked users. Use `name` for the default `users` group or `name:group` for a declared primary group. Existing accounts, memberships and passwords are preserved. Set a password with `passwd NAME` when needed. |
| `ENVIRONMENT` | Export literal `NAME=value` entries for login shells. Start names with an uppercase letter and use uppercase letters, digits and underscores. Use the dedicated settings for `LANG` and `TZ`. These values are public. Keep secrets out of configuration. |

For static IPv4 networking, replace the DHCP settings with values appropriate
for your network. The address and prefix are required. Gateway and DNS are optional.

```conf
NETWORK = "static"
INTERFACE = "eth0"
ADDRESS = "192.0.2.10/24"
GATEWAY = "192.0.2.1"
DNS = "192.0.2.53"
```

Use `check` for offline syntax checks. On the guest, run `plan` and then
`apply` as root. A configuration with any system directive replaces the
managed record in `/etc/noil/system.conf`. Package-only requests leave it
alone. The file is published after successful package installation.
Activation runs afterward. An activation failure can leave saved changes in
place. Correct the error and rerun `apply`. Status compares the saved record,
so a match does not establish that running services have restarted.

For staging, set `NOILPM_ROOT` to an existing guest tree containing
`etc/noil/` and the requested zone files. Apply saves settings there for
the next boot without activating them on the build host. Live media loses
changes at shutdown. To use boot settings on live media, stage them in the
image before booting.

## Configuration and profiles

```conf
# /etc/noil/conf/index.conf
VERSION = 1
PACKAGES = [
    "nano", # Editor
    "vim",
]
INCLUDE "profiles/work.conf"
INCLUDE_OPTIONAL "profiles/local.conf"
```

```conf
# /etc/noil/conf/profiles/work.conf
PACKAGES = "noil-info"
```

Each file defaults to format version 1. An explicit `VERSION = 1` must be
the first directive in that file. Other versions and repeated declarations
are rejected. Both the original quoted list and an array of double-quoted
names are valid. Arrays may span lines and allow a final comma. Use `[]`
for an empty array. Outside quotes, `#` starts a comment.

Keep reusable files under `profiles/` next to the index. Include them in
the order you want their packages added. There is no automatic directory
scan. Relative paths start in the directory of the including file. Absolute
paths also work. Includes can nest up to 64 files deep. `INCLUDE_OPTIONAL`
skips a missing path only. Permission errors, cycles and syntax errors still
stop the command. See the [working example](../examples/index.conf).

`noilconf fmt index.conf > index.formatted.conf` creates a separate copy.
Use a different output filename because the shell truncates a redirected
file before running the command. The formatter retains comments, duplicate
requests and include directives. It formats arrays one item per line and
keeps legacy strings in their original syntax. Included files stay untouched.

Diagnostics count lines and byte columns starting at one. A tab counts as
one byte. For errors in included files, each `included from` line points to
the parent directive. For example, `PACKAGES="vim, bad name"` reports
`invalid package name 'bad name'` at column 16.

One run accepts up to 4 MiB of input across 1,024 file reads, including the
index. Reading the same file twice counts twice. A line may contain up to
65,536 bytes before the newline. The combined list may contain up to 4,096
distinct packages. Exceeding a limit stops parsing before noilpm runs.

`PACKAGES` entries add to the list in file order. Duplicate names appear once.
An empty list is valid. Names contain 1 to 80 ASCII characters and start with
a lowercase letter or digit. Later characters may also include `.`, `+`, `_`
and `-`. New installations require packages available in the selected
repository. Run `noilpm list` to see
available packages. The first apply uses the bundled repository if there is no
active snapshot. To select a local repository, run `noilpm update DIRECTORY`.

`apply` checks all configuration files before invoking noilpm. It skips
installed packages and checks that every missing package is available before
installing any of them. You can repeat an interrupted apply. To remove or
upgrade an installed package, use `noilpm uninstall NAME` or `noilpm upgrade NAME`.

Run these commands from the NOIL-OS distribution root to build and preview the example.

```sh
make noilconf
build/host-utils/noilconf check noilconf/tests/etc/noil/conf/index.conf
make -C noilconf check
```
