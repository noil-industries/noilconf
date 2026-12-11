# noilconf

The index is `/etc/noil/conf/index.conf`. To preview the packages it requests,
run `noilconf check` (or just `noilconf`). To install them, run `noilconf apply`
as root. Both commands accept an alternative file as their last argument.

```conf
# /etc/noil/conf/index.conf
PACKAGES = "nano, vim"
INCLUDE "profiles/work.conf"
```

```conf
# /etc/noil/conf/profiles/work.conf
PACKAGES = "noil-info"
```

Each directive occupies one line. Values use double quotes. Spaces, blank lines
and comments beginning with `#` outside a quoted value are allowed. Relative
include paths start in the directory of the including file. Absolute paths
also work. Includes can nest up to 64 files deep.

`PACKAGES` entries add to the list in file order. Duplicate names appear once.
An empty list is valid. Names follow noilpm's naming rules and must be available
in its active snapshot for a fresh installation. Run `noilpm list` to see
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
