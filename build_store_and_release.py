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
APP_WUP_DIR = os.path.join(ROOT, "App-Wup")
LIBWUP_APPS_DIR = os.path.join(WUP_ROOT, "libwup", "build", "apps")
RELEASES_ARCHIVE = os.path.join(ROOT, "releases")
NOTES_FILE = os.path.join(ROOT, "releases_notes.json")

sys.path.insert(0, MENU_TOOLS)
import mkflash  # noqa: E402

UTILITY_FOLDERS = {"sketchpad", "deskclock", "pianosynth"}


def slug_name(name: str) -> str:
    out = []
    for ch in name[:31]:
        c = ch.lower()
        out.append(c if ("a" <= c <= "z" or "0" <= c <= "9") else "_")
    return "".join(out) or "app"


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


def find_wup_file(slug: str, folder: str) -> str | None:
    candidates = [
        os.path.join(APP_WUP_DIR, f"{slug}.wup"),
        os.path.join(LIBWUP_APPS_DIR, f"{slug}.wup"),
        os.path.join(APP_WUP_DIR, f"{slug.replace('_', '-')}.wup"),
        os.path.join(LIBWUP_APPS_DIR, f"{slug.replace('_', '-')}.wup"),
        os.path.join(APP_WUP_DIR, f"{folder}.wup"),
    ]
    for c in candidates:
        if os.path.isfile(c):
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


def build_store(out_dir: str, author_default: str) -> list:
    store_dir = os.path.join(out_dir, "store")
    zips_dir = os.path.join(store_dir, "zips")
    pkgs_dir = os.path.join(store_dir, "packages")
    os.makedirs(zips_dir, exist_ok=True)
    os.makedirs(pkgs_dir, exist_ok=True)

    packages = []
    if not os.path.isdir(APPS_SRC):
        return packages

    for folder in sorted(os.listdir(APPS_SRC)):
        adir = os.path.join(APPS_SRC, folder)
        cfg_path = os.path.join(adir, "app.cfg")
        if not os.path.isdir(adir) or not os.path.isfile(cfg_path):
            continue

        cfg = parse_cfg(cfg_path)
        if cfg.get("store", "yes").lower() in ("no", "false", "0"):
            continue
        title = cfg.get("name", folder)[:47]
        slug = slug_name(title)[:39]
        wup_path = find_wup_file(slug, folder)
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
            "category": "tools" if folder in UTILITY_FOLDERS else "games",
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

    return packages


