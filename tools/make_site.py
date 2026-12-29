#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# 12-Step Program (as LILLIPUT's): the website's generated parts, in docs/ (GitHub Pages):
#   docs/index.html, install.html, projects.html, apps.html   site/*.html in the common frame
#   docs/manual.html     the README's manual (from "# Manual" to "# Making a beat"), with the pad maps drawn
#   docs/tutorial.html   the README's "# Making a beat"
#   docs/changelog.html  CHANGELOG.md
#   docs/firmware/       the images the browser installer writes (tank, and ZX and SID when built), the installer and bootloader it stages, latest.json
#   tools/make_site.py [IMAGE.bin [ZX.bin [SID.bin]]]   (defaults pocket-drums/build/bluetooth/pocket-drums.bin, .../build/zx/bluetooth/..., .../build/sid/bluetooth/...)
# The logo: assets/logo (tools/gen_logo.py), copied to docs/assets; the stylesheet and scripts in docs/css, docs/js
# are written by hand. The markdown is the little the README uses.
import hashlib
import html
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
REPO = "https://github.com/nzimas/12-step-program"
NAME = "12-Step Program"
VERSION = "0.3"
CSS_V = hashlib.sha256((DOCS / "css/site.css").read_bytes()).hexdigest()[:10]
LOGO_V = hashlib.sha256((ROOT / "assets/logo/12step-logotype-white.svg").read_bytes()).hexdigest()[:10]


def slug(text):
    s = re.sub(r"<[^>]+>", "", text).lower()
    s = re.sub(r"[^\w\s-]", "", s, flags=re.U)
    return re.sub(r"\s+", "-", s.strip())


def inline(t):
    codes = []

    def keep(m):
        codes.append(f"<code>{html.escape(m[1])}</code>")
        return f"\0{len(codes) - 1}\0"
    t = re.sub(r"`([^`]+)`", keep, t)
    if not re.search(r"<[a-z/][^>]*>", t):
        t = html.escape(t, quote=False)

    def link(m):
        url = m[2]
        if url.startswith("#disclaimer"):
            url = f"{REPO}#disclaimer"
        elif not re.match(r"[a-z]+:|#", url):
            url = f"{REPO}/blob/main/{url}"
        return f'<a href="{html.escape(url)}">{m[1]}</a>'
    t = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, t)
    t = re.sub(r"<(https?://[^>]+)>", r'<a href="\1">\1</a>', t)
    t = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", t)
    t = re.sub(r"(?<![\w*])\*([^*\s][^*]*?)\*(?![\w*])", r"<i>\1</i>", t)
    t = t.replace(" -- ", " — ")
    return re.sub(r"\0(\d+)\0", lambda m: codes[int(m[1])], t)


def to_html(md, toc):
    out, lines, i, buf = [], md.splitlines(), 0, []

    def para():
        if buf:
            out.append("<p>" + inline(" ".join(buf)) + "</p>")
            buf.clear()
    while i < len(lines):
        ln = lines[i]
        if not ln.strip():
            para(); i += 1
        elif ln.startswith("```"):
            para()
            j = i + 1
            while j < len(lines) and not lines[j].startswith("```"):
                j += 1
            out.append("<pre><code>" + html.escape("\n".join(lines[i + 1:j])) + "</code></pre>")
            i = j + 1
        elif m := re.match(r"(#{1,4})\s+(.*)", ln):
            para()
            lv, text = len(m[1]), m[2]
            sid = slug(text)
            out.append(f'<h{lv} id="{sid}">{inline(text)}</h{lv}>')
            if lv in (2, 3):
                toc.append((lv, sid, re.sub(r"<[^>]+>", "", inline(text))))
            i += 1
        elif ln.startswith("|"):
            para()
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                cells = [c.strip() for c in re.split(r"(?<!\\)\|", lines[i].strip())[1:-1]]
                if not all(re.fullmatch(r":?-+:?", c) for c in cells):
                    rows.append(cells)
                i += 1
            t = ["<table>", "<tr>" + "".join(f"<th>{inline(c)}</th>" for c in rows[0]) + "</tr>"]
            t += ["<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>" for r in rows[1:]]
            out.append("\n".join(t + ["</table>"]))
        elif ln.startswith(">"):
            para()
            q = []
            while i < len(lines) and lines[i].startswith(">"):
                q.append(lines[i][1:].strip()); i += 1
            q = [x for x in q if not re.fullmatch(r"\[!\w+\]", x)]
            out.append("<blockquote><p>" + inline(" ".join(q)) + "</p></blockquote>")
        elif re.match(r"\s*[-*] ", ln):
            para()
            items = []
            while i < len(lines) and (re.match(r"\s*[-*] ", lines[i]) or (lines[i].startswith("  ") and lines[i].strip())):
                if re.match(r"\s*[-*] ", lines[i]):
                    items.append(lines[i].strip()[2:])
                else:
                    items[-1] += " " + lines[i].strip()
                i += 1
            out.append("<ul>\n" + "\n".join(f"<li>{inline(t)}</li>" for t in items) + "\n</ul>")
        elif re.match(r"\d+\. ", ln):
            para()
            items = []
            while i < len(lines) and (re.match(r"\d+\. ", lines[i]) or (lines[i].startswith("   ") and lines[i].strip())):
                if re.match(r"\d+\. ", lines[i]):
                    items.append(re.sub(r"^\d+\. ", "", lines[i]))
                else:
                    items[-1] += " " + lines[i].strip()
                i += 1
            out.append('<ol class="steps">\n' + "\n".join(f"<li>{inline(t)}</li>" for t in items) + "\n</ol>")
        elif ln.lstrip().startswith("<"):
            para(); out.append(ln); i += 1
        else:
            buf.append(ln.strip()); i += 1
    para()
    return "\n".join(out)


