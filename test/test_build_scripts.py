"""
Tests for build_page.py pre-build script.

Run with:  pytest test/ -v
"""
import contextlib
import os
import pathlib
import re

import pytest

_HERE = pathlib.Path(__file__).parent
_BP   = _HERE.parent / "build_page.py"


# ---------------------------------------------------------------------------
# Load the helpers directly from build_page.py.
# Import("env") is a SCons builtin injected at runtime; mock it as a no-op.
# The final `build_page(None, None, env)` call raises NameError because `env`
# is never set by the no-op — catch it and use the already-defined functions.
# ---------------------------------------------------------------------------
def _load_build_page():
    ns = {"Import": lambda *a: None, "re": re, "os": os}
    src = _BP.read_text(encoding="utf-8")
    # `env` is undefined at the last bare call — expected
    with contextlib.suppress(NameError):
        exec(compile(src, str(_BP), "exec"), ns)  # noqa: S102
    return ns


_bp = _load_build_page()


# ===========================================================================
# Asset links — link_assets() collapses index.html's per-file tags into one
# versioned reference each, and hides the shell until the init script runs.
# ===========================================================================

link_assets = _bp["link_assets"]
_DOC = "<!doctype html><html lang=en><head>\n"


class TestLinkAssets:
    def test_link_run_becomes_one_versioned_stylesheet(self):
        html = _DOC + '<link rel=stylesheet href=css/a.css>\n<link rel=stylesheet href=css/b.css>\n<p>hi</p>'
        out = link_assets(html, "c1", "j1")
        assert out.count("<link rel=stylesheet") == 1
        assert "<link rel=stylesheet href=/app.css?v=c1>" in out and "<p>hi</p>" in out

    def test_script_run_becomes_one_versioned_script(self):
        html = _DOC + '<script src=js/a.js></script>\n<script src=js/b.js></script>\n'
        out = link_assets(html, "c1", "j1")
        assert out.count("<script") == 1 and "<script src=/app.js?v=j1></script>" in out

    def test_served_shell_starts_hidden(self):
        # Un-hidden by the init script handleRoot() appends; see link_assets().
        assert link_assets(_DOC, "c", "j").startswith("<!doctype html><html lang=en class=ld>")

    def test_init_script_unhides_before_anything_can_throw(self):
        root = (_HERE.parent / "src" / "handlers.cpp").read_text(encoding="utf-8")
        assert "\"<script>document.documentElement.classList.remove('ld');applyBright(" in root
        base_css = (_HERE.parent / "ui" / "css" / "base.css").read_text(encoding="utf-8")
        assert base_css.startswith(".ld body{visibility:hidden}")

    def test_version_follows_content(self):
        v = _bp["asset_version"]
        assert v("a{}") == v("a{}") and v("a{}") != v("b{}")

    def test_gzip_is_deterministic_and_round_trips(self, monkeypatch):
        import gzip
        import time
        g = _bp["gzip_bytes"]
        # Two calls in the same second match even without mtime=0 (the header
        # stores whole seconds), so the clock is moved between them, and the
        # MTIME field (bytes 4..7) is checked directly.
        monkeypatch.setattr(time, "time", lambda: 1_700_000_000.0)
        first = g("var x=1;")
        monkeypatch.setattr(time, "time", lambda: 1_800_000_000.0)
        assert g("var x=1;") == first
        assert first[4:8] == b"\x00\x00\x00\x00"
        assert gzip.decompress(g("var x='\u0451';")).decode("utf-8") == "var x='\u0451';"

    def test_js_files_cannot_be_swallowed_by_the_previous_one(self):
        # The newline join does not stop ASI from continuing the previous file's
        # last statement into a first line that starts with ( [ or `.
        ui = _HERE.parent / "ui"
        for name in _bp["JS_FILES"][1:]:
            lines = (ui / name).read_text(encoding="utf-8").splitlines()
            first = next(ln.strip() for ln in lines if ln.strip() and not ln.strip().startswith("//"))
            assert first[0] not in "([`", "%s starts with %r" % (name, first[0])


# ===========================================================================
# Source-level guard — the raw-string delimiter check must stay.
# ===========================================================================

class TestBuildPageSource:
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
# End to end: build_page() on a copy of ui/ writes a page.h whose gzipped
# bundles are the sources byte for byte, and refuses content that would end
# the raw string.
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


def _c_array(page, name):
    body = re.search(r"%s\[\] PROGMEM = \{(.*?)\};" % name, page, re.S).group(1)
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", body))


class TestBuildPageEndToEnd:
    def test_page_h_holds_shell_and_gzipped_sources(self, tmp_path):
        import gzip
        page = _build_in(tmp_path)
        assert "static const char PAGE[] PROGMEM" in page
        assert "static const char MANIFEST_JSON[] PROGMEM" in page
        assert "<script src=js/" not in page and "<link rel=stylesheet href=css/" not in page
        ui = _HERE.parent / "ui"
        for name, files, tag in (("CSS", _bp["CSS_FILES"], "/app.css?v="), ("JS", _bp["JS_FILES"], "/app.js?v=")):
            src = "\n".join((ui / p).read_text(encoding="utf-8") for p in files)
            ver = re.search(r'#define UI_%s_VER "(\w+)"' % name, page).group(1)
            assert ver == _bp["asset_version"](src)
            assert tag + ver in page
            assert gzip.decompress(_c_array(page, "APP_%s_GZ" % name)).decode("utf-8") == src

    def test_icon_is_the_png_file_and_the_page_links_it(self, tmp_path):
        page = _build_in(tmp_path)
        png = (_HERE.parent / "ui" / "icon.png").read_bytes()
        assert _c_array(page, "ICON_PNG") == png
        assert png[:8] == b"\x89PNG\r\n\x1a\n"
        import struct
        assert struct.unpack(">II", png[16:24]) == (192, 192), "manifest.json declares 192x192"
        assert "<link rel=apple-touch-icon href=/icon.png>" in page
        assert "data:image" not in page, "the CSP has no img-src data:, so a data: icon is blocked"
        assert '"src": "/icon.png"' in (_HERE.parent / "ui" / "manifest.json").read_text(encoding="utf-8")

    def test_raw_string_sentinel_in_the_shell_is_refused(self, tmp_path):
        def plant(root):
            f = root / "ui" / "index.html"
            f.write_text(f.read_text(encoding="utf-8").replace("<title>", "<title>)FLPG"), encoding="utf-8")
        with pytest.raises(ValueError, match="FLPG"):
            _build_in(tmp_path, plant)
