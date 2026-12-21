# Arch package

`PKGBUILD` builds the latest commit of `main` as `hyprconfig-git`, runs the tests and packages
the app with its menu entry. HyprConfig is not released, so nothing here is published on the AUR
yet.

Build it as your normal user, never as root:

```sh
cd packaging/arch
makepkg --syncdeps
```

While the repository is private, `git` needs access to it (for example after
`gh auth setup-git`). To package your local checkout instead, committed changes only, point the
source at it for one run:

```sh
checkout=$(git rev-parse --show-toplevel)
GIT_CONFIG_COUNT=1 \
GIT_CONFIG_KEY_0="url.file://$checkout.insteadOf" \
GIT_CONFIG_VALUE_0=https://github.com/LDC-Development/HyprConfig.git \
makepkg --syncdeps
```

`makepkg` keeps its own clone of the source in `packaging/arch/hyprconfig`. Delete that folder
when you switch between the two ways. It also writes the version it built into `pkgver` in the
`PKGBUILD`: do not commit that change.

Install the result with `sudo pacman -U hyprconfig-git-*.pkg.tar.zst`.

Before the first release: add a `hyprconfig` package that builds a tagged version with a
checksum, and check the license identifier (`GPL-3.0-only` here, from the `LICENSE` file).