DONATE = """<form class="donate {cls}" action="https://www.paypal.com/cgi-bin/webscr" method="post" target="_blank" rel="noopener">
      <input type="hidden" name="cmd" value="_xclick">
      <input type="hidden" name="business" value="nzimas.lv@gmail.com">
      <input type="hidden" name="item_name" value="Support 12-Step Program">
      <input type="hidden" name="currency_code" value="EUR">
      <input type="image" src="https://www.paypalobjects.com/en_US/i/btn/btn_donateCC_LG.gif" name="submit"
             title="PayPal - The safer, easier way to pay online!" alt="Donate with PayPal button">
    </form>"""

NAV = [("./", "Home"), ("install.html", "Install"), ("manual.html", "Manual"), ("tutorial.html", "Making a beat"),
       ("changelog.html", "Changelog"), ("projects.html", "Other projects"), ("apps.html", "Apps"), (REPO, "GitHub")]


def page(title, current, body, desc, head=""):
    links = "\n      ".join(f'<a href="{h}"' + (' aria-current="page"' if n == current else "") + f">{n}</a>"
                           for h, n in NAV)
    return f"""<!doctype html>
<!-- SPDX-License-Identifier: MIT -- 12-Step Program website (generated by tools/make_site.py from site/, README.md, CHANGELOG.md) -->
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<meta name="description" content="{desc}">
<link rel="icon" href="assets/mark.svg?v={LOGO_V}" type="image/svg+xml">
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Geist:wght@300;400;600&family=Geist+Mono:wght@400&display=swap" rel="stylesheet">
<link rel="stylesheet" href="css/site.css?v={CSS_V}">{head}
</head>
<body>
<div class="layout">
  <aside class="side">
    <div class="top">
      <a class="brand" href="./"><img src="assets/logo-dark.svg?v={LOGO_V}" alt="{NAME}" width="182" height="64"></a>
      <button class="menu-btn" type="button" aria-label="Menu" aria-controls="site-nav" aria-expanded="false"><span></span><span></span><span></span></button>
    </div>
    <nav id="site-nav" aria-label="Site">
      <button class="menu-close" type="button" aria-label="Close the menu">&times;</button>
      {links}
    </nav>
    <div class="menu-shade" hidden></div>
    {DONATE.format(cls="donate-side")}
  </aside>
  <div class="content">
    <main>
{body}
    </main>
    <footer>
      <p>Developed by <a href="https://nunozimas.com">Nuno Zimas</a>. Free software (GPL-3.0); not made or endorsed by M-VAVE.</p>
      {DONATE.format(cls="donate-foot")}
    </footer>
  </div>
</div>
<script src="js/menu.js?v={CSS_V}"></script>
</body>
</html>
"""


DESC = ("12-Step Program: firmware for the M-VAVE SMC-PAD Pocket that turns it into a six-track drum machine with "
        "synthesized sounds, 12 steps per track, polymeters and performance pads; Bluetooth and USB audio.")

