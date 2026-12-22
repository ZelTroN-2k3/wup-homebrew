#!/usr/bin/env python3
"""Générateur 1 clic de Store (App Store libget) + Releases (historique complet)
pour wup-homebrew (Wii U GamePad).

Produit le dossier statique prêt à téléverser sur https://freelance-addons.net/wup/
(ou GitHub Pages https://zeltron-2k3.github.io/...):
  dist-web/
    index.html                         (page vitrine web : Releases + Store)
    .htaccess                          (en-têtes no-cache JSON pour Apache)
    releases.json                      (liste complète des Releases façon GitHub /releases)
    latest.json                        (dernière Release, rétrocompatibilité)
    wup-homebrew-update.zip            (dernière Release)
    releases/wup-homebrew-update-v*.zip (toutes les versions archivées)
    store/
      repo.json                        (catalogue libget lu par + Store du GamePad)
      zips/<slug>.zip                  (archives .zip vérifiées par MD5)
      packages/<slug>/icon.png         (icônes 64x64 PNG)
"""
import argparse
import hashlib
import html
import json
import os
import re
import shutil
import sys
import zipfile
from datetime import datetime, timezone

ROOT = os.path.dirname(os.path.abspath(__file__))
WUP_ROOT = os.path.join(ROOT, "wup-homebrew-2.10.1")
MENU_TOOLS = os.path.join(WUP_ROOT, "menu", "tools")
APPS_SRC = os.path.join(WUP_ROOT, "apps")
WEBSITE_SRC = os.path.join(WUP_ROOT, "website")
EXTRA_APP_DIRS = [
    os.path.join(WUP_ROOT, "wup-moonlight"),
    os.path.join(WUP_ROOT, "wup-retroarch"),
]
APP_WUP_DIR = os.path.join(ROOT, "App-Wup")
LIBWUP_APPS_DIR = os.path.join(WUP_ROOT, "libwup", "build", "apps")
RELEASES_ARCHIVE = os.path.join(ROOT, "releases")
NOTES_FILE = os.path.join(ROOT, "releases_notes.json")

sys.path.insert(0, MENU_TOOLS)
import mkflash  # noqa: E402

UTILITY_FOLDERS = {"sketchpad", "deskclock", "pianosynth"}

