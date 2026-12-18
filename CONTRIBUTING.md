# Contributing to HyprConfig

Thanks for helping! A few rules keep the project safe and easy to review.

## Before you start

- Read [CLAUDE.md](CLAUDE.md). It holds the architecture and the security rules, and Claude
  Code follows it automatically if you use it.
- Open an issue first for anything bigger than a small fix, so we can agree on the approach.

## Who reviews what

Each area of the project has an owner, listed in [docs/team.md](docs/team.md). When you open
a PR, request the owner's review by hand: while the repository is private, GitHub does not
request it automatically.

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

If you find a security problem, do not open a public issue. Contact the maintainers
privately through GitHub.
