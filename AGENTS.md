# FireLamp — AI agent instructions

This file is a pointer so that every coding agent reads the same instructions.
Nothing here is a copy; each fact has one home.

1. Read `CLAUDE.md` first. Its rules apply to every agent, not only Claude: git
   workflow, saying "I don't know", build and test commands, file routing, the
   never-break invariants (cross-core rules, the look and `ROADMAP.md`
   *Rejected*, the fire's per-frame timing, generated `src/page.h`), code style,
   and the test, pin and mutant policy. Its section on choosing subagent models
   is Claude-specific.
2. Before you touch an area, read its file in `.claude/rules/` (Claude Code
   loads these automatically; other agents must open them). The `paths:` list at
   the top of each says which source files it covers; `ARCHITECTURE.md` has the
   index and the per-file project map.
3. Read only the files the task needs. Never load all source files.