# The pad maps: (label, group) per pad, top-left first
GROUP = {"draw": "#40c8ff", "hold": "#ff9500", "store": "#30d158", "mute": "#ffd60a", "play": "#ff3b30",
         "track": "#bf5af2", "shift": "#f1f3f5", "step": "#5d636c"}
PERF = [("Sound", "draw"), ("Length", "draw"), ("Division", "draw"), ("Shuffle", "hold"),
        ("Spring", "draw"), ("Gate", "hold"), ("Temp. mix", "hold"), ("Temp. kit", "hold"),
        ("Patterns", "store"), ("Kits", "store"), ("Mute", "mute"), ("Play", "play"),
        ("Track 1\n(Track 4)", "track"), ("Track 2\n(Track 5)", "track"), ("Track 3\n(Track 6)", "track"), ("Shift", "shift")]
STEP = [(f"Step {i + 1}", "step") for i in range(12)] + PERF[12:]


def padmap(pads, caption):
    cell, gap = 92, 10
    w = 4 * cell + 3 * gap + 40
    out = [f'<svg viewBox="0 0 {w} {w}" role="img" aria-label="{html.escape(caption)}" xmlns="http://www.w3.org/2000/svg">',
           f'<rect x="2" y="2" width="{w - 4}" height="{w - 4}" rx="34" fill="none" stroke="#5d636c" stroke-width="2"/>']
    for i, (label, g) in enumerate(pads):
        x, y = 20 + (i % 4) * (cell + gap), 20 + (i // 4) * (cell + gap)
        c = GROUP[g]
        out.append(f'<rect x="{x}" y="{y}" width="{cell}" height="{cell}" rx="8" fill="{c}" fill-opacity="0.13" '
                   f'stroke="{c}" stroke-width="1.6"/>')
        lines = label.split("\n")
        for j, line in enumerate(lines):   # a second line in brackets: the pad's Shift layer, dimmed
            ty = y + cell / 2 + 5 + (j - (len(lines) - 1) / 2) * 18
            out.append(f'<text x="{x + cell / 2}" y="{ty}" text-anchor="middle" fill="{"#f1f3f5" if j == 0 else "#9aa0a6"}" '
                       f'font-family="Geist Mono, ui-monospace, monospace" font-size="13">{html.escape(line)}</text>')
    out.append("</svg>")
    return f'<figure class="padmap">{"".join(out)}<figcaption>{html.escape(caption)}</figcaption></figure>'


PADMAPS = ('<div class="padmaps">' + padmap(PERF, "Performance view") + padmap(STEP, "Step view") + "</div>\n"
           '<p class="legend"><span style="--c:#40c8ff">tap to draw</span><span style="--c:#ff9500">hold to play</span>'
           '<span style="--c:#30d158">slots</span><span style="--c:#bf5af2">tracks (with Shift: 4–6)</span></p>')


def readme_part(start, end):
    md = (ROOT / "README.md").read_text()
    return md[md.index(f"\n# {start}\n") + len(start) + 4:md.index(f"\n# {end}\n")]


def fragments():
    src = ROOT / "site"
    demo_v = hashlib.sha256((DOCS / "js/demo.js").read_bytes()).hexdigest()[:10]
    (DOCS / "index.html").write_text(page(
        f"{NAME} — a drum machine for the M-VAVE SMC-PAD Pocket", "Home",
        (src / "home.html").read_text().replace("<!-- PADMAPS -->", PADMAPS), DESC,
        f'\n<script src="js/demo.js?v={demo_v}" defer></script>'))
    inst_v = hashlib.sha256((DOCS / "js/install.js").read_bytes() + (DOCS / "js/pocketinstall.js").read_bytes()).hexdigest()[:10]
    (DOCS / "install.html").write_text(page(
        f"Install {NAME}", "Install", (src / "install.html").read_text(),
        f"Install {NAME} on an M-VAVE SMC-PAD Pocket from your browser, over USB.",
        f'\n<script src="js/smcpad.js?v={inst_v}"></script>\n<script type="module" src="js/install.js?v={inst_v}"></script>'))
    (DOCS / "projects.html").write_text(page(
        "Other projects by Nuno Zimas", "Other projects", (src / "projects.html").read_text(),
        "Firmware and instruments by Nuno Zimas for the M-VAVE FM-1, SMK-37 Pro, SMC-PAD Pocket and SMC-Mixer, the Sonicake "
        "Pocket Master, the Novation Circuit Rhythm, the Elektron Model:Cycles and Digitone II, the TrimUI Brick, the "
        "Ableton Move and macOS."))
    (DOCS / "apps.html").write_text(page("Apps by Nuno Zimas", "Apps", (src / "apps.html").read_text(),
                                         "Music apps by Nuno Zimas for phones, tablets and the Mac."))


def logo():
    d = DOCS / "assets"
    d.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / "assets/logo/12step-logotype-white.svg", d / "logo-dark.svg")
    shutil.copyfile(ROOT / "assets/logo/12step-logotype-black.svg", d / "logo-light.svg")
    shutil.copyfile(ROOT / "assets/logo/12step-icon-on-black.svg", d / "mark.svg")


