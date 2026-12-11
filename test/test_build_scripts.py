"""
Tests for build_page.py pre-build script.

Run with:  pytest test/ -v
"""
import os
import re
import pathlib
import pytest
import tempfile

_HERE = pathlib.Path(__file__).parent
_BP   = _HERE.parent / "build_page.py"


# ---------------------------------------------------------------------------
# Load minify_css / minify_js directly from build_page.py.
# Import("env") is a SCons builtin injected at runtime; mock it as a no-op.
# The final `build_page(None, None, env)` call raises NameError because `env`
# is never set by the no-op — catch it and use the already-defined functions.
# ---------------------------------------------------------------------------
def _load_build_page():
    ns = {"Import": lambda *a: None, "re": re, "os": os}
    src = _BP.read_text(encoding="utf-8")
    try:
        exec(compile(src, str(_BP), "exec"), ns)  # noqa: S102
    except NameError:
        pass  # `env` is undefined at the last bare call — expected
    return ns


_bp        = _load_build_page()
minify_css = _bp["minify_css"]
minify_js  = _bp["minify_js"]


# ===========================================================================
# CSS minifier
# ===========================================================================

class TestMinifyCss:
    def test_strips_block_comment(self):
        assert minify_css("a { /* comment */ color: red; }") == "a{color:red;}"

    def test_strips_multiline_comment(self):
        result = minify_css("/* multi\nline */\na { color: red; }")
        assert "multi" not in result
        assert "a{color:red;}" == result

    def test_collapses_whitespace(self):
        assert minify_css("a   {   color:   red;   }") == "a{color:red;}"

    def test_removes_colon_space(self):
        result = minify_css("a { color: red; font-size: 12px; }")
        assert "color:red" in result
        assert "font-size:12px" in result

    def test_removes_spaces_around_braces_and_semicolons(self):
        result = minify_css("a { b: 1; } c { d: 2; }")
        assert " {" not in result
        assert "{ " not in result

    def test_empty_input(self):
        assert minify_css("") == ""

    def test_preserves_string_content_value(self):
        # A string value with spaces should not lose its content
        result = minify_css('.x { content: "hello world"; }')
        assert "hello world" in result


# ===========================================================================
# JS minifier
# ===========================================================================

class TestMinifyJs:
    def test_strips_block_comment(self):
        assert minify_js("/* block */ var x = 1;") == "var x = 1;"

    def test_strips_line_comment(self):
        result = minify_js("var x = 1; // comment\nvar y = 2;")
        assert "comment" not in result
        assert "var x = 1;" in result
        assert "var y = 2;" in result

    def test_strips_comment_only_line(self):
        assert minify_js("// entire line\n") == ""

    def test_preserves_double_quoted_string_with_comment_syntax(self):
        s = 'var s = "// not a comment /* also not */";'
        assert minify_js(s) == s.strip()

    def test_preserves_single_quoted_string_with_comment_syntax(self):
        s = "var s = '// not a comment';"
        assert minify_js(s) == s.strip()

    def test_preserves_template_literal_with_comment_syntax(self):
        s = "var s = `/* keep ${x} */`;"
        assert minify_js(s) == s.strip()

    def test_preserves_escaped_quote_in_double_quoted_string(self):
        s = r'var s = "say \"hi\"";'
        assert minify_js(s) == s.strip()

    def test_preserves_escaped_quote_in_single_quoted_string(self):
        s = r"var s = 'it\'s fine';"
        assert minify_js(s) == s.strip()

    def test_preserves_backslash_in_string(self):
        s = r'var p = "C:\\Users\\";'
        assert minify_js(s) == s.strip()

    def test_collapses_multiple_lines(self):
        src = "var x = 1;\nvar y = 2;\nvar z = 3;"
        result = minify_js(src)
        assert "\n" not in result
        assert "var x = 1;" in result

    def test_empty_input(self):
        assert minify_js("") == ""

    def test_block_comment_without_terminator_does_not_crash(self):
        # Unterminated block comment: consume to EOF, no crash
        result = minify_js("/* unterminated")
        assert result == ""


