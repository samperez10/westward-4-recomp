#!/usr/bin/env python3
"""Generate Android adaptive + legacy launcher icons from retail Westward IV artwork.

Composes the All Aboard! steam locomotive vista (`client/ui/hud/loadscreenbg.jpg`)
with the Westward IV: All Aboard! locomotive & crimson plaque emblem
(`client/ui/hud/westwardlogo.png`) from `game.ww4`.
"""
from __future__ import annotations

import argparse
import io
import zipfile
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

LEGACY_SIZES = {
    "mdpi": 48,
    "hdpi": 72,
    "xhdpi": 96,
    "xxhdpi": 144,
    "xxxhdpi": 192,
}

ADAPTIVE_XML = """<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@drawable/ic_ww4_bg"/>
    <foreground android:drawable="@drawable/ic_ww4_fg"/>
</adaptive-icon>
"""


def _read_zip_ci(zf: zipfile.ZipFile, want_lower: str) -> bytes | None:
    for info in zf.infolist():
        if info.filename.replace("\\", "/").lower() == want_lower:
            return zf.read(info)
    return None


def _make_locomotive_bg_crop(im: Image.Image, size: int) -> Image.Image:
    """Crop cleanly inside the upper scenic painting of loadscreenbg.jpg (1024x768),
    framing Steam Locomotive #67 against the red-rock canyon & blue lake with zero menu frame bars."""
    w, h = im.size
    if (w, h) == (1024, 768):
        # Upper scenic painting spans y=58..480, Locomotive #67 is centered around x=350
        crop_box = (138, 58, 560, 480)
        return im.crop(crop_box).resize((size, size), Image.Resampling.LANCZOS)
    side = min(w, h)
    left = max(0, (w - side) // 2)
    top = max(0, (h - side) // 2)
    return im.crop((left, top, left + side, top + side)).resize((size, size), Image.Resampling.LANCZOS)


def _clean_ww4_logo(logo: Image.Image) -> Image.Image:
    """Erase the blank lower profile nameplate oval from westwardlogo.png (650x364)
    while preserving 100% of the locomotive cowcatcher on the left and crimson plaque."""
    logo = logo.convert("RGBA")
    if logo.size == (650, 364):
        px = logo.load()
        for y in range(291, 364):
            # Cowcatcher right edge slopes down-left; keep everything left of it
            x_cut = 166 if y < 298 else 155
            for x in range(x_cut, 650):
                px[x, y] = (0, 0, 0, 0)
    bbox = logo.getbbox()
    if bbox:
        logo = logo.crop(bbox)
    return logo


def build_icons(game_dir: Path, res_dir: Path) -> None:
    ww4_zip = game_dir / "game.ww4"
    bg_src: Image.Image | None = None
    logo: Image.Image | None = None

    if ww4_zip.is_file():
        with zipfile.ZipFile(ww4_zip, "r") as zf:
            bg_raw = _read_zip_ci(zf, "client/ui/hud/loadscreenbg.jpg")
            logo_raw = _read_zip_ci(zf, "client/ui/hud/westwardlogo.png")
            if bg_raw:
                bg_src = Image.open(io.BytesIO(bg_raw)).convert("RGBA")
            if logo_raw:
                logo = _clean_ww4_logo(Image.open(io.BytesIO(logo_raw)))

    if logo is None:
        raise SystemExit(f"Missing client/ui/hud/westwardlogo.png in {ww4_zip}")

    layer_sz = 432
    if bg_src is not None:
        bg_layer = _make_locomotive_bg_crop(bg_src, layer_sz)
    else:
        bg_layer = Image.new("RGBA", (layer_sz, layer_sz), (92, 46, 22, 255))

    # Subtle warm vignette so the foreground Westward IV: All Aboard! emblem pops cleanly
    vig = Image.new("RGBA", (layer_sz, layer_sz), (0, 0, 0, 0))
    ImageDraw.Draw(vig).rectangle([0, 0, layer_sz, layer_sz], fill=(28, 14, 6, 72))
    bg_layer = Image.alpha_composite(bg_layer, vig)

    fg_layer = Image.new("RGBA", (layer_sz, layer_sz), (0, 0, 0, 0))
    max_fg = int(layer_sz * 0.64)  # Inside 66% adaptive safe zone
    lw, lh = logo.size
    scale = min(max_fg / lw, max_fg / lh)
    nw, nh = max(1, int(round(lw * scale))), max(1, int(round(lh * scale)))
    logo_scaled = logo.resize((nw, nh), Image.Resampling.LANCZOS)

    shadow = Image.new("RGBA", (nw + 24, nh + 24), (0, 0, 0, 0))
    shadow_alpha = logo_scaled.getchannel("A").point(lambda a: int(a * 0.65))
    shadow_fill = Image.new("RGBA", (nw, nh), (16, 6, 2, 255))
    shadow_fill.putalpha(shadow_alpha)
    shadow.paste(shadow_fill, (12, 12))
    shadow = shadow.filter(ImageFilter.GaussianBlur(radius=6))

    px = (layer_sz - nw) // 2
    py = (layer_sz - nh) // 2
    fg_layer.alpha_composite(shadow, (px - 12, py - 8))
    fg_layer.alpha_composite(logo_scaled, (px, py))

    drawable_dir = res_dir / "drawable-nodpi"
    anydpi_dir = res_dir / "mipmap-anydpi-v26"
    drawable_dir.mkdir(parents=True, exist_ok=True)
    anydpi_dir.mkdir(parents=True, exist_ok=True)
    bg_layer.convert("RGB").save(drawable_dir / "ic_ww4_bg.png", optimize=True)
    fg_layer.save(drawable_dir / "ic_ww4_fg.png", optimize=True)
    (anydpi_dir / "ic_launcher.xml").write_text(ADAPTIVE_XML, encoding="utf-8")
    (anydpi_dir / "ic_launcher_round.xml").write_text(ADAPTIVE_XML, encoding="utf-8")

    comp = Image.alpha_composite(bg_layer, fg_layer)
    margin = int(layer_sz * 0.11)
    comp_tight = comp.crop((margin, margin, layer_sz - margin, layer_sz - margin))

    for density, sz in LEGACY_SIZES.items():
        mdir = res_dir / f"mipmap-{density}"
        mdir.mkdir(parents=True, exist_ok=True)

        sq = comp_tight.resize((sz, sz), Image.Resampling.LANCZOS)
        r_mask = Image.new("L", (sz, sz), 0)
        ImageDraw.Draw(r_mask).rounded_rectangle([0, 0, sz - 1, sz - 1], radius=max(4, sz // 5), fill=255)
        sq.putalpha(r_mask)
        sq.save(mdir / "ic_launcher.png", optimize=True)

        rd = comp_tight.resize((sz, sz), Image.Resampling.LANCZOS)
        c_mask = Image.new("L", (sz, sz), 0)
        ImageDraw.Draw(c_mask).ellipse([0, 0, sz - 1, sz - 1], fill=255)
        rd.putalpha(c_mask)
        rd.save(mdir / "ic_launcher_round.png", optimize=True)

    print(f"[build_ww4_icon] Generated adaptive + legacy launcher icons -> {res_dir}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("game_dir", type=Path, help="Retail Westward IV Windows directory")
    ap.add_argument("res_dir", type=Path, help="Output Android res directory (e.g. inputs/res)")
    args = ap.parse_args()
    build_icons(args.game_dir, args.res_dir)


if __name__ == "__main__":
    main()
