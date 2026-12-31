# Contributing to HyprConfig

> [!NOTE]
> **We don't take outside contributions yet.** The base is still changing a lot, so for now only the
> two maintainers can open issues and pull requests. Security reports are the exception: see
> [Security](#security).

Thanks for your interest! These rules keep the project safe and easy to review. The maintainers
already follow them, and they will be the same for everyone once contributions open.

## Before you start

- Read [CLAUDE.md](CLAUDE.md). It holds the architecture and the security rules, and Claude
  Code follows it automatically if you use it.
- Open an issue first for anything bigger than a small fix, so we can agree on the approach.

## Who reviews what

Each area of the project has an owner, listed in [docs/team.md](docs/team.md). GitHub requests the
owner's review by itself. The maintainers request each other's review by hand, because GitHub never
asks the author, who is often the only owner of the files.

## Pull Requests

- Branch from `main`, one topic per PR.
- Describe what changed and why. Add a screenshot or GIF for UI changes.
- The project must build without warnings, and CI must pass.

## Updating a schema (easiest contribution)

When a shell or Hyprland adds, renames or removes an option:

1. Edit the matching file in `schemas/<target>/`.
2. Fill in type, default, limits and a short description.
3. Mention the upstream version or commit where the change happened.

Schemas are **data only**. A PR that puts Lua, shell commands or anything executable in a
schema will be closed.

## Security

If you find a security problem, do not open a public issue. Report it in private, as
[SECURITY.md](SECURITY.md) explains.
