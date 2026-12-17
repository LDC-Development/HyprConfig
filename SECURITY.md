# Security policy

HyprConfig writes configuration that Hyprland executes as Lua, and later phases install
packages with root privileges. Security problems are taken seriously.

## Reporting a vulnerability

Please **do not open a public issue**. Use GitHub's private vulnerability reporting
("Security" tab → "Report a vulnerability") or contact the maintainers privately on GitHub:
@nullzeiger507, @Cmos1155.

Include what you found, how to reproduce it, and which version or commit is affected.
We will confirm receipt and keep you updated while it is fixed.

## Scope

Especially interesting:

- Anything that makes HyprConfig write executable Lua from schema, data or user text.
- Escaping bugs in the Lua writer.
- Ways to make the privileged helper do something outside its fixed operations.
- Commands launched through a shell instead of an argument list.
