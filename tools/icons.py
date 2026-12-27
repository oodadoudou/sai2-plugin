import math, os, re, sys

NAMES = '''
PICKER pipette
COLORS palette
FILTERS wand-sparkles
PAINT brush
OUTPUT image-up
THEME paint-roller
ALERT triangle-alert
CARDS swatch-book
CONTRAST contrast
GRAY_CANVAS scan-eye
SUN sun
SUN_DIM sun-dim
IMAGE image
BOX box
BRUSHES paintbrush-vertical
REPEAT list-restart
SOUND volume-2
SOUND_LOW volume
SOUND_MID volume-1
SOUND_OFF volume-x
PENCIL pencil
NIB pen-tool
MARKER highlighter
MAGNET magnet
TURN compass
SOLO layers-2
UNLOCKED lock-open
ERASER eraser
FRAME_TURN rotate-3d
TIP mouse-pointer-2
THUMB picture-in-picture-2
VIDEO video
FILM film
SLICE scissors
CUP coffee
TICKET ticket
STATS chart-column
SETTINGS settings
SLIDERS sliders-horizontal
LEVELS chart-no-axes-column
CURVE spline
BALANCE scale
DROPLET droplet
BLEND blend
STEPS tally-4
HALF circle-slash-2
INVERT contrast
LUT grid-3x3
RAINBOW rainbow
WIND wind
ZOOM_BLUR expand
SPIN tornado
ROUTE route
APERTURE aperture
SMOOTH droplets
SPARKLE sparkle
SQUARE square
TILT mountain
AVERAGE equal
TRIANGLE triangle
GLOW lightbulb
MOSAIC grid-2x2
NOISE grip
FRINGE glasses
OUTLINE square-dashed
TREE tree-pine
OIL paintbrush
EDGES scan-line
EMBOSS stamp
DOTS ellipsis
VIGNETTE focus
FISH fish
WAVES waves
FOCUS_LINES loader
SPEED chevrons-right
PANELS layout-dashboard
BORDER frame
BUBBLE message-circle
RUB eraser
LIQUIFY hand
LAYER_EDIT layers-plus
LAYER_PEN square-pen
RECOLOR paint-bucket
WALL layout-grid
STAMP stamp
CANVAS_SIZE scaling
OPEN folder-open
FOLDER folder
SAVE save
EXPORT upload
IMPORT download
UNDO undo-2
REDO redo-2
PLUS plus
MINUS minus
TRASH trash-2
COPY copy
PASTE clipboard-paste
PLAY play
PAUSE pause
STOP square
RECORD circle-dot
MORE ellipsis
KEYBOARD keyboard
HELP circle-question-mark
REFRESH refresh-cw
RESET rotate-ccw
FLIP carets-to-axis-dashed-vertical
ROTATE rotate-cw-square
FIT maximize
TOP arrow-up-to-line
VIEW_ONE scan
CLOSE x
CHECK check
SEARCH search
TEXT type
MESH grid-3x3
MIRROR carets-to-axis-dashed-vertical
LAMP lamp
SPHERE circle
CUBE box
CYLINDER cylinder
HEAD user-round
HEAP mountain
SWELL circle-fading-plus
PINCH shrink
GRAB grab
FLATTEN align-vertical-justify-end
CREASE slash
NEGATE diff
ONION layers
BACKDROP wallpaper
EVEN align-horizontal-distribute-center
NINE grid-3x3
SAMPLES sparkles
MOVE_TO folder-input
COPY_TO folder-plus
UNGROUP folder-minus
RENAME pencil
HISTORY history
CLOCK timer
INK droplet
WHITE square
PLACE image-plus
EXPORT_ALL folder-output
COLUMNS columns-2
ROWS rows-2
FILL paint-bucket
MASK venetian-mask
PULL move-up-right
MOVE move-3d
TUBE spline
LATHE wine
CUT lasso
EYE eye
EYE_OFF eye-off
CONE cone
RING torus
PILL pill
PLATE rectangle-horizontal
UNITE squares-unite
SUBTRACT squares-subtract
APART ungroup
SHELL shirt
FEATHER feather
ECLIPSE eclipse
FACE smile
CENTRE crosshair
LAYERS layers
STEP_BACK step-back
STEP_NEXT step-forward
PINGPONG arrow-left-right
ONCE arrow-right-to-line
ACTIVITY activity
LEAF leaf
BELL bell
PULSE heart-pulse
BALLOON balloon
VIBRATE vibrate
FOLDER_PLUS folder-plus
FRAME_PLUS between-vertical-start
HOP own
'''
OWN = {'HOP': 'M3 21L21 21M4 17C5.5 5 12.5 5 14 17C14.8 11.5 18.6 11.5 20 17'}