def write_web_extras(out_dir: str, base_url: str, github_url: str, releases: list[dict], packages: list):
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
    latest_tag = releases[0]["tag_name"] if releases else "v2.10.1"
    latest_kb = (releases[0]["assets"][0]["size"] // 1024) if releases else 0

    rel_cards = []
    for idx, r in enumerate(releases):
        a = r["assets"][0]
        dt = r["published_at"][:10]
        badge = '<span class="tag latest">Dernière</span>' if idx == 0 else ""
        notes_html = "<br>".join(html.escape(line) for line in r["body"].splitlines())
        rel_cards.append(
            f'<div class="rel"><div class="rel-h"><div><b>{html.escape(r["tag_name"])}</b> — {html.escape(r["name"])} {badge}</div>'
            f'<div class="s">{html.escape(dt)} • {a["size"] // 1024} Ko • '
            f'<a href="releases/{html.escape(a["name"])}">Télécharger (.zip)</a></div></div>'
            f'<div class="notes">{notes_html}</div></div>'
        )

    cards = []
    for pkg, has_icon, _ in packages:
        icon_html = (
            f'<img src="store/packages/{html.escape(pkg["name"])}/icon.png" alt="" width="56" height="56">'
            if has_icon else '<div class="noic">WUP</div>'
        )
        cat_lbl = "Utilitaire" if pkg["category"] == "tools" else "Jeu"
        cards.append(
            f'<div class="app">{icon_html}<div class="meta">'
            f'<div class="t">{html.escape(pkg["title"])} <span class="tag">{cat_lbl}</span></div>'
            f'<div class="d">{html.escape(pkg["description"])}</div>'
            f'<div class="s">v{html.escape(pkg["version"])} • {pkg["filesize"]} Ko • '
            f'<a href="store/zips/{html.escape(pkg["name"])}.zip">Télécharger (.zip)</a></div>'
            f"</div></div>"
        )

    page = f"""<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>wup-homebrew — Releases &amp; Store (ZelTroN-2k3)</title>
<style>
:root{{--bg:#0d1322;--card:#151e34;--bdr:#253355;--fg:#e9f0fb;--dim:#90a4c8;--ac:#00a2e8}}
*{{box-sizing:border-box}}body{{margin:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg);padding:24px 16px}}
.wrap{{max-width:960px;margin:0 auto;display:flex;flex-direction:column;gap:18px}}
.hero{{background:linear-gradient(135deg,#11264a,#0b1730);border:1px solid var(--bdr);border-radius:18px;padding:22px}}
h1{{margin:0 0 6px;font-size:24px}}h2{{margin:0 0 12px;font-size:17px}}
.sub{{color:var(--dim);font-size:14px}}.card{{background:var(--card);border:1px solid var(--bdr);border-radius:16px;padding:18px}}
code{{background:#0a1020;border:1px solid var(--bdr);padding:4px 8px;border-radius:8px;color:#5fd4ff;word-break:break-all;display:inline-block}}
.btns{{display:flex;gap:10px;flex-wrap:wrap;margin-top:14px}}
a.btn{{background:var(--ac);color:#fff;text-decoration:none;padding:9px 14px;border-radius:10px;font-weight:600;font-size:14px}}
a.btn.sec{{background:#223154}}
.rel{{background:#10182b;border:1px solid var(--bdr);border-radius:14px;padding:14px;margin-bottom:10px}}
.rel:last-child{{margin-bottom:0}}.rel-h{{display:flex;justify-content:space-between;flex-wrap:wrap;gap:8px;align-items:center}}
.notes{{color:var(--dim);font-size:13px;line-height:1.5;margin-top:8px}}
.grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:12px}}
.app{{display:flex;gap:12px;background:#10182b;border:1px solid var(--bdr);border-radius:14px;padding:12px;align-items:center}}
.app img{{border-radius:12px;flex-shrink:0;image-rendering:pixelated}}
.meta{{min-width:0}}.t{{font-weight:700;font-size:15px}}.d{{color:var(--dim);font-size:12px;margin:4px 0}}
.s{{font-size:12px;color:#8cb8e8}}.s a{{color:#5fd4ff;text-decoration:none}}
.tag{{font-size:11px;background:#1f3359;color:#93d6ff;padding:2px 7px;border-radius:99px;font-weight:600;margin-left:4px}}
.tag.latest{{background:#155e3c;color:#7cf7b8}}
</style>
</head>
<body>
<div class="wrap">
  <div class="hero">
    <h1>Wii U GamePad — wup-homebrew {html.escape(latest_tag)}</h1>
    <div class="sub">Dépôt App Store &amp; Releases firmware maintenu par <b>ZelTroN-2k3</b></div>
    <div class="btns">
      <a class="btn" href="wup-homebrew-update.zip">Télécharger {html.escape(latest_tag)} ({latest_kb} Ko)</a>
      <a class="btn sec" href="releases.json">releases.json</a>
      <a class="btn sec" href="store/repo.json">store/repo.json</a>
      <a class="btn sec" href="{html.escape(github_url)}" target="_blank">GitHub ZelTroN-2k3</a>
    </div>
  </div>
  <div class="card">
    <h2>Releases firmware ({len(releases)})</h2>
    {''.join(rel_cards)}
  </div>
  <div class="card">
    <h2>Ajouter cet App Store sur votre GamePad</h2>
    <p class="sub">Sur le GamePad : ouvrez <b>+ Store</b> › appuyez sur <b>Y (Dépôts)</b> › <b>Ajouter un dépôt…</b> et saisissez :</p>
    <code>{html.escape(store_url)}</code>
  </div>
  <div class="card">
    <h2>Applications disponibles ({len(packages)})</h2>
    <div class="grid">{''.join(cards)}</div>
  </div>
</div>
</body>
</html>
"""
    with open(os.path.join(out_dir, "index.html"), "w", encoding="utf-8") as f:
        f.write(page)


def main():
    ap = argparse.ArgumentParser(description="Génère le dossier statique Releases + Store wup-homebrew")
    ap.add_argument("--base-url", default="https://freelance-addons.net/wup",
                    help="URL HTTPS publique du dossier (ex. https://freelance-addons.net/wup)")
    ap.add_argument("--github", default="https://github.com/ZelTroN-2k3",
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
    packages = build_store(out_dir, "ZelTroN-2k3")
    write_web_extras(out_dir, base_url, args.github, releases, packages)

    print(f"=== Releases & Store générés dans : {out_dir} ===")
    print(f"  Releases ({len(releases)}) : {base_url}/releases.json")
    for r in releases:
        a = r["assets"][0]
        print(f"    - {r['tag_name']:10s} ({r['published_at'][:10]}) {a['size'] // 1024:4d} Ko  {r['name']}")
    print(f"  Store    ({len(packages)}) : {base_url}/store")


if __name__ == "__main__":
    main()
