# noilconf

Configure NOIL-OS packages in `/etc/noil/conf/index.conf`.

```conf
PACKAGES = "nano, vim"
# INCLUDE "work.conf"
```

Run `noilconf check` to preview the complete package list. Run `noilconf apply`
as root to install missing packages. Applying a configuration requires a
`noilpm` binary that supports `noilpm ensure` on your `PATH`.

## Build from a standalone clone

Use Make and a C99 compiler to build the executable and check the example.

```sh
make OUTPUT=build
./build/noilconf check tests/etc/noil/conf/index.conf
```

Run `make OUTPUT=build check` with a compatible `noilpm` on your `PATH` to
exercise package installation in a temporary directory. See the
[configuration guide](docs/README.md) for syntax and include examples.