FOLDERS = [
    {"name": "Games",      "color": "#2563eb", "desc": "Jeux complets & expériences GamePad",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="2" y="6" width="20" height="12" rx="4"/><path d="M6 12h4M8 10v4"/><circle cx="15" cy="11" r="1" fill="currentColor"/><circle cx="18" cy="13" r="1" fill="currentColor"/></svg>'},
    {"name": "Mini-games", "color": "#8b5cf6", "desc": "Arcade, réflexion & parties rapides",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="3" width="18" height="18" rx="3"/><circle cx="8.5" cy="8.5" r="1.2" fill="currentColor"/><circle cx="15.5" cy="8.5" r="1.2" fill="currentColor"/><circle cx="12" cy="12" r="1.2" fill="currentColor"/><circle cx="8.5" cy="15.5" r="1.2" fill="currentColor"/><circle cx="15.5" cy="15.5" r="1.2" fill="currentColor"/></svg>'},
    {"name": "Shareware",  "color": "#f97316", "desc": "Classiques PC Shareware portés",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2"/></svg>'},
    {"name": "Softwares",  "color": "#6366f1", "desc": "Logiciels & applications dédiées",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M3 9h18M8 9v11"/></svg>'},
    {"name": "Utilities",  "color": "#06b6d4", "desc": "Utilitaires pratiques au quotidien",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><polyline points="12 7 12 12 15 15"/></svg>'},
    {"name": "System",     "color": "#ef4444", "desc": "Outils système & matériel GamePad",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="6" y="6" width="12" height="12" rx="2"/><path d="M9 1v5M15 1v5M9 18v5M15 18v5M1 9h5M1 15h5M18 9h5M18 15h5"/></svg>'},
    {"name": "Dev-Tools",  "color": "#eab308", "desc": "Développement, diagnostic & tests",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="4 17 10 11 4 5"/><line x1="12" y1="19" x2="20" y2="19"/></svg>'},
    {"name": "Multimedia", "color": "#ec4899", "desc": "Musique, dessin & création",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/></svg>'},
    {"name": "Freeware",   "color": "#10b981", "desc": "Jeux complets Freeware & Open-Source",
     "svg": '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 2l3.09 6.26L22 9.27l-5 4.87L18.18 22 12 18.56 5.82 22 7 14.14l-5-4.87 6.91-1.01L12 2z"/></svg>'},
]
FOLDER_BY_KEY = {f["name"].lower(): f["name"] for f in FOLDERS}


def resolve_category(cfg: dict, folder: str) -> str:
    raw = (cfg.get("category") or "").strip().lower()
    if raw in FOLDER_BY_KEY:
        return FOLDER_BY_KEY[raw]
    return "Utilities" if folder in UTILITY_FOLDERS else "Games"


def slug_name(name: str) -> str:
    out = []
    for ch in name[:31]:
        c = ch.lower()
        out.append(c if ("a" <= c <= "z" or "0" <= c <= "9") else "_")
    s = re.sub(r"_+", "_", "".join(out)).strip("_")
    return s or "app"


def ver_tuple(v: str) -> tuple[int, ...]:
    nums = [int(x) for x in re.findall(r"\d+", v)]
    return tuple(nums + [0] * max(0, 4 - len(nums)))


def parse_cfg(path: str) -> dict:
    cfg = {}
    last = None
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.split("#", 1)[0].rstrip()
            if not line.strip():
                continue
            if raw[0] in (" ", "\t") and last:
                cfg[last] += " " + line.strip()
                continue
            if "=" not in line:
                continue
            k, v = line.split("=", 1)
            last = k.strip().lower()
            cfg[last] = v.strip()
    return cfg


def read_menu_version() -> str:
    app_cfg = os.path.join(WUP_ROOT, "menu", "app", "app.cfg")
    txt = open(app_cfg, "r", encoding="utf-8").read()
    m = re.search(r'MENU_VERSION="([^"]+)"', txt)
    if m:
        return m.group(1)
    m = re.search(r"^version\s*=\s*(\S+)", txt, re.M)
    return m.group(1) if m else "2.10.1"


def load_notes() -> dict:
    if os.path.isfile(NOTES_FILE):
        try:
            return json.load(open(NOTES_FILE, "r", encoding="utf-8"))
        except Exception as e:
            print(f"[ATTENTION] Impossible de lire {NOTES_FILE}: {e}")
    return {}


def find_wup_file(slug: str, folder: str, title: str = "") -> str | None:
    alt = title.replace(" ", "_").lower() if title else ""
    candidates = [
        os.path.join(APP_WUP_DIR, f"{slug}.wup"),
        os.path.join(LIBWUP_APPS_DIR, f"{slug}.wup"),
        os.path.join(APP_WUP_DIR, f"{alt}.wup") if alt else "",
        os.path.join(LIBWUP_APPS_DIR, f"{alt}.wup") if alt else "",
        os.path.join(APP_WUP_DIR, f"{slug.replace('_', '-')}.wup"),
        os.path.join(LIBWUP_APPS_DIR, f"{slug.replace('_', '-')}.wup"),
        os.path.join(APP_WUP_DIR, f"{folder}.wup"),
    ]
    for c in candidates:
        if c and os.path.isfile(c):
            return c
    return None


def md5_file(path: str) -> str:
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def build_releases(out_dir: str, base_url: str, cur_version: str) -> list[dict]:
    kernel_path = mkflash.KERNEL
    menu_path = mkflash.MENU
    if not os.path.isfile(kernel_path):
        sys.exit(f"Erreur : kernel introuvable ({kernel_path})")
    if not os.path.isfile(menu_path):
        sys.exit(f"Erreur : menu introuvable ({menu_path})")

    os.makedirs(RELEASES_ARCHIVE, exist_ok=True)
    ver_clean = cur_version.lstrip("vV")
    cur_asset_name = f"wup-homebrew-update-v{ver_clean}.zip"
    cur_archive_zip = os.path.join(RELEASES_ARCHIVE, cur_asset_name)

    with zipfile.ZipFile(cur_archive_zip, "w", zipfile.ZIP_STORED) as z:
        z.writestr("kernel.bin", mkflash.kernel_slot(open(kernel_path, "rb").read()))
        z.writestr("homebrew_menu.bin", mkflash.menu_slot(open(menu_path, "rb").read()))

    notes_db = load_notes()
    rel_out_dir = os.path.join(out_dir, "releases")
    os.makedirs(rel_out_dir, exist_ok=True)

    # Collecte toutes les archives wup-homebrew-update-v*.zip dans releases/
    found = []
    for fname in os.listdir(RELEASES_ARCHIVE):
        m = re.match(r"^wup-homebrew-update-v(.+)\.zip$", fname, re.I)
        if not m:
            continue
        ver = m.group(1)
        src = os.path.join(RELEASES_ARCHIVE, fname)
        dst = os.path.join(rel_out_dir, fname)
        shutil.copy2(src, dst)
        sz = os.path.getsize(dst)
        meta = notes_db.get(ver, notes_db.get(f"v{ver}", {}))
        title = meta.get("title") or f"wup-homebrew v{ver}"
        date_str = meta.get("date") or datetime.fromtimestamp(os.path.getmtime(src), timezone.utc).strftime("%Y-%m-%d")
        body = meta.get("notes") or meta.get("body") or f"Version v{ver} de wup-homebrew."
        found.append((ver_tuple(ver), {
            "tag_name": f"v{ver}",
            "name": title,
            "published_at": f"{date_str}T12:00:00Z" if len(date_str) == 10 else date_str,
            "body": body,
            "assets": [
                {
                    "name": fname,
                    "size": sz,
                    "browser_download_url": f"{base_url}/releases/{fname}",
                }
            ],
        }, src))

    # Trie de la plus récente à la plus ancienne
    found.sort(key=lambda x: x[0], reverse=True)
    releases = [x[1] for x in found]

    # Copie aussi la plus récente à la racine (wup-homebrew-update.zip + latest.json) pour rétrocompatibilité
    if found:
        shutil.copy2(found[0][2], os.path.join(out_dir, "wup-homebrew-update.zip"))
        latest = dict(releases[0])
        latest["assets"] = [{
            "name": "wup-homebrew-update.zip",
            "size": os.path.getsize(os.path.join(out_dir, "wup-homebrew-update.zip")),
            "browser_download_url": f"{base_url}/wup-homebrew-update.zip",
        }]
        with open(os.path.join(out_dir, "latest.json"), "w", encoding="utf-8") as f:
            json.dump(latest, f, indent=2, ensure_ascii=False)
            f.write("\n")

    with open(os.path.join(out_dir, "releases.json"), "w", encoding="utf-8") as f:
        json.dump(releases, f, indent=2, ensure_ascii=False)
        f.write("\n")

    return releases


def build_store(out_dir: str, author_default: str) -> tuple[list, set[str]]:
    store_dir = os.path.join(out_dir, "store")
    zips_dir = os.path.join(store_dir, "zips")
    pkgs_dir = os.path.join(store_dir, "packages")
    os.makedirs(zips_dir, exist_ok=True)
    os.makedirs(pkgs_dir, exist_ok=True)

    packages = []
    excluded_slugs: set[str] = set()
    app_dirs = []
    if os.path.isdir(APPS_SRC):
        for folder in sorted(os.listdir(APPS_SRC)):
            app_dirs.append((folder, os.path.join(APPS_SRC, folder)))
    for extra in EXTRA_APP_DIRS:
        if os.path.isdir(extra):
            app_dirs.append((os.path.basename(extra), extra))

    for folder, adir in app_dirs:
        cfg_path = os.path.join(adir, "app.cfg")
        if not os.path.isdir(adir) or not os.path.isfile(cfg_path):
            continue

        cfg = parse_cfg(cfg_path)
        title = cfg.get("name", folder)[:47]
        slug = slug_name(title)[:39]
        if cfg.get("store", "yes").lower() in ("no", "false", "0"):
            excluded_slugs.add(slug)
            excluded_slugs.add(folder)
            continue
        wup_path = find_wup_file(slug, folder, title)
        if not wup_path:
            print(f"[ATTENTION] .wup introuvable pour {folder} (slug={slug}), ignoré.")
            continue

        zip_path = os.path.join(zips_dir, f"{slug}.zip")
        with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_STORED) as z:
            z.write(wup_path, arcname=f"apps/{slug}/{slug}.wup", compress_type=zipfile.ZIP_STORED)
            for item in cfg.get("files", "").split():
                if "=" in item:
                    dest, src = item.split("=", 1)
                    dest = dest.lstrip("/")
                else:
                    src = item
                    dest = f"apps/{slug}/{os.path.basename(src)}"
                src_full = os.path.join(adir, src)
                if os.path.isfile(src_full):
                    z.write(src_full, arcname=dest, compress_type=zipfile.ZIP_DEFLATED)

        icon_src = os.path.join(adir, cfg.get("icon", "icon.png"))
        has_icon = False
        if os.path.isfile(icon_src):
            pdir = os.path.join(pkgs_dir, slug)
            os.makedirs(pdir, exist_ok=True)
            shutil.copy2(icon_src, os.path.join(pdir, "icon.png"))
            has_icon = True

        zsize = os.path.getsize(zip_path)
        pkg = {
            "name": slug,
            "title": title,
            "author": (cfg.get("author") or author_default)[:39],
            "version": cfg.get("version", "1.0.0")[:15],
            "category": resolve_category(cfg, folder),
            "description": cfg.get("description", "")[:159],
            "md5": md5_file(zip_path),
            "filesize": max(1, (zsize + 1023) // 1024),
        }
        packages.append((pkg, has_icon, zsize))

    packages.sort(key=lambda x: x[0]["title"].lower())
    repo_json = {"packages": [p[0] for p in packages]}
    with open(os.path.join(store_dir, "repo.json"), "w", encoding="utf-8") as f:
        json.dump(repo_json, f, indent=2, ensure_ascii=False)
        f.write("\n")

    return packages, excluded_slugs


def write_web_extras(out_dir: str, base_url: str, github_url: str, releases: list[dict], packages: list, excluded_slugs: set[str] | None = None):
    htaccess = (
        "# wup-homebrew Store & Releases\n"
        "AddType application/json .json\n"
        "AddType application/zip .zip\n"
        "<FilesMatch \"\\.(json)$\">\n"
        "  Header set Cache-Control \"no-cache, no-store, must-revalidate\"\n"
        "</FilesMatch>\n"
    )
    with open(os.path.join(out_dir, ".htaccess"), "w", encoding="utf-8") as f:
        f.write(htaccess)

    store_url = f"{base_url}/store"
    latest_tag = releases[0]["tag_name"] if releases else "v2.10.8"
    latest_kb = (releases[0]["assets"][0]["size"] // 1024) if releases else 0

    def fmt_kb(kb: int) -> str:
        return f"{kb / 1024:.1f}".replace(".", ",") + " Mo" if kb >= 1024 else f"{kb} Ko"

    # Group packages into the 9 canonical folders
    by_folder = {f["name"]: [] for f in FOLDERS}
    for item in packages:
        cat = item[0].get("category", "Games")
        if cat not in by_folder:
            cat = "Games"
        by_folder[cat].append(item)

    # Top 9-folder interactive filter cards (always showing all 9 with colored top-right count circle)
    folder_cards = []
    for f in FOLDERS:
        fname = f["name"]
        fcolor = f["color"]
        cnt = len(by_folder[fname])
        zero_cls = " zero" if cnt == 0 else ""
        folder_cards.append(
            f'<button class="fcard" data-folder="{html.escape(fname)}" style="--fc:{fcolor}" '
            f'onclick="selectFolder(\'{html.escape(fname)}\')">'
            f'<div class="ficon">{f["svg"]}</div>'
            f'<div class="fmeta"><div class="fname">{html.escape(fname)}</div>'
            f'<div class="fdesc">{html.escape(f["desc"])}</div></div>'
            f'<span class="fbadge{zero_cls}">{cnt}</span>'
            f'</button>'
        )

    # Folder sections with every app neatly placed in its respective folder
    folder_sections = []
    for f in FOLDERS:
        fname = f["name"]
        fcolor = f["color"]
        items = by_folder[fname]
        cnt = len(items)
        cards = []
        for pkg, has_icon, _ in items:
            icon_html = (
                f'<img src="store/packages/{html.escape(pkg["name"])}/icon.png" alt="{html.escape(pkg["title"])}" width="60" height="60" loading="lazy">'
                if has_icon else '<div class="noic">WUP</div>'
            )
            search_blob = html.escape(f'{pkg["title"]} {pkg["author"]} {pkg["description"]} {fname}'.lower())
            cards.append(
                f'<article class="app" data-search="{search_blob}" data-folder="{html.escape(fname)}">'
                f'<div class="app-top">{icon_html}<div class="meta">'
                f'<div class="t">{html.escape(pkg["title"])}</div>'
                f'<div class="auth">{html.escape(pkg["author"])} • v{html.escape(pkg["version"])}</div>'
                f'</div><span class="chip" style="background:{fcolor}">{html.escape(fname)}</span></div>'
                f'<p class="d">{html.escape(pkg["description"])}</p>'
                f'<div class="app-bot"><span class="sz">{fmt_kb(pkg["filesize"])}</span>'
                f'<a class="dl" href="store/zips/{html.escape(pkg["name"])}.zip" download>Télécharger .zip</a></div>'
                f'</article>'
            )
        body_html = (
            f'<div class="agrid">{"".join(cards)}</div>'
            if cards else
            '<div class="empty-folder">Aucune application dans ce dossier pour le moment — prêt pour les prochaines sorties.</div>'
        )
        zero_cls = " zero" if cnt == 0 else ""
        folder_sections.append(
            f'<section class="fsec" data-folder="{html.escape(fname)}" data-empty="{1 if cnt == 0 else 0}" style="--fc:{fcolor}">'
            f'<div class="fsec-hdr">'
            f'<div class="fsec-title"><span class="fsec-ico">{f["svg"]}</span><h3>{html.escape(fname)}</h3>'
            f'<span class="fsec-sub">{html.escape(f["desc"])}</span></div>'
            f'<span class="fsec-badge{zero_cls}">{cnt}</span>'
            f'</div>'
            f'{body_html}'
            f'</section>'
        )

    rel_cards = []
    for idx, r in enumerate(releases):
        a = r["assets"][0]
        dt = r["published_at"][:10]
        badge = '<span class="rtag latest">Dernière version</span>' if idx == 0 else '<span class="rtag">Archive</span>'
        lines = [ln.strip() for ln in r["body"].splitlines() if ln.strip()]
        bullets = "".join(f"<li>{html.escape(ln.lstrip('-• '))}</li>" for ln in lines)
        rel_cards.append(
            f'<article class="rel{" is-latest" if idx == 0 else ""}">'
            f'<div class="rel-h"><div><div class="rel-t"><span class="rver">{html.escape(r["tag_name"])}</span> {badge}</div>'
            f'<div class="rel-name">{html.escape(r["name"])}</div></div>'
            f'<div class="rel-act"><span class="rel-meta">{html.escape(dt)} • {fmt_kb(a["size"] // 1024)}</span>'
            f'<a class="btn sm" href="releases/{html.escape(a["name"])}">Télécharger .zip</a></div></div>'
            f'<ul class="notes">{bullets}</ul>'
            f'</article>'
        )

    active_folders = sum(1 for f in FOLDERS if len(by_folder[f["name"]]) > 0)

    page = f"""<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>wup-homebrew {html.escape(latest_tag)} — App Store &amp; Releases Wii U GamePad</title>
<style>
:root{{--bg:#090d16;--bg2:#111827;--card:#131b2e;--card2:#19233b;--bdr:rgba(148,163,184,.16);--fg:#f1f5f9;--dim:#94a3b8;--ac:#0ea5e9;--ac2:#38bdf8;--ok:#10b981;--sh:0 12px 34px rgba(0,0,0,.38)}}
html.light{{--bg:#f1f5f9;--bg2:#e2e8f0;--card:#ffffff;--card2:#f8fafc;--bdr:rgba(15,23,42,.11);--fg:#0f172a;--dim:#64748b;--ac:#0284c7;--ac2:#0ea5e9;--sh:0 8px 26px rgba(15,23,42,.08)}}
*{{box-sizing:border-box}}html{{scroll-behavior:smooth}}
body{{margin:0;font-family:Inter,system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg);line-height:1.5;min-height:100vh}}
body::before{{content:"";position:fixed;inset:0;pointer-events:none;background:radial-gradient(ellipse 70% 45% at 20% -10%,rgba(14,165,233,.16),transparent 65%),radial-gradient(ellipse 60% 40% at 85% 0%,rgba(139,92,246,.12),transparent 65%);z-index:-1}}
html.light body::before{{opacity:.45}}
.nav{{position:sticky;top:0;z-index:20;backdrop-filter:blur(14px);background:color-mix(in srgb,var(--bg) 82%,transparent);border-bottom:1px solid var(--bdr)}}
.nav-in{{max-width:1180px;margin:0 auto;padding:12px 18px;display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap}}
.brand{{display:flex;align-items:center;gap:11px;text-decoration:none;color:var(--fg);font-weight:800;font-size:17px}}
.logo{{width:36px;height:36px;border-radius:11px;background:linear-gradient(135deg,#0096c8,#2563eb);display:grid;place-items:center;color:#fff;font-size:18px;box-shadow:0 4px 14px rgba(0,150,200,.4)}}
.vpill{{background:rgba(14,165,233,.15);color:var(--ac2);border:1px solid rgba(14,165,233,.32);padding:2px 9px;border-radius:999px;font-size:12px;font-weight:700}}
.nav-links{{display:flex;align-items:center;gap:8px;flex-wrap:wrap}}
.nav-links a{{color:var(--dim);text-decoration:none;font-size:13px;font-weight:600;padding:6px 11px;border-radius:9px;transition:.16s}}
.nav-links a:hover{{color:var(--fg);background:var(--card)}}
.wrap{{max-width:1180px;margin:0 auto;padding:24px 18px 64px;display:flex;flex-direction:column;gap:24px}}
.hero{{background:linear-gradient(135deg,color-mix(in srgb,var(--card) 92%,#0284c7),var(--card));border:1px solid var(--bdr);border-radius:22px;padding:28px;box-shadow:var(--sh);display:grid;grid-template-columns:1.35fr 1fr;gap:22px;align-items:center}}
@media(max-width:860px){{.hero{{grid-template-columns:1fr}}}}
.hero h1{{margin:0 0 8px;font-size:clamp(24px,3.2vw,34px);letter-spacing:-.4px;line-height:1.15}}
.hero p{{margin:0;color:var(--dim);font-size:15px}}
.btns{{display:flex;gap:10px;flex-wrap:wrap;margin-top:18px}}
.btn{{display:inline-flex;align-items:center;gap:7px;background:var(--ac);color:#fff;text-decoration:none;border:0;padding:10px 16px;border-radius:11px;font-weight:700;font-size:14px;cursor:pointer;transition:.16s;box-shadow:0 4px 14px rgba(14,165,233,.32)}}
.btn:hover{{filter:brightness(1.1);transform:translateY(-1px)}}
.btn.sec{{background:var(--card2);color:var(--fg);border:1px solid var(--bdr);box-shadow:none}}
.btn.sm{{padding:7px 12px;font-size:12.5px;border-radius:9px}}
.ota-box{{background:var(--card2);border:1px solid var(--bdr);border-radius:16px;padding:18px;display:flex;flex-direction:column;gap:10px}}
.ota-box h3{{margin:0;font-size:14px;font-weight:700;display:flex;align-items:center;justify-content:space-between}}
.ota-box p{{margin:0;font-size:12.5px;color:var(--dim)}}
.copy-row{{display:flex;gap:8px;align-items:center;background:var(--bg);border:1px solid var(--bdr);border-radius:11px;padding:6px 6px 6px 12px}}
.copy-row code{{flex:1;font-size:12.5px;color:var(--ac2);overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-family:ui-monospace,Consolas,monospace}}
.kpis{{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;margin-top:4px}}
@media(max-width:600px){{.kpis{{grid-template-columns:repeat(2,1fr)}}}}
.kpi{{background:var(--bg);border:1px solid var(--bdr);border-radius:12px;padding:10px 12px;text-align:center}}
.kpi b{{display:block;font-size:18px;font-weight:800}}.kpi span{{font-size:11px;color:var(--dim);text-transform:uppercase;letter-spacing:.4px}}
.panel{{background:var(--card);border:1px solid var(--bdr);border-radius:22px;padding:22px;box-shadow:var(--sh)}}
.phdr{{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:12px;margin-bottom:16px}}
.phdr h2{{margin:0;font-size:20px;font-weight:800;letter-spacing:-.2px}}
.sbox{{display:flex;gap:10px;align-items:center;flex-wrap:wrap}}
.sbox input{{background:var(--card2);color:var(--fg);border:1px solid var(--bdr);border-radius:11px;padding:9px 14px;font-size:13.5px;min-width:250px;outline:none}}
.sbox input:focus{{border-color:var(--ac)}}
.fgrid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(210px,1fr));gap:12px;margin-bottom:22px}}
.fcard{{position:relative;display:flex;align-items:center;gap:12px;background:var(--card2);border:1.5px solid var(--bdr);border-radius:16px;padding:14px 44px 14px 14px;color:var(--fg);cursor:pointer;text-align:left;transition:.18s}}
.fcard:hover{{transform:translateY(-2px);border-color:var(--fc);box-shadow:0 8px 20px rgba(0,0,0,.22)}}
.fcard.on{{border-color:var(--fc);background:color-mix(in srgb,var(--fc) 15%,var(--card2));box-shadow:0 0 0 2px color-mix(in srgb,var(--fc) 35%,transparent)}}
.ficon{{width:42px;height:42px;border-radius:12px;background:var(--fc);color:#fff;display:grid;place-items:center;flex-shrink:0;box-shadow:0 4px 12px color-mix(in srgb,var(--fc) 40%,transparent)}}
.ficon svg{{width:21px;height:21px}}
.fmeta{{min-width:0}}.fname{{font-weight:700;font-size:14.5px;line-height:1.2}}.fdesc{{font-size:11.5px;color:var(--dim);white-space:nowrap;overflow:hidden;text-overflow:ellipsis;margin-top:2px}}
.fbadge{{position:absolute;top:10px;right:10px;min-width:28px;height:28px;padding:0 8px;border-radius:999px;background:var(--fc);color:#fff;font-size:12px;font-weight:800;display:grid;place-items:center;border:2px solid color-mix(in srgb,var(--card) 85%,white);box-shadow:0 3px 10px rgba(0,0,0,.28)}}
.fbadge.zero{{opacity:.5}}
.fsec{{margin-top:22px;padding-top:20px;border-top:1px solid var(--bdr)}}
.fsec:first-of-type{{margin-top:8px;padding-top:14px}}
.fsec.hidden{{display:none}}
.fsec-hdr{{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:14px}}
.fsec-title{{display:flex;align-items:center;gap:10px;flex-wrap:wrap}}
.fsec-ico{{width:32px;height:32px;border-radius:9px;background:color-mix(in srgb,var(--fc) 18%,transparent);color:var(--fc);display:grid;place-items:center;border:1px solid color-mix(in srgb,var(--fc) 40%,transparent)}}
.fsec-ico svg{{width:17px;height:17px}}
.fsec-title h3{{margin:0;font-size:17px;font-weight:800}}.fsec-sub{{font-size:12.5px;color:var(--dim)}}
.fsec-badge{{min-width:30px;height:30px;padding:0 9px;border-radius:999px;background:var(--fc);color:#fff;font-size:12.5px;font-weight:800;display:grid;place-items:center}}
.fsec-badge.zero{{opacity:.45}}
.agrid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(310px,1fr));gap:13px}}
.app{{background:var(--card2);border:1px solid var(--bdr);border-radius:16px;padding:15px;display:flex;flex-direction:column;gap:10px;transition:.16s}}
.app:hover{{border-color:var(--fc);transform:translateY(-2px)}}
.app.hidden{{display:none}}
.app-top{{display:flex;gap:12px;align-items:center}}
.app img{{border-radius:14px;flex-shrink:0;image-rendering:pixelated;background:#fff;box-shadow:0 3px 10px rgba(0,0,0,.25)}}
.noic{{width:60px;height:60px;border-radius:14px;background:var(--bg2);display:grid;place-items:center;font-weight:800;color:var(--dim);flex-shrink:0}}
.meta{{min-width:0;flex:1}}.t{{font-weight:800;font-size:15px;line-height:1.25}}.auth{{font-size:12px;color:var(--dim);margin-top:2px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}}
.chip{{font-size:11px;font-weight:700;color:#fff;padding:3px 9px;border-radius:999px;white-space:nowrap;align-self:flex-start}}
.d{{margin:0;color:var(--dim);font-size:12.5px;line-height:1.45;flex:1}}
.app-bot{{display:flex;align-items:center;justify-content:space-between;padding-top:10px;border-top:1px solid var(--bdr)}}
.sz{{font-size:12px;color:var(--dim);font-weight:600}}
.dl{{background:color-mix(in srgb,var(--fc) 18%,transparent);color:var(--fg);border:1px solid color-mix(in srgb,var(--fc) 45%,transparent);text-decoration:none;padding:6px 12px;border-radius:9px;font-size:12.5px;font-weight:700;transition:.15s}}
.dl:hover{{background:var(--fc);color:#fff}}
.empty-folder{{background:var(--card2);border:1px dashed var(--bdr);border-radius:14px;padding:18px;color:var(--dim);font-size:13px;text-align:center}}
.rel-list{{display:flex;flex-direction:column;gap:12px}}
.rel{{background:var(--card2);border:1px solid var(--bdr);border-radius:16px;padding:16px 18px}}
.rel.is-latest{{border-color:rgba(16,185,129,.45);background:linear-gradient(135deg,color-mix(in srgb,var(--card2) 94%,#10b981),var(--card2))}}
.rel-h{{display:flex;justify-content:space-between;align-items:flex-start;flex-wrap:wrap;gap:10px}}
.rel-t{{display:flex;align-items:center;gap:8px}}.rver{{font-size:18px;font-weight:800}}
.rel-name{{font-size:14px;color:var(--fg);font-weight:600;margin-top:2px}}
.rel-act{{display:flex;align-items:center;gap:10px;flex-wrap:wrap}}.rel-meta{{font-size:12.5px;color:var(--dim)}}
.rtag{{font-size:11px;font-weight:700;padding:3px 9px;border-radius:999px;background:var(--bg2);color:var(--dim)}}
.rtag.latest{{background:rgba(16,185,129,.18);color:#34d399;border:1px solid rgba(16,185,129,.35)}}
.notes{{margin:10px 0 0;padding-left:18px;color:var(--dim);font-size:13px;display:flex;flex-direction:column;gap:4px}}
footer{{text-align:center;color:var(--dim);font-size:12.5px;padding-top:8px}}
footer a{{color:var(--ac2);text-decoration:none}}
</style>
</head>
<body>
<nav class="nav">
  <div class="nav-in">
    <a class="brand" href="#"><span class="logo">U</span>wup-homebrew <span class="vpill">{html.escape(latest_tag)}</span></a>
    <div class="nav-links">
      <a href="#store">App Store ({len(packages)})</a>
      <a href="#releases">Releases ({len(releases)})</a>
      <a href="store/repo.json">repo.json</a>
      <a href="{html.escape(github_url)}" target="_blank" rel="noopener">GitHub</a>
      <button class="btn sec sm" onclick="toggleTheme()">Thème</button>
    </div>
  </div>
</nav>

<main class="wrap">
  <section class="hero">
    <div>
      <h1>Wii U GamePad — Store &amp; Releases</h1>
      <p>Portail officiel <b>wup-homebrew</b> maintenu par <b>ZelTroN-2k3</b> : mises à jour OTA du firmware et catalogue d'applications classées dans les 9 dossiers du Homebrew Menu.</p>
      <div class="btns">
        <a class="btn" href="wup-homebrew-update.zip">Télécharger {html.escape(latest_tag)} ({fmt_kb(latest_kb)})</a>
        <a class="btn sec" href="#store">Explorer les 9 dossiers</a>
        <a class="btn sec" href="{html.escape(github_url)}" target="_blank" rel="noopener">GitHub ZelTroN-2k3</a>
      </div>
    </div>
    <div class="ota-box">
      <h3><span>Installer sur le GamePad</span><span class="vpill">OTA HTTPS</span></h3>
      <p>Sur le GamePad : ouvrez <b>+ Store</b> › appuyez sur <b>Y (Dépôts)</b> › <b>Ajouter un dépôt…</b> et saisissez :</p>
      <div class="copy-row">
        <code id="surl">{html.escape(store_url)}</code>
        <button class="btn sm" id="cbtn" onclick="copyUrl()">Copier</button>
      </div>
      <div class="kpis">
        <div class="kpi"><b>{len(packages)}</b><span>Apps</span></div>
        <div class="kpi"><b>{len(FOLDERS)}</b><span>Dossiers</span></div>
        <div class="kpi"><b>{active_folders}</b><span>Actifs</span></div>
        <div class="kpi"><b>{len(releases)}</b><span>Releases</span></div>
      </div>
    </div>
  </section>

  <section class="panel" id="store">
    <div class="phdr">
      <h2>App Store — 9 Dossiers</h2>
      <div class="sbox">
        <input type="search" id="search" placeholder="Rechercher un jeu, auteur, dossier…" oninput="applyFilter()">
        <button class="btn sm" id="btn-all" onclick="selectFolder('ALL')">Tous les dossiers ({len(packages)})</button>
      </div>
    </div>
    <div class="fgrid">{''.join(folder_cards)}</div>
    <div id="sections">{''.join(folder_sections)}</div>
  </section>

  <section class="panel" id="releases">
    <div class="phdr">
      <h2>Firmware &amp; Releases ({len(releases)})</h2>
      <div class="sbox">
        <a class="btn sec sm" href="releases.json">releases.json</a>
        <a class="btn sec sm" href="latest.json">latest.json</a>
      </div>
    </div>
    <div class="rel-list">{''.join(rel_cards)}</div>
  </section>

  <footer>
    wup-homebrew • Maintenu par <a href="{html.escape(github_url)}" target="_blank" rel="noopener">ZelTroN-2k3</a> •
    <a href="store/repo.json">API Store (libget)</a> • <a href="releases.json">API Releases</a>
  </footer>
</main>

<script>
let curFolder='ALL';
if(localStorage.getItem('wup_portal_theme')==='light')document.documentElement.classList.add('light');
function toggleTheme(){{document.documentElement.classList.toggle('light');localStorage.setItem('wup_portal_theme',document.documentElement.classList.contains('light')?'light':'dark');}}
function copyUrl(){{
  const u=document.getElementById('surl').textContent,b=document.getElementById('cbtn');
  navigator.clipboard?.writeText(u).then(()=>{{b.textContent='Copié ✓';setTimeout(()=>b.textContent='Copier',1800);}});
}}
function selectFolder(name){{
  curFolder=(curFolder===name&&name!=='ALL')?'ALL':name;
  document.querySelectorAll('.fcard').forEach(c=>c.classList.toggle('on',c.dataset.folder===curFolder));
  document.getElementById('btn-all').className=(curFolder==='ALL'?'btn sm':'btn sec sm');
  applyFilter();
  if(curFolder!=='ALL'){{
    const sec=document.querySelector('.fsec[data-folder="'+CSS.escape(curFolder)+'"]');
    if(sec)sec.scrollIntoView({{behavior:'smooth',block:'nearest'}});
  }}
}}
function applyFilter(){{
  const q=(document.getElementById('search').value||'').trim().toLowerCase();
  document.querySelectorAll('.fsec').forEach(sec=>{{
    const fname=sec.dataset.folder,matchF=(curFolder==='ALL'||curFolder===fname);
    if(!matchF){{sec.classList.add('hidden');return;}}
    const apps=sec.querySelectorAll('.app');
    let vis=0;
    apps.forEach(a=>{{
      const ok=!q||a.dataset.search.includes(q);
      a.classList.toggle('hidden',!ok);
      if(ok)vis++;
    }});
    if(q&&vis===0)sec.classList.add('hidden');
    else sec.classList.remove('hidden');
  }});
}}
applyFilter();
</script>
</body>
</html>
"""
    with open(os.path.join(out_dir, "portal.html"), "w", encoding="utf-8") as f:
        f.write(page)

    # Intègre automatiquement le site vitrine complet multilingue (6 pages FR/EN/IT/CN/RU + captures 854x480)
    if os.path.isdir(WEBSITE_SRC):
        excluded = excluded_slugs or set()
        apps_img_dir = os.path.normcase(os.path.abspath(os.path.join(WEBSITE_SRC, "img", "apps")))

        def _ignore_excluded(src: str, names: list[str]) -> set[str]:
            if os.path.normcase(os.path.abspath(src)) == apps_img_dir:
                return {n for n in names if n in excluded}
            return set()

        shutil.copytree(WEBSITE_SRC, out_dir, dirs_exist_ok=True, ignore=_ignore_excluded)
    else:
        shutil.copy2(os.path.join(out_dir, "portal.html"), os.path.join(out_dir, "index.html"))


def main():
    ap = argparse.ArgumentParser(description="Génère le dossier statique Releases + Store wup-homebrew")
    ap.add_argument("--base-url", default="https://freelance-addons.net/wup",
                    help="URL HTTPS publique du dossier (ex. https://freelance-addons.net/wup)")
    ap.add_argument("--github", default="https://github.com/ZelTroN-2k3/wup-homebrew",
                    help="Lien GitHub affiché sur la page vitrine")
    ap.add_argument("--version", default="", help="Version de la release courante (défaut : MENU_VERSION dans app.cfg)")
    ap.add_argument("--out", default=os.path.join(ROOT, "dist-web"), help="Dossier de sortie")
    args = ap.parse_args()

    base_url = args.base_url.rstrip("/")
    version = args.version or read_menu_version()
    out_dir = os.path.abspath(args.out)

    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir, exist_ok=True)

    releases = build_releases(out_dir, base_url, version)
    packages, excluded_slugs = build_store(out_dir, "ZelTroN-2k3")
    write_web_extras(out_dir, base_url, args.github, releases, packages, excluded_slugs)

    print(f"=== Releases & Store générés dans : {out_dir} ===")
    print(f"  Releases ({len(releases)}) : {base_url}/releases.json")
    for r in releases:
        a = r["assets"][0]
        print(f"    - {r['tag_name']:10s} ({r['published_at'][:10]}) {a['size'] // 1024:4d} Ko  {r['name']}")
    print(f"  Store    ({len(packages)}) : {base_url}/store")


if __name__ == "__main__":
    main()
