#!/usr/bin/env python3
"""Generate a printable 2-piece enclosure STL (base + snap-fit lid) for Spirat v0.1.

Dimensions:
- Inner cavity: 40 x 26 x 12 mm (fits ESP32-C6 SuperMini + level shifter + mini buck, or Spirat PCB v1)
- Wall thickness: 1.8 mm (ideal for 0.4 mm nozzle on Bambu Lab A1 mini, 0.2 mm layer height, PETG/PLA)
- Side cutout for JST CN105/S21 cable + opposite cutout for USB-C flashing port.
"""

from __future__ import annotations

import struct
from pathlib import Path

Tri = tuple[tuple[float, float, float], tuple[float, float, float], tuple[float, float, float]]


def add_box(tris: list[Tri], x0: float, y0: float, z0: float, x1: float, y1: float, z1: float) -> None:
    """Append 12 triangles forming an axis-aligned solid box."""
    p = [
        (x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
        (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1),
    ]
    faces = [
        (0, 2, 1), (0, 3, 2),  # bottom (-Z)
        (4, 5, 6), (4, 6, 7),  # top (+Z)
        (0, 1, 5), (0, 5, 4),  # front (-Y)
        (2, 3, 7), (2, 7, 6),  # back (+Y)
        (0, 4, 7), (0, 7, 3),  # left (-X)
        (1, 2, 6), (1, 6, 5),  # right (+X)
    ]
    for a, b, c in faces:
        tris.append((p[a], p[b], p[c]))


def write_binary_stl(path: Path, tris: list[Tri], header_text: str) -> None:
    header = header_text.encode("ascii")[:80].ljust(80, b"\x00")
    with path.open("wb") as f:
        f.write(header)
        f.write(struct.pack("<I", len(tris)))
        for v0, v1, v2 in tris:
            f.write(struct.pack("<fff", 0.0, 0.0, 0.0))
            f.write(struct.pack("<fff", *v0))
            f.write(struct.pack("<fff", *v1))
            f.write(struct.pack("<fff", *v2))
            f.write(struct.pack("<H", 0))


def build_base_and_lid() -> list[Tri]:
    tris: list[Tri] = []
    w = 1.8       # wall thickness
    ix, iy, iz = 40.0, 26.0, 12.0
    ox, oy, oz = ix + 2 * w, iy + 2 * w, iz + w

    # --- BASE TRAY (at X=[0, ox], Y=[0, oy]) ---
    # Floor
    add_box(tris, 0, 0, 0, ox, oy, w)
    # Front & back walls (solid)
    add_box(tris, 0, 0, w, ox, w, oz)
    add_box(tris, 0, oy - w, w, ox, oy, oz)

    # Left wall (-X) with centered 10 mm wide x 6 mm tall USB-C cutout
    usb_y0, usb_y1 = (oy - 10.0) / 2, (oy + 10.0) / 2
    add_box(tris, 0, w, w, w, usb_y0, oz)
    add_box(tris, 0, usb_y1, w, w, oy - w, oz)
    add_box(tris, 0, usb_y0, w + 6.0, w, usb_y1, oz)

    # Right wall (+X) with centered 8 mm wide cable exit slot (open to top for easy assembly)
    cab_y0, cab_y1 = (oy - 8.0) / 2, (oy + 8.0) / 2
    add_box(tris, ox - w, w, w, ox, cab_y0, oz)
    add_box(tris, ox - w, cab_y1, w, ox, oy - w, oz)
    add_box(tris, ox - w, cab_y0, w, ox, cab_y1, w + 3.0)

    # --- SNAP-IN LID (placed next to base at Y = oy + 6 mm, upside-down for support-free printing) ---
    ly0 = oy + 6.0
    tol = 0.25  # 0.25 mm clearance for clean press-fit on A1 mini
    lip_h = 2.4
    # Top plate
    add_box(tris, 0, ly0, 0, ox, ly0 + oy, w)
    # Inner friction lip (4 segments)
    lx0, lx1 = w + tol, ox - w - tol
    ly_in0, ly_in1 = ly0 + w + tol, ly0 + oy - w - tol
    lip_t = 1.2
    add_box(tris, lx0, ly_in0, w, lx1, ly_in0 + lip_t, w + lip_h)
    add_box(tris, lx0, ly_in1 - lip_t, w, lx1, ly_in1, w + lip_h)
    add_box(tris, lx0, ly_in0 + lip_t, w, lx0 + lip_t, ly_in1 - lip_t, w + lip_h)
    add_box(tris, lx1 - lip_t, ly_in0 + lip_t, w, lx1, ly_in1 - lip_t, w + lip_h)

    return tris


def main() -> None:
    out = Path(__file__).resolve().parent / "spirat_proto_case.stl"
    tris = build_base_and_lid()
    write_binary_stl(out, tris, "Spirat v0.1 Enclosure (Base + Lid) - mm")
    print(f"Wrote {out} ({len(tris)} triangles, {out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
