# Arch packages

| File | Package | Builds |
|---|---|---|
| `PKGBUILD` | `hyprconfig-git` | the latest commit of `main` |
| `release/PKGBUILD` | `hyprconfig` | a release, from its tag and with its checksum |

Both run the tests and package the app with its menu entry and its schemas. HyprConfig is not released,
so nothing here is published on the AUR yet, and the second one has nothing to build.

## The development version

Build it as your normal user, never as root:

```sh
cd packaging/arch
makepkg --syncdeps
```

To package your local checkout instead, committed changes only, point the source at it for one run:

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

## A release

After the tag `v<version>` is on GitHub, with the same version in `CMakeLists.txt`:

1. Set `pkgver` in `release/PKGBUILD`, and `pkgrel` back to 1.
2. Run `updpkgsums` in `release/` (from `pacman-contrib`). It downloads the release and writes its
   checksum. Until then the checksum is all zeros, so `makepkg` refuses to build.
3. Build it with `makepkg --syncdeps --cleanbuild`, install it and open the app.
4. Commit the two changes. Only then does it go to the AUR, with its `.SRCINFO`, and both maintainers
   agree on that first.

To try the package before there is a tag, put your own checkout where `makepkg` looks for the
download. Work on a copy, because this writes a checksum that no release has:

```sh
cp -r packaging/arch/release /tmp/hyprconfig-release
git archive --prefix=HyprConfig-0.1.0/ -o /tmp/hyprconfig-release/hyprconfig-0.1.0.tar.gz HEAD
cd /tmp/hyprconfig-release
updpkgsums
makepkg --syncdeps
```

The two files have the same `build()`, `check()` and `package()`, and the same dependencies, but for
`git`. A change to one of them goes into the other too.
