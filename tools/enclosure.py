#!/usr/bin/env python3
"""Genera l'enclosure stampabile della radiosveglia (ESP32-C5-Touch-LCD-2.8).

Geometria ricavata dal disegno meccanico ufficiale Waveshare:
  PCB 50.54 x 73.06 mm, angoli R2, fori M2.5 (passo 41.00 x 64.50)
  area attiva display 43.03 x 57.70 mm, margini 3.76 / 3.76 / 4.70 (alto) / 10.66 (basso)

La board va montata in LANDSCAPE (come l'orientamento del firmware): il lato
lungo (73.06) diventa la larghezza, il USB-C esce dal lato sinistro e il display
risulta spostato verso il lato opposto.

Uso:  python3 tools/enclosure.py            -> STL in enclosure/
      python3 tools/enclosure.py --preview  -> anche anteprima PNG
"""
import argparse
import math
import pathlib

import numpy as np
import trimesh
from manifold3d import CrossSection, Manifold, OpType

# ------------------------------------------------------------------ parametri
P = {
    # --- board (dal disegno meccanico) ---
    "board_w": 73.06,     # lato lungo (in landscape e' la X)
    "board_h": 50.54,     # lato corto (Y)
    "win_x": 10.66,       # margine dal lato USB alla finestra
    "win_y": 3.76,        # margine verticale
    "win_w": 57.70,       # finestra (area attiva, in landscape)
    "win_h": 43.03,
    "hole_pitch_x": 64.50,  # fori M2.5: passo lungo (in landscape)
    "hole_pitch_y": 41.00,
    # fori M2.5: in portrait centri a 4.50 e 69.00 sull'asse lungo, 4.40 e 45.40
    # sul corto. In landscape l'asse lungo e' X e lo zero e' il lato USB:
    "hole_edge_x": 4.06,    # 73.06 - 69.00 (lato USB)
    "hole_edge_y": 4.40,
    # --- guscio ---
    "wall": 2.8,
    "bezel": 3.2,         # spessore frontale davanti al vetro
    "depth": 21.0,        # profondita' totale
    "back_wall": 2.4,
    "radius": 9.0,        # raggio degli angoli in pianta
    "clearance": 0.4,     # gioco board <-> cavita'
    "stack": 14.0,        # vetro+display + board + componenti posteriori
    # --- dettagli ---
    "usb_w": 9.6, "usb_h": 3.6, "usb_z": 4.0,   # asola USB-C sul lato sinistro
    # Speaker FLOTTANTE (non avvitato alla board, cavetto ~2 cm): lo alloggio io
    # sul coperchio, quindi la posizione e' libera. Da misurare solo il diametro.
    "spk_x": 16.5, "spk_y": 25.7, "spk_d": 28.0,   # centro (mm dal bordo board) e diametro
    "spk_depth": 6.0,                              # camera dietro lo speaker
    # Microfono: a meta' scheda sul lato lungo, allineato al connettore speaker.
    # X = 36.5 (meta' di 73.06); la Y va confermata con una righetta.
    # microfono a 1 mm dal bordo (lato lungo, a meta' scheda)
    "mic_x": 36.53, "mic_y": 1.0, "mic_holes": 5, "mic_spread": 3.2,
    "foot_len": 9.0, "foot_h": 5.0,                # tallone posteriore (appoggio)
}

OUT = pathlib.Path(__file__).resolve().parent.parent / "enclosure"


def rounded_rect(w, h, r, seg=48):
    """Poligono di un rettangolo con angoli arrotondati (in senso antiorario)."""
    r = min(r, w / 2 - 0.01, h / 2 - 0.01)
    pts = []
    cx, cy = w / 2 - r, h / 2 - r
    for sx, sy, a0 in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for i in range(seg):
            a = math.radians(a0 + 90.0 * i / (seg - 1))
            pts.append((w / 2 + sx * cx + r * math.cos(a), h / 2 + sy * cy + r * math.sin(a)))
    return pts


def prism(w, h, r, z0, z1, scale_top=1.0):
    """Prisma a base arrotondata da z0 a z1, con rastremazione opzionale."""
    cs = CrossSection([rounded_rect(w, h, r)])
    m = cs.extrude(z1 - z0, 0, 0, (scale_top, scale_top)) if hasattr(cs, "extrude") else None
    if m is None:
        raise RuntimeError("CrossSection.extrude non disponibile")
    return m.translate((0, 0, z0))


