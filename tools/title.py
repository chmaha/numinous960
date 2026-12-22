import os, sys, math
import uharfbuzz as hb
from fontTools.ttLib import TTFont
from fontTools.pens.basePen import BasePen

DEV = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = os.path.expanduser(os.environ.get('TITLE_FONT', '~/.fonts/Fonts by Womxn/leaguespartan-bold-webfont.TTF'))
STRINGS = [(sys.argv[1], 0), (sys.argv[2], 1)] if len(sys.argv) > 2 else [('Numinous960', 0), ('Convolution Reverb', 1)]
OUT = sys.argv[3] if len(sys.argv) > 3 else 'ambience'
TOL = 3.0


class Flat(BasePen):
    def __init__(self, gs, ox):
        super().__init__(gs)
        self.ox = ox
        self.contours = []
        self.cur = []

    def _moveTo(self, p):
        self.cur = [p]

    def _lineTo(self, p):
        self.cur.append(p)

    def _curveToOne(self, p1, p2, p3):
        p0 = self.cur[-1]
        m = max(abs(p0[0] - 2 * p1[0] + p2[0]), abs(p0[1] - 2 * p1[1] + p2[1]), abs(p1[0] - 2 * p2[0] + p3[0]), abs(p1[1] - 2 * p2[1] + p3[1]))
        n = max(1, int(math.ceil((0.75 * m / TOL) ** 0.5)))
        for i in range(1, n + 1):
            t = i / n; u = 1 - t
            self.cur.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
                             u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]))

    def _qCurveToOne(self, p1, p2):
        p0 = self.cur[-1]
        m = max(abs(p0[0] - 2 * p1[0] + p2[0]), abs(p0[1] - 2 * p1[1] + p2[1]))
        n = max(1, int(math.ceil((0.25 * m / TOL) ** 0.5)))
        for i in range(1, n + 1):
            t = i / n; u = 1 - t
            self.cur.append((u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0], u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]))

    def _closePath(self):
        if len(self.cur) > 2:
            self.contours.append(self.cur)
        self.cur = []

    _endPath = _closePath


def shape(text):
    blob = hb.Blob.from_file_path(FONT)
    face = hb.Face(blob)
    font = hb.Font(face)
    buf = hb.Buffer()
    buf.add_str(text)
    buf.guess_segment_properties()
    hb.shape(font, buf, {'kern': True, 'liga': True})
    return buf.glyph_infos, buf.glyph_positions


def main():
    tt = TTFont(FONT)
    upm = tt['head'].unitsPerEm
    gs = tt.getGlyphSet()
    from fontTools.pens.boundsPen import BoundsPen
    bp = BoundsPen(gs); gs['B'].draw(bp); cap = bp.bounds[3] / upm
    order = tt.getGlyphOrder()
    out = []
    lines = []
    for text, sid in STRINGS:
        infos, poss = shape(text)
        x = 0
        edges = []
        for inf, pos in zip(infos, poss):
            name = order[inf.codepoint]
            pen = Flat(gs, x)
            gs[name].draw(pen)
            for c in pen.contours:
                pts = [((x + pos.x_offset + px) / upm, (pos.y_offset + py) / upm) for px, py in c]
                for i in range(len(pts)):
                    a, b = pts[i], pts[(i + 1) % len(pts)]
                    if abs(a[1] - b[1]) > 1e-9:
                        edges.append((a, b))
            x += pos.x_advance
        adv = x / upm
        out.append((sid, edges, adv))
    off = 0
    lines.append('function gtitle_data() (')
    for sid, edges, adv in out:
        ys = [v[1] for e in edges for v in e]
        lines.append('  TTO[%d] = %d; TTN[%d] = %d; TTW[%d] = %s; TTY0[%d] = %s; TTY1[%d] = %s;' % (
            sid, off, sid, len(edges), sid, fmt(adv), sid, fmt(min(ys)), sid, fmt(max(ys))))
        row = []
        for (a, b) in edges:
            row.append('ttedge(%s, %s, %s, %s);' % (fmt(a[0]), fmt(a[1]), fmt(b[0]), fmt(b[1])))
            if len(row) == 6:
                lines.append('  ' + ' '.join(row)); row = []
        if row:
            lines.append('  ' + ' '.join(row))
        off += len(edges)
    lines.append('  TTCAP = %s;' % fmt(cap))
    lines.append(');')
    cc = ['static const int kTitleOff[2] = { %d, %d };' % (0, len(out[0][1])),
          'static const int kTitleNum[2] = { %d, %d };' % (len(out[0][1]), len(out[1][1])),
          'static const float kTitleW[2] = { %s, %s };' % (fmt(out[0][2]), fmt(out[1][2]))]
    y0s, y1s = [], []
    for sid, edges, adv in out:
        ys = [v[1] for e in edges for v in e]
        y0s.append(fmt(min(ys))); y1s.append(fmt(max(ys)))
    cc.append('static const float kTitleY0[2] = { %s };' % ', '.join(y0s))
    cc.append('static const float kTitleY1[2] = { %s };' % ', '.join(y1s))
    cc.append('static const float kTitleCap = %s;' % fmt(cap))
    flat = [(fmt(c) + 'f' if '.' in fmt(c) else fmt(c) + '.0f') for sid, edges, adv in out for (a, b) in edges for c in (a[0], a[1], b[0], b[1])]
    cc.append('static const float kTitleEdges[] = {')
    for i in range(0, len(flat), 12):
        cc.append('    ' + ', '.join(flat[i:i + 12]) + ',')
    cc.append('};')
    open(DEV + '/src/gui/title.inc', 'w').write('\n'.join(cc) + '\n')
    print('edges', [len(e) for _, e, _ in out], 'cap', cap, 'adv', [round(a, 3) for _, _, a in out])


def fmt(v):
    s = '%.4f' % v
    s = s.rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


if __name__ == '__main__':
    main()