def manual():
    part = readme_part("Manual", "Making a beat")
    toc = []
    body = to_html(part, toc)
    body = body.replace('<h2 id="the-pads">The pads</h2>', '<h2 id="the-pads">The pads</h2>\n' + PADMAPS, 1)
    t = "\n".join(f'<a href="#{s}"' + (' class="sub"' if lv == 3 else "") + f">{html.escape(n)}</a>" for lv, s, n in toc)
    intro = (f'<h1>Manual</h1>\n<p>Everything the Pocket does under {NAME}. New here? Try '
             '<a href="tutorial.html">Making a beat</a>; to install, see <a href="install.html">Install</a>.</p>\n'
             f'<nav class="toc" aria-label="Contents">\n{t}\n</nav>')
    (DOCS / "manual.html").write_text(page(f"{NAME} manual", "Manual", intro + "\n" + body,
                                           f"{NAME} manual: every pad of the SMC-PAD Pocket under {NAME}."))


def tutorial():
    body = to_html(readme_part("Making a beat", "Building from source"), [])
    intro = ('<h1>Making a beat</h1>\n' + PADMAPS + '\n<p class="note">Pad names as in the maps above: rows count from '
             'the top, pads from the left.</p>')
    (DOCS / "tutorial.html").write_text(page(f"Making a beat with {NAME}", "Making a beat", intro + "\n" + body,
                                             f"A first beat on the SMC-PAD Pocket with {NAME}, step by step."))


def changelog():
    body = to_html((ROOT / "CHANGELOG.md").read_text(), [])
    (DOCS / "changelog.html").write_text(page(f"{NAME} changelog", "Changelog", body, f"What changed in each {NAME} release."))


def firmware(image, zx_image, sid_image):
    # Every flavour: the installer's first step picks one. A ZX or SID image
    # appears once one has been built (or copied in); without it the page leaves it out.
    d = DOCS / "firmware"
    d.mkdir(exist_ok=True)
    if image.exists():
        shutil.copyfile(image, d / "12-step-program.bin")
    if zx_image.exists():
        shutil.copyfile(zx_image, d / "12-step-program-zx.bin")
    if sid_image.exists():
        shutil.copyfile(sid_image, d / "12-step-program-sid.bin")
    files = {"app": "12-step-program.bin", "install": "install.bin", "boot": "boot_area.bin"}
    if (d / "12-step-program-zx.bin").exists():
        files["app_zx"] = "12-step-program-zx.bin"
    if (d / "12-step-program-sid.bin").exists():
        files["app_sid"] = "12-step-program-sid.bin"
    meta = {"version": VERSION, "files": {k: {"file": f, "sha256": hashlib.sha256((d / f).read_bytes()).hexdigest()}
                                          for k, f in files.items()}}
    (d / "latest.json").write_text(json.dumps(meta, indent=2) + "\n")
    print(f"site: firmware {VERSION}, image {meta['files']['app']['sha256'][:12]}"
          + (f", ZX {meta['files']['app_zx']['sha256'][:12]}" if "app_zx" in files else ", no ZX image")
          + (f", SID {meta['files']['app_sid']['sha256'][:12]}" if "app_sid" in files else ", no SID image"))


if __name__ == "__main__":
    logo()
    fragments()
    manual()
    tutorial()
    changelog()
    firmware(Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "pocket-drums/build/bluetooth/pocket-drums.bin",
             Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "pocket-drums/build/zx/bluetooth/pocket-drums.bin",
             Path(sys.argv[3]) if len(sys.argv) > 3 else ROOT / "pocket-drums/build/sid/bluetooth/pocket-drums.bin")
    print("site: docs/index.html, install.html, manual.html, tutorial.html, changelog.html, projects.html, apps.html")