def box(x0, y0, z0, x1, y1, z1):
    return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))


def cyl(d, z0, z1, x, y, seg=40):
    return Manifold.cylinder(z1 - z0, d / 2, d / 2, seg).translate((x, y, z0))


def build():
    """Restituisce (corpo_frontale, coperchio_posteriore).

    corpo: bezel + pareti laterali + boccole per le viti M2.5 (viti inserite dal
    retro) + battuta per il vetro del display + asola USB-C sul lato sinistro.
    coperchio: piastra posteriore con bordo di incastro, griglia speaker/microfono
    e piedino di appoggio.
    """
    W = P["board_w"] + 2 * P["wall"] + 2 * P["clearance"]
    H = P["board_h"] + 2 * P["wall"] + 2 * P["clearance"]
    D = P["depth"]
    wall, bez = P["wall"], P["bezel"]
    bx, by = wall, wall  # origine board nella cavita'

    outer = prism(W, H, P["radius"], 0, D, scale_top=0.99)

    cav_w = P["board_w"] + 2 * P["clearance"]
    cav_h = P["board_h"] + 2 * P["clearance"]
    cavity = prism(cav_w, cav_h, P["radius"] - wall * 0.5, 0, D - P["back_wall"], 1.0).translate((bx, by, bez))

    # --- corpo frontale: aperto sul retro ---
    body = outer - cavity

    # finestra del display (passante) + battuta interna per il vetro
    w0x, w0y = bx + P["win_x"], by + P["win_y"]
    body -= box(w0x, w0y, -2, w0x + P["win_w"], w0y + P["win_h"], bez + 2)
    body -= box(w0x - 1.6, w0y - 1.6, bez, w0x + P["win_w"] + 1.6, w0y + P["win_h"] + 1.6, bez + 1.4)

    # asola USB-C sul lato sinistro (la board e' in landscape: USB a sinistra)
    uy = by + P["board_h"] / 2
    body -= box(-2, uy - P["usb_w"] / 2, bez + P["usb_z"],
                wall + P["clearance"] + 3, uy + P["usb_w"] / 2, bez + P["usb_z"] + P["usb_h"])

    # boccole per le viti della board (viti dal retro, pilot 2.1 per M2.5 autofilettante)
    hx0 = bx + P["hole_edge_x"]
    hy0 = by + P["hole_edge_y"]
    boss_z0, boss_z1 = bez, bez + 9.0
    for dx, dy in ((0, 0), (P["hole_pitch_x"], 0), (0, P["hole_pitch_y"]), (P["hole_pitch_x"], P["hole_pitch_y"])):
        x, y = hx0 + dx, hy0 + dy
        body = body + cyl(7.5, boss_z0, boss_z1, x, y, 24)
        body -= cyl(2.1, boss_z1 - 6.0, boss_z1 + 1, x, y, 16)   # foro di avvitatura
        body -= cyl(3.2, boss_z1 - 6.0, boss_z1 + 1, x, y, 16)   # svaso in testa

    # battuta posteriore: il coperchio si appoggia su un gradino
    body = body - prism(cav_w + 2.0, cav_h + 2.0, P["radius"] - wall * 0.5, 0, 2.0, 1.0).translate(
        (bx - 1.0, by - 1.0, D - P["back_wall"] - 2.0))

    # --- coperchio posteriore ---
    z0 = D - P["back_wall"]
    cover = Manifold.batch_boolean([box(-1, -1, z0, W + 1, H + 1, D),
                                    prism(W, H, P["radius"], z0, D, 1.0)], OpType.Intersect)

    # bordo di incastro (2 mm dentro il corpo)
    rim = prism(cav_w + 1.6, cav_h + 1.6, P["radius"] - wall * 0.5, 0, 2.4, 1.0).translate(
        (bx - 0.8, by - 0.8, z0 - 2.4))
    rim -= prism(cav_w - 2.4, cav_h - 2.4, P["radius"] - wall * 0.9, 0, 3.0, 1.0).translate(
        (bx + 1.2, by + 1.2, z0 - 2.9))
    cover = cover + rim

    # griglia speaker + fori microfono (zona codec/amplificatore)
    spk_cx, spk_cy = bx + P["spk_x"], by + P["spk_y"]
    r = P["spk_d"] / 2
    step = 3.4
    n = int(r / step)
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            if math.hypot(i * step, j * step) <= r:
                cover = cover - cyl(1.6, z0 - 1, D + 1, spk_cx + i * step, spk_cy + j * step, 12)

    # fori del microfono: piccolo cluster attorno alla posizione dichiarata
    mx, my = bx + P["mic_x"], by + P["mic_y"]
    cover -= cyl(1.0, z0 - 1, D + 1, mx, my, 12)
    for k in range(P["mic_holes"]):
        dx = (k - (P["mic_holes"] - 1) / 2.0) * 1.6
        cover -= cyl(0.9, z0 - 1, D + 1, mx + dx, my, 10)

    # camera per lo speaker flottante: incasso sul lato interno del coperchio
    cover -= cyl(P["spk_d"] + 1.0, z0 - P["spk_depth"], z0, spk_cx, spk_cy, 40)

    # sfogo per il sensore di temperatura (in alto, lontano dalla griglia)
    for k in range(3):
        cover -= box(W * 0.62 + k * 4.0, H * 0.18, z0 - 1, W * 0.62 + k * 4.0 + 2.0, H * 0.82, D + 1)

    # appoggio posteriore: due piedini ai lati (al centro deve passare il suono del
    # microfono, che sta a 1 mm dal bordo)
    for fx0, fx1 in ((5.0, 15.0), (W - 15.0, W - 5.0)):
        cover = cover + box(fx0, 0, z0 - 1, fx1, P["foot_h"] + 2.0, D + P["foot_len"])
    return body, cover, W, H