# ===========================================================================
# HTML placeholder replacement — build_page.inline_assets(), the function the
# build runs (the lambda fix)
# ===========================================================================

inline_assets = _bp["inline_assets"]


def _replace(css: str, js: str, html: str) -> str:
    return inline_assets(html, css, js)


class TestHtmlReplacement:
    def test_single_link_replaced_by_style_tag(self):
        html = '<link rel=stylesheet href=css/base.css>\n<p>hi</p>'
        result = _replace("body{}", "", html)
        assert "<link" not in result
        assert "<style>body{}</style>" in result

    def test_multiple_links_collapsed_into_one_style_tag(self):
        html = (
            '<link rel=stylesheet href=css/a.css>\n'
            '<link rel=stylesheet href=css/b.css>\n'
        )
        result = _replace("combined", "", html)
        assert result.count("<style>") == 1
        assert "<link" not in result

    def test_single_script_replaced_by_inline_script(self):
        html = '<p></p>\n<script src=js/main.js></script>\n'
        result = _replace("", "var x=1;", html)
        assert '<script src=' not in result
        assert '<script>var x=1;</script>' in result

    def test_multiple_scripts_collapsed_into_one(self):
        html = (
            '<script src=js/a.js></script>\n'
            '<script src=js/b.js></script>\n'
        )
        result = _replace("", "combined", html)
        assert result.count("<script>") == 1
        assert '<script src=' not in result

    def test_other_html_content_is_preserved(self):
        html = (
            '<link rel=stylesheet href=css/base.css>\n'
            '<h1>Hello</h1>\n'
            '<script src=js/main.js></script>\n'
        )
        result = _replace("css", "js", html)
        assert "<h1>Hello</h1>" in result

    def test_backslash_digit_in_css_not_treated_as_group_reference(self):
        """
        Regression: CSS like content:'\\1bullet' must survive re.sub verbatim.
        Without the lambda fix, \\1 in the replacement string is interpreted as
        a back-reference to capture group 1 and the link tag is substituted in.
        """
        css = r"a::before{content:'\1bullet'}"
        html = '<link rel=stylesheet href=css/base.css>\n'
        result = _replace(css, "", html)
        assert r"\1" in result, "Backslash-digit was corrupted by group-reference substitution"
        assert "<link" not in result

    def test_backslash_digit_in_js_not_treated_as_group_reference(self):
        js = r"var re=/\d+/g;"
        html = '<script src=js/main.js></script>\n'
        result = _replace("", js, html)
        assert r"\d" in result
        assert "<script src=" not in result

    def test_direct_string_repl_corrupts_backslash_group_ref(self):
        """
        Demonstrate the bug that the lambda fix prevents: without lambda the
        CSS \\1 token is expanded to the content of capture group 1.
        """
        css = r"content:'\1bullet'"
        html = '<link rel=stylesheet href=css/base.css>\n'
        # Direct (buggy) replacement — \1 in repl string → group 1 content
        result_buggy = re.sub(
            r'(<link rel=stylesheet href=css/[^>]+>\n?)+',
            "<style>" + css + "</style>",
            html, count=1,
        )
        # The link element itself was substituted for \1 — CSS is corrupted
        assert "<link" in result_buggy, (
            "Expected \\1 to be replaced by group 1 (the link tag) "
            "in the unfixed code path"
        )


# ===========================================================================
# Source-level guards — protect the fixes from silent regression
# ===========================================================================

class TestBuildPageSource:
    def test_uses_lambda_for_css_re_sub(self):
        src = _BP.read_text(encoding="utf-8")
        assert 'lambda m: "<style>"' in src, (
            "build_page.py must use 'lambda m:' for the CSS re.sub replacement "
            "to prevent CSS backslash sequences from being treated as group references"
        )

    def test_uses_lambda_for_js_re_sub(self):
        src = _BP.read_text(encoding="utf-8")
        assert 'lambda m: "<script>"' in src, (
            "build_page.py must use 'lambda m:' for the JS re.sub replacement "
            "to prevent JS backslash sequences from being treated as group references"
        )

    def test_flpg_sentinel_guard_present(self):
        src = _BP.read_text(encoding="utf-8")
        assert ')FLPG' in src and 'ValueError' in src, (
            "build_page.py must guard against content containing the ')FLPG' raw-string "
            "delimiter and raise ValueError if found"
        )


