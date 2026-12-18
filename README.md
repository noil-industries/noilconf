# noilconf

Configure NOIL-OS packages in `/etc/noil/conf/index.conf`.

```conf
VERSION = 1
PACKAGES = [
    "nano",
    "vim",
]
INCLUDE_OPTIONAL "profiles/local.conf"
```

Run `noilconf check` to list requests and `noilconf explain vim` to locate
the first request for Vim. Use `noilconf init FILE` to create a starter file.
Existing `PACKAGES = "nano, vim"` files still work. See the
[profile example](examples/index.conf) for a split configuration.
Run `noilconf fmt FILE` to print formatted source or `noilconf check --json FILE`
to print the combined package list as JSON.

Preview installations with `noilconf plan`, run `noilconf apply` as root, then
verify the result with `noilconf status`. These commands require `noilpm` on
your `PATH` with the corresponding `plan`, `ensure` and `status` commands.
See `noilconf --help` for options and `noilconf --version` for the version.

## System settings

On NOIL-OS you can also configure the hostname, timezone, locale, keyboard,
network, startup services, accounts and login environment. Review the
[system example](examples/system.conf) and the [activation rules](docs/README.md#system-settings)
before applying. A file containing only packages leaves system settings alone.

## Build from a standalone clone

Use Make and a C99 compiler to build the executable and check the example.

```sh
make OUTPUT=build
./build/noilconf check tests/etc/noil/conf/index.conf
```

Run `make OUTPUT=build check-parser` to test parsing and includes without
installing or building noilpm. Run `make OUTPUT=build check-integration` to
test package installation in a temporary directory. The integration tests
build the sibling noilpm source when present or use a compatible `noilpm`
on your `PATH`. Run `make OUTPUT=build check-system` to test system settings
in a temporary root and `make OUTPUT=build check` for all suites. See the
[configuration guide](docs/README.md) for syntax and include examples.