def numbers(s):
    return [float(x) for x in re.findall(r'[-+]?(?:\d*\.\d+|\d+\.?)(?:e[-+]?\d+)?', s)]

def tokens(d):
    for op, rest in re.findall(r'([MmLlHhVvCcSsQqTtAaZz])([^MmLlHhVvCcSsQqTtAaZz]*)', d):
        if op in 'Aa':
            v, s = [], rest
            pattern = r'\s*,?\s*([-+]?(?:\d*\.\d+|\d+))\s*,?\s*([-+]?(?:\d*\.\d+|\d+))\s*,?\s*([-+]?(?:\d*\.\d+|\d+))\s*,?\s*([01])\s*,?\s*([01])\s*,?\s*([-+]?(?:\d*\.\d+|\d+))\s*,?\s*([-+]?(?:\d*\.\d+|\d+))'
            for m in re.finditer(pattern, s):
                v += [float(x) for x in m.groups()]
            yield op, v
        else:
            yield op, numbers(rest)

def arc(x1, y1, rx, ry, turn, large, sweep, x2, y2):
    if not rx or not ry:
        return [('L', [x2, y2])]
    t = math.radians(turn)
    c, s = math.cos(t), math.sin(t)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    a, b = c * dx + s * dy, -s * dx + c * dy
    grow = a * a / rx / rx + b * b / ry / ry
    if grow > 1:
        rx, ry = rx * math.sqrt(grow), ry * math.sqrt(grow)
    under = rx * rx * b * b + ry * ry * a * a
    k = math.sqrt(max(0, (rx * rx * ry * ry - under) / under)) if under else 0
    if large == sweep:
        k = -k
    p, q = k * rx * b / ry, -k * ry * a / rx
    cx, cy = c * p - s * q + (x1 + x2) / 2, s * p + c * q + (y1 + y2) / 2
    start = math.atan2((b - q) / ry, (a - p) / rx)
    span = math.atan2((-b - q) / ry, (-a - p) / rx) - start
    if sweep and span < 0:
        span += 2 * math.pi
    if not sweep and span > 0:
        span -= 2 * math.pi
    n = max(1, math.ceil(abs(span) / (math.pi / 2) - 1e-6))
    step, out = span / n, []
    h = 4 / 3 * math.tan(step / 4)
    at = lambda u, v: [cx + rx * u * c - ry * v * s, cy + rx * u * s + ry * v * c]
    for i in range(n):
        u, v = start + i * step, start + (i + 1) * step
        out.append(('C', at(math.cos(u) - h * math.sin(u), math.sin(u) + h * math.cos(u)) + at(math.cos(v) + h * math.sin(v), math.sin(v) - h * math.cos(v)) + at(math.cos(v), math.sin(v))))
    return out

