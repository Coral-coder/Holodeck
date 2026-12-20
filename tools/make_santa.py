#!/usr/bin/env python3
"""Draws the original Santa sleigh sprite sheet (4 gallop frames, stacked) as SVG.
Render: rsvg-convert -w 1024 santa.svg -o ../assets/sprites/santa.png"""
import math, sys

def rot(pts, ang, cx, cy):
    c, s = math.cos(ang), math.sin(ang)
    return [(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c) for x, y in pts]

def leg(x, y, a1, l1, a2, l2, w, col):
    kx, ky = x + math.cos(a1) * l1, y + math.sin(a1) * l1
    hx, hy = kx + math.cos(a2) * l2, ky + math.sin(a2) * l2
    return (f'<path d="M{x:.1f},{y:.1f} L{kx:.1f},{ky:.1f} L{hx:.1f},{hy:.1f}" stroke="{col}" stroke-width="{w}" '
            f'fill="none" stroke-linecap="round" stroke-linejoin="round"/>'
            f'<circle cx="{hx:.1f}" cy="{hy:.1f}" r="{w*0.62:.1f}" fill="#2b1a10"/>')

def reindeer(ox, oy, phase, scale=1.0):
    g = [f'<g transform="translate({ox:.1f},{oy:.1f}) scale({scale})">']
    s = math.sin(phase)
    d2r = math.pi / 180
    # far legs (darker)
    g.append(leg(-24, 8, (160 - 18 * s) * d2r, 20, (175 - 10 * s) * d2r, 18, 6, '#4d2c17'))
    g.append(leg(28, 8, (35 + 18 * s) * d2r, 20, (15 + 12 * s) * d2r, 20, 7, '#4d2c17'))
    # body
    g.append('<ellipse cx="0" cy="0" rx="44" ry="19" transform="rotate(-8)" fill="url(#fur)"/>')
    g.append('<ellipse cx="2" cy="9" rx="30" ry="7" transform="rotate(-8)" fill="#d8b183" opacity="0.85"/>')
    g.append('<path d="M-38,-6 C-20,-22 20,-24 40,-10" stroke="#ffd9a6" stroke-width="2.2" fill="none" opacity="0.55"/>')
    # tail
    g.append('<ellipse cx="44" cy="-12" rx="7" ry="4" transform="rotate(-30 44 -12)" fill="#f6efe4"/>')
    # neck and head
    g.append('<path d="M-20,-12 C-38,-26 -46,-38 -52,-48 L-38,-54 C-32,-42 -22,-28 -6,-18 Z" fill="url(#fur)"/>')
    g.append('<ellipse cx="-54" cy="-52" rx="14" ry="9" transform="rotate(-18 -54 -52)" fill="#93603a"/>')
    g.append('<ellipse cx="-68" cy="-46" rx="10" ry="6" transform="rotate(-10 -68 -46)" fill="#a87047"/>')
    g.append('<circle cx="-76" cy="-47" r="3" fill="#2b1a10"/>')
    g.append('<circle cx="-56" cy="-55" r="2" fill="#1a0f08"/>')
    g.append('<path d="M-46,-58 L-38,-70 L-40,-56 Z" fill="#7a4a2a"/>')
    # antlers
    a = 'stroke="#e9cf98" stroke-width="3.6" fill="none" stroke-linecap="round"'
    a2 = 'stroke="#c9ad78" stroke-width="3.2" fill="none" stroke-linecap="round"'
    g.append(f'<path d="M-46,-60 C-46,-76 -38,-88 -24,-94 M-44,-74 L-56,-86 M-38,-85 L-44,-100 M-31,-90 L-28,-104" {a2} transform="translate(7,1)"/>')
    g.append(f'<path d="M-50,-60 C-50,-76 -42,-88 -28,-94 M-48,-74 L-60,-86 M-42,-85 L-48,-100 M-35,-90 L-32,-104" {a}/>')
    # near legs
    g.append(leg(-22, 10, (150 - 22 * s) * d2r, 21, (172 - 14 * s) * d2r, 19, 7, '#7a4a2a'))
    g.append(leg(30, 10, (30 + 22 * s) * d2r, 21, (8 + 14 * s) * d2r, 21, 8, '#7a4a2a'))
    # harness with bells
    g.append('<path d="M-28,-16 C-34,-2 -32,10 -24,16" stroke="#c4162a" stroke-width="6" fill="none"/>')
    for i, (bx, by) in enumerate([(-33, -6), (-32, 4), (-28, 12)]):
        g.append(f'<circle cx="{bx}" cy="{by}" r="3.2" fill="#f5c84c" stroke="#a57b1a" stroke-width="0.8"/>')
    g.append('</g>')
    return ''.join(g)