# ===========================================================================
# File-list coverage — a UI file that exists on disk but is missing from
# JS_FILES/CSS_FILES is silently dropped from the PROGMEM blob: the orphan
# <script src=...> tag is swallowed by the run-collapsing re.sub, src/page.h
# is gitignored, and the build prints "unchanged". This shipped once already
# (ui/js/mqtt.js absent from the blob for several commits).
# Compare sorted() only — JS_FILES order is load-order-significant.
# ===========================================================================

class TestUiFileListCoverage:
    def test_file_lists_cover_ui_dir(self):
        ui = _HERE.parent / "ui"
        for key, sub, ext in (("JS_FILES", "js", ".js"), ("CSS_FILES", "css", ".css")):
            on_disk = sorted(p.name for p in (ui / sub).glob("*" + ext))
            listed = sorted(os.path.basename(p) for p in _bp[key])
            assert listed == on_disk, "%s: %r vs on-disk %r" % (key, listed, on_disk)

    def test_index_html_tags_match_file_lists(self):
        html = (_HERE.parent / "ui" / "index.html").read_text(encoding="utf-8")
        assert sorted(re.findall(r"<script src=(js/[^>]+)></script>", html)) == sorted(_bp["JS_FILES"])
        assert sorted(re.findall(r"<link rel=stylesheet href=(css/[^>]+)>", html)) == sorted(_bp["CSS_FILES"])


# ===========================================================================
# End to end: build_page() on a copy of ui/ writes a page.h whose blobs are
# the real minified assets, and refuses content that would end the raw string.
# ===========================================================================

def _build_in(tmp, mutate=None):
    import shutil
    root = pathlib.Path(tmp)
    shutil.copytree(_HERE.parent / "ui", root / "ui")
    (root / "src").mkdir()
    if mutate:
        mutate(root)
    _bp["build_page"](None, None, {"PROJECT_DIR": str(root)})
    return (root / "src" / "page.h").read_text(encoding="utf-8")


class TestBuildPageEndToEnd:
    def test_page_h_holds_inlined_minified_assets(self, tmp_path):
        page = _build_in(tmp_path)
        assert page.count('R"FLPG(') == 2
        assert "static const char PAGE[] PROGMEM" in page
        assert "static const char MANIFEST_JSON[] PROGMEM" in page
        assert "<script src=" not in page and "<link rel=stylesheet" not in page
        ui = _HERE.parent / "ui"
        js = minify_js("".join((ui / p).read_text(encoding="utf-8") for p in _bp["JS_FILES"]))
        css = minify_css("".join((ui / p).read_text(encoding="utf-8") for p in _bp["CSS_FILES"]))
        assert "<script>" + js + "</script>" in page
        assert "<style>" + css + "</style>" in page

    def test_raw_string_sentinel_in_ui_source_is_refused(self, tmp_path):
        def plant(root):
            f = root / "ui" / "js" / "poll.js"
            f.write_text(f.read_text(encoding="utf-8") + "\nvar s=')FLPG';\n", encoding="utf-8")
        with pytest.raises(ValueError, match="FLPG"):
            _build_in(tmp_path, plant)


# ===========================================================================
# Minifier safety. minify_js()/minify_css() are deliberately simple: minify_js
# knows strings and comments but not regex literals, and joins lines with a
# space; minify_css collapses whitespace everywhere. These checks run the real
# minifiers on the real ui/ sources and fail if the sources use a construct the
# minifiers would change the meaning of. They do not change the minifiers.
# ===========================================================================

