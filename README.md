WSH Shell
=========

A small Unix shell implemented in C. It supports interactive and batch modes, simple built in commands(such as alias, unalias, which, path, cd, history, exit), aliases, command history, and Unix pipelines.

Relevant files
-------------------------------------
- `wsh.c`         — main shell implementation (parsing, execution, pipeline handling, built-ins)
- `wsh.h`         — public headers
- `dynamic_array.c` / `dynamic_array.h` — simple dynamic array used for history
- `hash_map.c` / `hash_map.h` — simple hash map used for aliases
- `utils.c` / `utils.h` — helper utilities
- `Makefile`      — build rules
- `build/`        — build outputs (debug/release folders)

Quick features
--------------
- Interactive and batch modes
- Built-in commands: `exit`, `alias`, `unalias`, `which`, `path`, `cd`, `history`
- Alias expansion (simple token replacement)
- Command history (stored in a dynamic array)
- Pipelines using `|` (multiple stages)
- Executes external programs found via `PATH` or by absolute/relative path
