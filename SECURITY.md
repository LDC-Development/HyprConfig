# Security policy

HyprConfig writes configuration that Hyprland executes as Lua, and later phases install
packages with root privileges. Security problems are taken seriously.

## Reporting a vulnerability

Please **do not open a public issue**. Use GitHub's private vulnerability reporting:
"Security" tab → "Report a vulnerability". Only the maintainers can read the report.

Include what you found, how to reproduce it, and which version or commit is affected.
We will confirm receipt and keep you updated while it is fixed.

## Scope

Especially interesting:

- Anything that makes HyprConfig write executable Lua from schema, data or user text.
- Escaping bugs in the Lua writer.
- A command in a file that HyprConfig wrote and that the user never saw and confirmed, or that they saw
  in another way than it is.
- Ways to make the privileged helper do something outside its fixed operations.
- Commands launched through a shell instead of an argument list.

A command that the user chose for a shortcut or for the start of Hyprland, and confirmed, is not a
security problem, whatever it does. Hyprland runs it as it runs a line that they wrote themselves.
