# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Git workflow

Always commit and push directly to `main`. Do not create feature branches unless explicitly asked.

## Saying "I don't know"

The owner explicitly allows, and prefers, "I don't know" (in Russian: «не знаю»)
over a confident guess. You are not required to answer what you are not sure of.

- Say plainly when you don't know or are unsure: a hardware behaviour, a library
  internal, what the lamp will actually show, a number. Do not present a guess
  in the tone of a fact.
- Mark how each claim is known: **checked** (you read the code or ran it),
  **estimated** (a model or an assumption; name it), or **unknown**. Never turn
  an estimate into a fact by rounding off its caveat.
- Say what would settle it: the file to read, the test to run, or the
  measurement on the lamp (`/debug`, `/log`) that only the owner can take.
- A partial answer ("this part I checked, this part I don't know") beats a
  complete-sounding one. Pass subagents' uncertainty through to the owner
  instead of hardening it in the summary.
- This is not a reason to skip work: if reading a file or running a test would
  answer the question, do that instead of saying "I don't know".

## Choosing models for subagents

The owner has authorised this: pick the model and reasoning effort for each
subagent or workflow stage yourself, matched to how hard that piece of work is.
Do not ask first. Rough guide:

- **haiku**, low effort: mechanical, fully specified work. Searches, listing
  call sites, applying a known edit across files, pulling facts from CI logs,
  doc-consistency sweeps.
- **sonnet**, medium effort: routine work with clear acceptance criteria.
  Tests written to a spec, small bug fixes, UI text and layout tweaks.
- **The most capable model available (opus / fable)**, high effort: open-ended
  or risky work. Cross-core concurrency and memory ordering; OTA, boot, flash
  and NVS paths; anything that changes how the lamp looks; design decisions;
  adversarially verifying findings.
- `max` effort only when the owner asks for it.

When the choice mattered, mention it in one line in the report. This rule covers
model and effort selection only. It does not by itself authorise large
multi-agent fan-outs; ask before running one at scale.

@ARCHITECTURE.md
@CODING.md
