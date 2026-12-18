#!/usr/bin/env python3
"""Gera os icones de pastas e de tipos de ficheiro da app.

Cada tipo e um "badge" arredondado com uma cor e uma etiqueta curta, no estilo
do Material Icon Theme do VS Code. O resultado final sao PNGs de 64x64 em
resources/icons (embutidos no binario por GResource); os SVGs ficam em
resources/icon-sources para edicao.
"""

import html
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SVG_DIR = ROOT / "resources" / "icon-sources"
PNG_DIR = ROOT / "resources" / "icons"

# id: (cor de fundo, etiqueta, cor do texto)
TYPES = {
    "c":         ("#5b8dd6", "C",   "#ffffff"),
    "cpp":       ("#1f74c4", "C++", "#ffffff"),
    "python":    ("#3776ab", "PY",  "#ffffff"),
    "javascript":("#f0db4f", "JS",  "#1b1f29"),
    "typescript":("#3178c6", "TS",  "#ffffff"),
    "react":     ("#20232a", "R",   "#61dafb"),
    "json":      ("#cbcb41", "{}",  "#1b1f29"),
    "markdown":  ("#519aba", "MD",  "#ffffff"),
    "text":      ("#8a919e", "TXT", "#ffffff"),
    "html":      ("#e34c26", "<>",  "#ffffff"),
    "css":       ("#2965f1", "CSS", "#ffffff"),
    "shell":     ("#89e051", "SH",  "#1b1f29"),
    "yaml":      ("#cb171e", "YML", "#ffffff"),
    "xml":       ("#e37933", "XML", "#ffffff"),
    "toml":      ("#9c4221", "TML", "#ffffff"),
    "config":    ("#6d8086", "CFG", "#ffffff"),
    "sql":       ("#e38c00", "SQL", "#ffffff"),
    "go":        ("#00acd7", "GO",  "#1b1f29"),
    "rust":      ("#dea584", "RS",  "#1b1f29"),
    "java":      ("#b07219", "J",   "#ffffff"),
    "jar":       ("#b07219", "JAR", "#ffffff"),
    "php":       ("#777bb3", "PHP", "#ffffff"),
    "ruby":      ("#cc342d", "RB",  "#ffffff"),
    "lua":       ("#000080", "LUA", "#ffffff"),
    "swift":     ("#f05138", "SW",  "#ffffff"),
    "kotlin":    ("#a97bff", "KT",  "#ffffff"),
    "dart":      ("#00b4ab", "DT",  "#ffffff"),
    "image":     ("#26a69a", "IMG", "#ffffff"),
    "audio":     ("#ab47bc", "AUD", "#ffffff"),
    "video":     ("#ef6c00", "VID", "#ffffff"),
    "archive":   ("#b0883c", "ZIP", "#ffffff"),
    "pdf":       ("#e53935", "PDF", "#ffffff"),
    "deb":       ("#d70a53", "DEB", "#ffffff"),
    "rpm":       ("#d70a53", "RPM", "#ffffff"),
    "iso":       ("#f6b25c", "ISO", "#1b1f29"),
    "exe":       ("#4a90d9", "EXE", "#ffffff"),
    "key":       ("#7d4bbf", "KEY", "#ffffff"),
    "desktop":   ("#4caf50", "APP", "#ffffff"),
    "font":      ("#607d8b", "FT",  "#ffffff"),
    "document":  ("#2b579a", "DOC", "#ffffff"),
    "book":      ("#8bc34a", "BK",  "#ffffff"),
    "docker":    ("#2496ed", "DKR", "#ffffff"),
    "make":      ("#6d8086", "MK",  "#ffffff"),
    "cmake":     ("#064f8c", "CM",  "#ffffff"),
    "lock":      ("#9e9e9e", "LCK", "#ffffff"),
    "torrent":   ("#00b4ab", "TOR", "#ffffff"),
}

FOLDER = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">
  <path d="M7 16a7 7 0 0 1 7-7h13l7 9h16a7 7 0 0 1 7 7v27a7 7 0 0 1-7 7H14a7 7 0 0 1-7-7V16z" fill="#e8a33d"/>
  <path d="M7 25h50v27a7 7 0 0 1-7 7H14a7 7 0 0 1-7-7V25z" fill="#f6b25c"/>
  <path d="M7 25h50v6H7z" fill="#0b0d12" fill-opacity="0.10"/>
</svg>
"""

FOLDER_OPEN = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">
  <path d="M7 16a7 7 0 0 1 7-7h13l7 9h16a7 7 0 0 1 7 7v6H7V16z" fill="#e8a33d"/>
  <path d="M7 24h50l-6 29a7 7 0 0 1-7 6H14a7 7 0 0 1-7-7V24z" fill="#f6b25c"/>
</svg>
"""

GENERIC = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">
  <rect x="4" y="4" width="56" height="56" rx="14" fill="#8a919e"/>
  <path d="M24 16h12l8 8v24H24z" fill="#ffffff" fill-opacity="0.92"/>
  <path d="M36 16v8h8" fill="#c9ced6"/>
</svg>
"""


def badge(identifier, color, label, foreground):
    size = {1: 30, 2: 24, 3: 18}.get(len(label), 16)
    baseline = 32 + size * 0.35
    return f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">
  <rect x="4" y="4" width="56" height="56" rx="14" fill="{color}"/>
  <text x="32" y="{baseline:.1f}" text-anchor="middle" font-family="Segoe UI, Ubuntu, Helvetica, Arial, sans-serif" font-size="{size}" font-weight="700" fill="{foreground}">{html.escape(label)}</text>
</svg>
"""


def main():
    SVG_DIR.mkdir(parents=True, exist_ok=True)
    PNG_DIR.mkdir(parents=True, exist_ok=True)

    icons = {"folder": FOLDER, "folder-open": FOLDER_OPEN, "file": GENERIC}
    for identifier, (color, label, foreground) in TYPES.items():
        icons[identifier] = badge(identifier, color, label, foreground)

    for identifier, svg in icons.items():
        svg_path = SVG_DIR / f"{identifier}.svg"
        svg_path.write_text(svg)
        subprocess.run(
            ["rsvg-convert", "-w", "64", "-h", "64", "-o", str(PNG_DIR / f"{identifier}.png"), str(svg_path)],
            check=True,
        )
    print(f"{len(icons)} icones gerados em {PNG_DIR}")


if __name__ == "__main__":
    main()