def sleigh(ox, oy):
    return f'''<g transform="translate({ox},{oy})">
  <ellipse cx="200" cy="-20" rx="36" ry="33" fill="#6e4524"/>
  <ellipse cx="192" cy="-30" rx="22" ry="12" fill="#86562e" opacity="0.6"/>
  <rect x="172" y="-62" width="20" height="18" rx="2" fill="#2f7a3a" transform="rotate(-12 182 -53)"/>
  <rect x="181" y="-67" width="4" height="18" fill="#f5d36b" transform="rotate(-12 182 -53)"/>
  <rect x="198" y="-66" width="22" height="20" rx="2" fill="#2a56c4" transform="rotate(10 209 -56)"/>
  <rect x="206" y="-70" width="5" height="22" fill="#f2f2f2" transform="rotate(10 209 -56)"/>
  <rect x="216" y="-50" width="16" height="14" rx="2" fill="#c41a3a" transform="rotate(22 224 -43)"/>
  <!-- Santa -->
  <ellipse cx="128" cy="-12" rx="36" ry="32" fill="#d01e2e"/>
  <path d="M100,-36 C112,-48 146,-48 158,-34" stroke="#fff6ec" stroke-width="9" fill="none" stroke-linecap="round"/>
  <rect x="96" y="-6" width="64" height="9" fill="#1d1d1d"/>
  <rect x="122" y="-8" width="13" height="13" fill="none" stroke="#f2c14e" stroke-width="3"/>
  <circle cx="122" cy="-58" r="16" fill="#f1c2a0"/>
  <path d="M104,-56 C104,-30 116,-18 124,-16 C134,-18 142,-30 140,-54 C132,-46 112,-46 104,-56 Z" fill="#fbfbfb"/>
  <path d="M110,-54 C114,-50 120,-50 124,-54 C128,-50 134,-50 136,-54" stroke="#e8e8e8" stroke-width="4" fill="none"/>
  <circle cx="113" cy="-62" r="2.2" fill="#2a1a12"/>
  <circle cx="106" cy="-57" r="3.4" fill="#e89a86"/>
  <path d="M106,-70 C112,-90 140,-96 162,-86 L150,-70 Z" fill="#d01e2e"/>
  <rect x="102" y="-74" width="48" height="10" rx="5" fill="#fff6ec"/>
  <circle cx="164" cy="-86" r="7.5" fill="#fff6ec"/>
  <path d="M104,-22 C92,-18 80,-12 68,-8" stroke="#d01e2e" stroke-width="12" fill="none" stroke-linecap="round"/>
  <path d="M84,-14 L78,-10" stroke="#fff6ec" stroke-width="12" stroke-linecap="butt"/>
  <circle cx="64" cy="-7" r="7" fill="#1d1d1d"/>
  <!-- sleigh body -->
  <path d="M30,8 C28,-14 44,-22 70,-20 L178,-20 C214,-22 236,-46 246,-74 C268,-64 268,-6 238,22 L62,26 C42,26 32,20 30,8 Z" fill="url(#red)"/>
  <path d="M34,-4 C40,-16 54,-20 70,-20 L178,-20 C214,-22 236,-46 246,-74" stroke="#f2c14e" stroke-width="4" fill="none" stroke-linecap="round"/>
  <path d="M70,4 C90,-10 110,10 130,-2 C150,-14 170,8 190,-4" stroke="#f2c14e" stroke-width="2.5" fill="none" opacity="0.9"/>
  <path d="M232,-30 C244,-26 246,-12 236,-6 C228,-2 222,-12 230,-16" stroke="#f2c14e" stroke-width="2.5" fill="none"/>
  <!-- runners -->
  <path d="M70,26 L70,44 M140,26 L140,44 M210,24 L210,44" stroke="#d9a93c" stroke-width="5" stroke-linecap="round"/>
  <path d="M250,40 C262,40 266,30 258,26 M250,44 L20,44 C-4,44 -10,24 6,18 C18,14 24,26 14,30" stroke="#f2c14e" stroke-width="5" fill="none" stroke-linecap="round" stroke-linejoin="round"/>
</g>'''

def frame(f):
    ph = f * math.pi / 2
    y0 = 256 * f
    out = [f'<g transform="translate(0,{y0})">']
    xs = [100, 255, 410, 565]
    ys = [130 + 7 * math.sin(ph + i * 0.9) for i in range(4)]
    sy = 136 + 4 * math.sin(ph + 3.6)
    # tug line from sleigh through the team
    pts = ' '.join(f'{x - 26:.1f},{y + 2:.1f}' for x, y in zip(xs, ys))
    out.append(f'<polyline points="{pts} 725,{sy - 6:.1f}" stroke="#e2bd5c" stroke-width="2.2" fill="none"/>')
    for i in range(4):
        out.append(reindeer(xs[i], ys[i], ph + i * 1.3, 1.0))
    out.append(sleigh(690, sy))
    out.append('</g>')
    return ''.join(out)

svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">',
       '<defs><linearGradient id="fur" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#a5703f"/><stop offset="1" stop-color="#6a3f22"/></linearGradient>',
       '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#e8323f"/><stop offset="1" stop-color="#8e0f1c"/></linearGradient></defs>']
for f in range(4):
    svg.append(frame(f))
svg.append('</svg>')
open(sys.argv[1] if len(sys.argv) > 1 else 'santa.svg', 'w').write('\n'.join(svg))
