#!/usr/bin/env python3
"""Small pixel-inspection helper for Round-6 evidence collection.

Commands:
  info <file>                  size / mode / opaque bbox / corner pixels
  corners <file>               corner + centre colours (rotation direction)
  band <file>                  orientation of a dark band (cropAngle straighten)
  sharp <file>                 Laplacian variance + unique-level count (AA)
  alpha <file>                 transparent ratio + partially-transparent ratio
  diff <a> <b>                 RMSE / max channel diff / differing ratio
  hashrow <file> <y0> <y1>     mean colour per row band (flip checks)
"""
import sys
import numpy as np
from PIL import Image


def load(path):
    return Image.open(path)


def info(path):
    im = load(path)
    print(f"file={path}")
    print(f"size={im.size[0]}x{im.size[1]} mode={im.mode} format={im.format}")
    rgba = np.array(im.convert("RGBA"))
    print(f"corner_tl={rgba[0,0].tolist()} corner_tr={rgba[0,-1].tolist()} "
          f"corner_bl={rgba[-1,0].tolist()} corner_br={rgba[-1,-1].tolist()} "
          f"center={rgba[rgba.shape[0]//2, rgba.shape[1]//2].tolist()}")
    a = rgba[:, :, 3]
    print(f"alpha: transparent={float((a == 0).mean()):.4f} "
          f"partial={float(((a > 0) & (a < 255)).mean()):.4f} opaque={float((a == 255).mean()):.4f}")
    opaque = np.argwhere(a > 0)
    if len(opaque):
        y0, x0 = opaque.min(axis=0)
        y1, x1 = opaque.max(axis=0)
        print(f"opaque_bbox=({x0},{y0})-({x1},{y1}) bbox_size={x1-x0+1}x{y1-y0+1}")


def corners(path):
    rgba = np.array(load(path).convert("RGBA"))
    h, w = rgba.shape[:2]
    pts = {
        "TL": (0, 0), "TR": (0, w - 1), "BL": (h - 1, 0), "BR": (h - 1, w - 1),
        "CT": (0, w // 2), "CB": (h - 1, w // 2), "CL": (h // 2, 0), "CR": (h // 2, w - 1),
        "C": (h // 2, w // 2),
    }
    for name, (y, x) in pts.items():
        print(f"{name}=({x},{y}) {rgba[y, x].tolist()}")


def band(path):
    """Measure the horizontal straightness of the darkest band."""
    img = np.array(load(path).convert("RGB")).astype(np.int16)
    h, w = img.shape[:2]
    lum = img.mean(axis=2)
    dark = lum < 90
    row_frac = dark.mean(axis=1)
    best = int(np.argmax(row_frac))
    print(f"size={w}x{h} max_row_dark_fraction={row_frac[best]:.4f} at_row={best}")
    # Per-row centre-of-mass of dark pixels; a tilted band shifts with row.
    coms = []
    for y in range(h):
        xs = np.nonzero(dark[y])[0]
        if len(xs) > 3:
            coms.append((y, xs.mean()))
    if len(coms) > 10:
        ys = np.array([c[0] for c in coms], dtype=float)
        xs = np.array([c[1] for c in coms], dtype=float)
        slope = np.polyfit(ys, xs, 1)[0]
        print(f"dark_columns={len(coms)} com_slope_dx_per_dy={slope:.4f} "
              f"tilt_deg={np.degrees(np.arctan(slope)):.2f}")


def sharp(path):
    img = np.array(load(path).convert("L")).astype(np.float32)
    k = np.array([[0, 1, 0], [1, -4, 1], [0, 1, 0]], dtype=np.float32)
    from numpy.lib.stride_tricks import sliding_window_view
    if img.shape[0] > 3 and img.shape[1] > 3:
        win = sliding_window_view(img, (3, 3))
        lap = (win * k).sum(axis=(2, 3))
        print(f"laplacian_variance={lap.var():.3f} mean_abs={np.abs(lap).mean():.3f}")
    print(f"unique_levels={len(np.unique(img.astype(np.int16)))}")


def alpha(path):
    a = np.array(load(path).convert("RGBA"))[:, :, 3]
    print(f"transparent={float((a == 0).mean()):.4f} partial={float(((a > 0) & (a < 255)).mean()):.4f} "
          f"opaque={float((a == 255).mean()):.4f} unique_alpha={len(np.unique(a))}")


def diff(path_a, path_b):
    ia = np.array(load(path_a).convert("RGBA")).astype(np.int16)
    ib = np.array(load(path_b).convert("RGBA")).astype(np.int16)
    if ia.shape != ib.shape:
        print(f"SHAPE_MISMATCH a={ia.shape} b={ib.shape}")
        return
    d = np.abs(ia - ib)
    print(f"rmse={np.sqrt((d.astype(np.float64) ** 2).mean()):.4f} max={d.max()} "
          f"mean={d.mean():.4f} differing_ratio={float((d.max(axis=2) > 2).mean()):.4f}")


def hashrow(path, y0, y1):
    img = np.array(load(path).convert("RGB")).astype(np.float32)
    for y in range(int(y0), int(y1)):
        if 0 <= y < img.shape[0]:
            print(f"row{y}={img[y].mean(axis=0).round(1).tolist()}")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    cmd = sys.argv[1]
    args = sys.argv[2:]
    fn = {"info": info, "corners": corners, "band": band, "sharp": sharp,
          "alpha": alpha, "diff": diff, "hashrow": hashrow}.get(cmd)
    if not fn:
        print("unknown command", cmd)
        return 1
    fn(*args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