def path(d):
    out, x, y, sx, sy, last = [], 0, 0, 0, 0, None
    for op, v in tokens(d):
        low, rel = op.lower(), op.islower()
        if low == 'z':
            out.append(('Z', [])); x, y, last = sx, sy, None
            continue
        size = {'m': 2, 'l': 2, 'h': 1, 'v': 1, 'c': 6, 's': 4, 'q': 4, 't': 2, 'a': 7}[low]
        for i in range(0, len(v), size):
            p = v[i:i + size]
            if low == 'h':
                p = [p[0] + (x if rel else 0), y]
            elif low == 'v':
                p = [x, p[0] + (y if rel else 0)]
            elif low == 'a':
                p = p[:5] + [p[5] + (x if rel else 0), p[6] + (y if rel else 0)]
            elif rel:
                p = [n + (y if j % 2 else x) for j, n in enumerate(p)]
            keep = None
            if low == 'm' and i == 0:
                out.append(('M', p)); sx, sy = p
            elif low in 'mlhv':
                out.append(('L', p))
            elif low == 'a':
                out += arc(x, y, *p)
            elif low in 'cs':
                if low == 's':
                    p = [2 * x - last[0], 2 * y - last[1]] + p if last else [x, y] + p
                out.append(('C', p)); keep = p[2:4]
            else:
                if low == 't':
                    p = ([2 * x - last[0], 2 * y - last[1]] if last else [x, y]) + p
                a, b, e, f = p
                out.append(('C', [x + (a - x) * 2 / 3, y + (b - y) * 2 / 3, e + (a - e) * 2 / 3, f + (b - f) * 2 / 3, e, f])); keep = [a, b]
            x, y = p[-2:]
            last = keep
    return out

def shape(kind, a):
    n = lambda k, d=0: float(a.get(k, d))
    if kind == 'path':
        return path(a['d'])
    if kind in ('circle', 'ellipse'):
        rx, ry = n('r') or n('rx'), n('r') or n('ry')
        return path(f"M{n('cx') - rx} {n('cy')}a{rx} {ry} 0 1 0 {2 * rx} 0a{rx} {ry} 0 1 0 {-2 * rx} 0z")
    if kind == 'rect':
        x, y, w, h = n('x'), n('y'), n('width'), n('height')
        r = min(n('rx', a.get('ry', 0)), w / 2, h / 2)
        return path(f'M{x + r} {y}h{w - 2 * r}a{r} {r} 0 0 1 {r} {r}v{h - 2 * r}a{r} {r} 0 0 1 {-r} {r}h{2 * r - w}a{r} {r} 0 0 1 {-r} {-r}v{2 * r - h}a{r} {r} 0 0 1 {r} {-r}z')
    if kind == 'line':
        return path(f"M{n('x1')} {n('y1')}L{n('x2')} {n('y2')}")
    if kind in ('polyline', 'polygon'):
        return path('M' + a['points'] + ('z' if kind == 'polygon' else ''))
    sys.exit('unknown shape ' + kind)

def read(folder, name):
    text = open(os.path.join(folder, name + '.mjs'), encoding='utf8').read()
    alias = re.search(r"export \{[^}]*\} from '\./([\w-]+)\.mjs'", text)
    if alias:
        return read(folder, alias[1])
    body = text[text.index('node: ['):text.index('};')]
    out = []
    for kind, attributes in re.findall(r'\[\s*"(\w+)",\s*\{(.*?)\}\s*\]', body, re.S):
        out += shape(kind, dict(re.findall(r'(\w+):\s*"([^"]*)"', attributes)))
    return out

def short(v):
    return f'{v:.2f}'.rstrip('0').rstrip('.').replace('-0.', '-.') if v < 0 else f'{v:.2f}'.rstrip('0').rstrip('.')

def main():
    folder, target = sys.argv[1:3]
    with open(target, 'w', encoding='utf8', newline='\n') as f:
        for line in NAMES.split('\n'):
            if line:
                name, source = line.split()
                f.write(f'ICON({name}, "' + (OWN.get(name) or ''.join(op + ' '.join(short(n) for n in v) for op, v in read(folder, source))) + '")\n')

main()