_PUNCT = sorted("""
>>>= ... === !== **= <<= >>= >>> && || ?? ?. ++ -- += -= *= /= %= &= |= ^= == != <= >= => << >> **
{ } ( ) [ ] ; , < > + - * / % & | ^ ! ~ ? : = . @ #
""".split(), key=len, reverse=True)
_REGEX_AFTER_KEYWORD = {"return", "typeof", "case", "do", "else", "in", "instanceof",
                        "new", "void", "delete", "throw", "yield", "await"}
_RESTRICTED = {"return", "break", "continue", "throw", "yield"}


def _js_tokens(src):
    """A small JS lexer for the checks below: (kind, text, newline_before) per
    token, comments dropped. Kinds: id, num, str, regex, punct."""
    toks, i, n, nl = [], 0, len(src), False
    while i < n:
        c = src[i]
        if c in " \t\r\f\v\u00a0\ufeff":
            i += 1
        elif c == "\n":
            nl = True; i += 1
        elif src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2)
            assert j >= 0, "unterminated block comment at %d" % i
            nl = nl or "\n" in src[i:j]
            i = j + 2
        elif c in "'\"`":
            j = i + 1
            while j < n and src[j] != c:
                if src[j] == "\\":
                    j += 1
                elif c != "`" and src[j] == "\n":
                    raise AssertionError("unterminated string at %d" % i)
                elif c == "`" and src.startswith("${", j):
                    raise AssertionError("template substitution at %d: extend _js_tokens before using it" % j)
                j += 1
            toks.append(("str", src[i:j + 1], nl)); nl = False; i = j + 1
        elif c == "/" and _regex_allowed(toks):
            j, in_class = i + 1, False
            while True:
                assert j < n and src[j] != "\n", "unterminated regex at %d" % i
                if src[j] == "\\":
                    j += 1
                elif src[j] == "[":
                    in_class = True
                elif src[j] == "]":
                    in_class = False
                elif src[j] == "/" and not in_class:
                    break
                j += 1
            j += 1
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            toks.append(("regex", src[i:j], nl)); nl = False; i = j
        elif c.isdigit() or (c == "." and i + 1 < n and src[i + 1].isdigit()):
            m = re.match(r"0[xXoObB][0-9a-fA-F_]+n?|(?:\d[\d_]*\.?\d*|\.\d+)(?:[eE][+-]?\d+)?n?", src[i:])
            toks.append(("num", m.group(0), nl)); nl = False; i += len(m.group(0))
        elif c.isalpha() or c in "_$" or ord(c) > 127:
            m = re.match(r"[\w$\u0080-\uffff]+", src[i:])
            toks.append(("id", m.group(0), nl)); nl = False; i += len(m.group(0))
        else:
            p = next((p for p in _PUNCT if src.startswith(p, i)), None)
            assert p, "unknown character %r at %d" % (c, i)
            toks.append(("punct", p, nl)); nl = False; i += len(p)
    return toks


def _regex_allowed(toks):
    if not toks:
        return True
    kind, text, _ = toks[-1]
    if kind == "id":
        return text in _REGEX_AFTER_KEYWORD
    if kind in ("num", "str", "regex"):
        return False
    return text not in (")", "]", "}")


def _asi_hazards(src):
    """Line breaks whose meaning changes, silently, when minify_js joins the
    lines with a space: restricted productions, where JS inserts a semicolon
    at the line break no matter what follows (return / break / continue /
    throw / yield ending a line, async before function, ++ / -- starting
    one). A line break that ASI fills only because the next token cannot
    continue the statement ("var a=1\\nvar b=2") is not silent: the joined
    text is a syntax error, which test_minified_js_parses catches. Any other
    line break is whitespace to the parser ("a=b\\n(f)()" already means
    "a=b(f)()"), so joining it changes nothing."""
    out, toks = [], _js_tokens(src)
    for a, b in zip(toks, toks[1:]):
        if not b[2]:
            continue
        if a[0] == "id" and (a[1] in _RESTRICTED or a[1] == "async" and b[1] == "function"):
            out.append("%s|%s" % (a[1], b[1]))
        elif b[1] in ("++", "--"):
            out.append("%s|%s" % (a[1], b[1]))
    return out