def to_mesh(m):
    mesh = m.to_mesh()
    v = np.asarray(mesh.vert_properties, dtype=float)[:, :3]
    f = np.asarray(mesh.tri_verts, dtype=np.int64)
    return trimesh.Trimesh(vertices=v, faces=f, process=True)


def fit_plate():
    """Cornice sottile (2 mm) per verificare la dima prima di stampare tutto."""
    W = P["board_w"] + 2 * P["wall"] + 2 * P["clearance"]
    H = P["board_h"] + 2 * P["wall"] + 2 * P["clearance"]
    bx, by = P["wall"], P["wall"]
    plate = prism(W, H, P["radius"], 0, 2.0, 1.0)
    plate -= box(bx + P["win_x"], by + P["win_y"], -1,
                 bx + P["win_x"] + P["win_w"], by + P["win_y"] + P["win_h"], 3)
    hx0, hy0 = bx + P["hole_edge_x"], by + P["hole_edge_y"]
    for dx, dy in ((0, 0), (P["hole_pitch_x"], 0), (0, P["hole_pitch_y"]), (P["hole_pitch_x"], P["hole_pitch_y"])):
        plate -= cyl(2.6, -1, 3, hx0 + dx, hy0 + dy, 16)
    return plate


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", action="store_true")
    args = ap.parse_args()
    OUT.mkdir(exist_ok=True)
    front, back, W, H = build()
    mf, mb = to_mesh(front), to_mesh(back)
    for name, mesh in (("front", mf), ("back", mb)):
        path = OUT / f"enclosure_{name}.stl"
        mesh.export(path)
        print(f"{path.name}: {len(mesh.faces)} facce, volume {mesh.volume/1000:.1f} cm3, "
              f"bbox {mesh.extents[0]:.1f} x {mesh.extents[1]:.1f} x {mesh.extents[2]:.1f} mm")
    mp = to_mesh(fit_plate())
    mp.export(OUT / "enclosure_fit_plate.stl")
    print(f"enclosure_fit_plate.stl: dima 2 mm ({mp.volume/1000:.1f} cm3)")
    print(f"guscio: {W:.1f} x {H:.1f} x {P['depth']:.1f} mm")
    for name, mesh in (("front", mf), ("back", mb), ("fit", mp)):
        print(f"  {name}: watertight={mesh.is_watertight} volume={mesh.volume/1000:.1f} cm3")


if __name__ == "__main__":
    main()
