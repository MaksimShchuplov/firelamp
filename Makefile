# Single entry point for every native test suite (no hardware needed).
# CI runs the same suites as separate steps for clearer failure attribution.
.PHONY: test mutants lint sanitize
test:
	$(MAKE) -C test/native
	node test/test_ui.js
	node --test 'test/ui/*.test.js'
	python3 -m pytest test/ -q

# eslint (ui/js as one classic-script scope, tests as node) and ruff; CI pins the versions.
ESLINT ?= eslint
RUFF   ?= ruff
lint:
	$(ESLINT) .
	$(RUFF) check .

# C++ unit tests again under ASan/UBSan (slower, needs a sanitizer-capable g++/clang).
sanitize:
	$(MAKE) -C test/native sanitize

# Re-introduces every bug already fixed in the UI poll/slider/OTA/preset paths
# plus the hunted regressions, and requires test/ui/*.test.js to fail on each (~2.5 min; run in CI).
mutants:
	node test/ui_mutants.js