def _parses(js):
    """True if node accepts js as a script. Skips the test without node."""
    import shutil, subprocess
    node = shutil.which("node")
    if not node:
        pytest.skip("node not installed")
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False, encoding="utf-8") as f:
        f.write(js)
    try:
        return subprocess.run([node, "--check", f.name], capture_output=True).returncode == 0
    finally:
        os.unlink(f.name)


def _regex_hazards(src):
    """Regex literals minify_js would mis-read: a quote starts a 'string' that
    hides the next comment from it; // or /* starts a 'comment' mid-regex."""
    return [t[1] for t in _js_tokens(src) if t[0] == "regex"
            and any(x in t[1] for x in ("'", '"', "`", "//", "/*"))]


def _css_strings(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.DOTALL)
    return re.findall(r"'(?:[^'\\\n]|\\.)*'|\"(?:[^\"\\\n]|\\.)*\"", src)


def _ui_sources(key):
    ui = _HERE.parent / "ui"
    return [(p, (ui / p).read_text(encoding="utf-8")) for p in _bp[key]]


class TestMinifierSafety:
    def test_minified_js_has_exactly_the_source_tokens(self):
        src = "".join(t for _, t in _ui_sources("JS_FILES"))
        want = [(k, t) for k, t, _ in _js_tokens(src)]
        got = [(k, t) for k, t, _ in _js_tokens(minify_js(src))]
        assert got == want, "minify_js changed the token stream"

    def test_no_line_break_changes_meaning_when_lines_are_joined(self):
        for name, src in _ui_sources("JS_FILES"):
            assert _asi_hazards(src) == [], name

    def test_minified_js_parses(self):
        # A line break standing in for a missing ';' ("var a=1\nvar b=2")
        # becomes a syntax error once joined, and kills the whole page.
        src = "".join(t for _, t in _ui_sources("JS_FILES"))
        assert _parses(src), "the UI sources themselves do not parse"
        assert _parses(minify_js(src)), "minify_js output is not valid JavaScript"

    def test_no_regex_literal_minify_js_would_misread(self):
        for name, src in _ui_sources("JS_FILES"):
            assert _regex_hazards(src) == [], name

    def test_every_css_string_survives_minification(self):
        for name, src in _ui_sources("CSS_FILES"):
            out = minify_css(src)
            for lit in _css_strings(src):
                assert lit in out, "%s: %s changed by minify_css" % (name, lit)

    # The checks above must be able to fail: each fixture is a construct the
    # minifiers really do break.
    def test_checker_flags_a_regex_with_a_comment_opener(self):
        src = "var r=/https?:\\/\\//;\nvar a=1;\n"
        assert _regex_hazards(src) == ["/https?:\\/\\//"]
        try:
            got = [t for _, t, _ in _js_tokens(minify_js(src))]
        except AssertionError:
            got = None   # the minified text no longer even lexes
        assert got != [t for _, t, _ in _js_tokens(src)]

    def test_checker_flags_a_regex_with_a_quote(self):
        assert _regex_hazards("var q=/'/g;\n// it's here\nx();\n") == ["/'/g"]

    def test_checker_flags_line_breaks_that_asi_depends_on(self):
        assert _asi_hazards("function f(){return\nx}\n") == ["return|x"]
        assert _asi_hazards("a\n++b\n") == ["a|++"]
        # Already one expression with the line break: joining changes nothing.
        assert _asi_hazards("var a=b\n(f)()\n") == []
        assert _asi_hazards("var a=b;\n(f)();\nreturn x;\n") == []

    def test_checker_catches_a_missing_semicolon_the_join_turns_into_an_error(self):
        for src in ("var a=1\nvar b=2\n", "x=f()\ny=2\n", "var f=function(){}\nvar g=1\n"):
            assert _parses(src), src
            assert not _parses(minify_js(src)), src

    def test_checker_flags_a_css_string_minify_css_rewrites(self):
        src = "a::after{content:'x , y'}\n"
        lits = _css_strings(src)
        assert lits == ["'x , y'"] and lits[0] not in minify_css(src)

