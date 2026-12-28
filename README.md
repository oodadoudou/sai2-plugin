<p align="center">
  <img src="assets/readme/sai2-plugin-hero.svg" width="100%" alt="SAI2 Plugin">
</p>
<p align="center"><strong>Sculpt in 3D, preview your art as foil-stamped merch, run filters and pick colours by lightness without leaving PaintTool SAI Ver.2.</strong></p>
<p align="center">
  <a href="https://github.com/oodadoudou/sai2-plugin/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/oodadoudou/sai2-plugin?style=flat-square"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%2064--bit-lightgrey?style=flat-square">
  <img alt="PaintTool SAI Ver.2 2026.10.19" src="https://img.shields.io/badge/PaintTool%20SAI%20Ver.2-2026.10.19-lightgrey?style=flat-square">
</p>
<p align="center">English | <a href="README.zh-CN.md">简体中文</a></p>

<p align="center"><a href="#3d-mode">3D</a> · <a href="#merch">Foil merch</a> · <a href="#filters">Filters</a> · <a href="#animation">Animation</a> · <a href="#colour">Colour</a> · <a href="#painting-and-export">Painting and export</a> · <a href="#interface-colours">Interface colours</a> · <a href="#installation"><strong>Install</strong></a></p>

<p align="center">
  <img src="assets/readme/screenshots/goods-card.webp" width="61%" alt="A folded card with a fox and a gold foil moon, turning slowly">
  <img src="assets/readme/screenshots/goods-book.webp" width="36.5%" alt="A book with a butterfly and a thin gold frame, turning slowly">
</p>

> [!IMPORTANT]
> Unofficial and not supported by SYSTEMAX. It works with one build only: the Chinese-localised 64-bit PaintTool SAI Ver.2 of 2026-10-19. The original English and Japanese builds are not supported. The plug-in's own menus are in Chinese.

---

### 3D mode

Shape a rough model, turn it to the angle you need and put it on the canvas as a new layer to draw over.

<p align="center">
  <img src="assets/readme/screenshots/3d.webp" width="100%" alt="The 3D window with a chibi cat-eared girl holding a strawberry, and the list of her parts on the right">
</p>

<p align="center">
  <img src="assets/readme/screenshots/3d-looks.webp" width="100%" alt="The same figure as grey clay, as lines, in full colour, in cel shading and in plain colour">
</p>

- **Sculpt** — start from a ball, a box or a head, or open a model you have. With pen pressure, left-right symmetry and undo.
- **Colour and faces** — paint it, print eyes you drew yourself, or get a whole face with one click and adjust it with sliders.
- **Five looks** — grey clay, lines, full colour, cel shading and plain colour, with adjustable shadows and lines.
- **Onto the canvas** — one click makes a new layer. Turn the model later and update that same layer.

<details>
<summary>All 3D tools</summary>

- **Start from a shape** — ball, cube, cylinder, cone, ring, capsule, plate, a realistic head or a manga head, or open a GLB, FBX, OBJ, STL or PLY model.
- **Sculpt** — build up, inflate, pull out, grab, smooth, flatten, pinch and crease, with pen pressure, left-right symmetry and undo. Go over a spot with 「加密」 to give just that spot more detail.
- **Colour and print** — paint it, or drag a two-colour fade across a part. Draw an eye on an ordinary layer and 「印花」 (print) puts it on the model from where you look, as sharp as you drew it. Drag, scale, turn, swap or delete it at any time.
- **Faces** — pick a head, click 「五官」 (face), and a matching pair of eyes, brows and a mouth is printed on it. Sliders change the size of the eyes, the lids, irises and how softly their colours blend, lashes, brows, mouth and blush; every colour can become SAI2's current one; or drag the features right on the face. Save an expression you like and put it on another head.
- **Work in parts** — each shape is its own part with its own name. Move, turn and scale it with handles on the model; hide, copy, mirror, merge or subtract it. 「只动选中」 keeps the brushes on the part you picked.
- **Draw tubes** — one stroke makes a strand of hair, a tail or an arm. Drag its points later to bend it or change how thick it is. 「发片」 makes flat locks of hair with a pointed tip.
- **Reshape by outline** — draw the edge you want and 「轮廓」 pulls the model to it.
- **Mask** — cover what must stay still, then turn the rest around the edge of the mask to pose an arm or a neck. A masked area can also become clothing with its own thickness.
- **Turn and cut** — draw half an outline to get a vase or a hat; draw a loop to cut a piece off, or a line to cut it in two.
- **Even it out** — one button lays the surface anew after big changes, as fine as you set it.
- **Camera and light** — turn freely or jump to front, side, back, top and three-quarter views, change the lens from wide to long, and drag the light around.
- **Five looks** — grey clay for light and shade, clean lines for tracing, full colour, cel shading with a hard shadow, or the plain colours without any light. Shadow size, softness, colour and line weight are adjustable.
- **Shadow and gloss** — set for each part on its own, so a face can be flat and matte while the hair keeps its depth.
- **Onto the canvas** — as one layer, or as flat colour, shadow and lines on three separate layers. Either way it is one undo step. To change the angle later, turn the model and click 「更新图层」 (update layer): the same layer is redrawn in place. Or turn the model right on the canvas with 「画布上转」. Your canvas can also show behind the model while you work.
- **Keep it** — save the project, or export OBJ or STL for other 3D programs. The last model is there again next time. Pick a 3D layer you placed earlier and 「取回模型」 brings its model back.
- **Poses** — with 「动作」 on, shape the model, add another pose, and the frames in between are worked out for you. Play it, reorder the poses, choose the pace, let the camera move along, then send it to the timeline as an animation.
- **Turntable** — one full turn of the model becomes an animation.

</details>

### Merch

Put your picture on real things in 3D and see how they would turn out.

<p align="center">
  <img src="assets/readme/screenshots/goods.webp" width="100%" alt="A folded card, book, badge, standee, envelope, mug, phone case, key ring, pillow, postcards, hanging scroll and art board, printed with public domain art">
</p>

- **Fifteen things** — folded card, badge, hardcover, paperback, envelope, acrylic standee, key ring, holographic ticket, art board, postcard, instant photo, hanging scroll, mug, pillow and phone case, in several sizes and poses.
- **Foil** — a thin frame, just the lines, everywhere close to the foreground colour, or a layer you choose. Gold, silver, rose gold, holographic, or the picture's own colours. Light sweeps over the metal as it turns.
- **Surface** — matte, gloss, holographic or glitter. Standees and key rings are cut along the outline of the picture.
- **Export** — a picture, with a clear background if you want one, or a GIF or MP4 of it turning.

### Filters

41 filters for colour, blur, effects, styles and comics, all with a live preview. The overview shows them side by side on your own picture; click one to open it.

<p align="center">
  <img src="assets/readme/screenshots/filters.webp" width="100%" alt="The overview: filters applied to Van Gogh's Café Terrace at Night">
</p>

<details>
<summary>All filters</summary>

- **Colour** — hue shift that keeps the lightness, levels, curves, colour balance, vibrance, gradient maps, posterise, threshold, invert and `.cube` colour tables.
- **Blur** — motion, zoom, spin, path, lens, surface, tilt-shift and more.
- **Effects and styles** — sharpen, glow, mosaic, grain, colour fringe, outline, woodcut, oil, pencil, emboss, halftone, vignette, fisheye, waves and frames.
- **Comics** — focus lines, speed lines, panels and speech bubbles, also on an empty layer.
- **Liquify and rub-through eraser** — push, swell, shrink and twirl with a brush, or erase through several layers at once.
- **Editable layers** — keep an outline or a colour adjustment as a layer and change it later.

</details>

### Animation

A folder with 「动画」 (animation) in its name is an animation, and each layer in it is a frame. Paint with SAI2's own brushes; the window follows.

<p align="center">
  <img src="assets/readme/screenshots/animation.webp" width="54%" alt="The animation window: preview, playback buttons and a timeline with two rows">
  <img src="assets/readme/screenshots/3d-turn.webp" width="43.5%" alt="The cat-eared girl turning slowly">
</p>

- **Timeline** — a thumbnail for every frame. Drag its right edge to hold it longer, drag the frame to move it. Several animations can run side by side, each on its own loop.
- **Motion** — turns one layer into flowing, swinging, breathing, floating, shaking, bouncing, spinning or fading frames. Choose how strong and how many; one undo takes it all back.
- **Export** — GIF, APNG, MP4, separate PNGs or all frames on one sprite sheet, with a clear background if you want one, in the size and number of loops you choose, sticker size included.

<details>
<summary>More about animation</summary>

- **The next drawing** — only the frame you are on shows, with the ones before and after it as red and blue onion skin.
- **Playback** — 1 to 30 frames a second, looping, back and forth, or once.
- **Blink and move** — turn an eye layer into a blink, or drag, resize and turn a layer in the preview and it travels there, easing, steady or springy, with a fade if you like.
- **The whole row** — hold every frame longer or shorter at once, or play the animation backwards.

</details>

### Colour

<p align="center">
  <img src="assets/readme/screenshots/picker.webp" width="28.6%" alt="The colour picker with the equal-lightness wheel">
  <img src="assets/readme/screenshots/palette.webp" width="67.5%" alt="Eight colours taken from a painting">
</p>

- **Picker** — square, triangle or equal-lightness wheel, where hue can change while light and shade stay. HSV, RGB and LCH sliders can be open together, and a magnifier picks colours anywhere on the screen.
- **Mixing** — a strip runs from the foreground to the background colour; click any point to use it. Oil turns blue and yellow into green, watercolour gets deeper where colours overlap, and ink, light and even each blend their own way.
- **Palette** — takes the main colours from the canvas or a picture, with their share. Keep them, copy them or turn them into a gradient map.
- **Grey view** — a small grey copy of the canvas, or the whole canvas in grey, to check values. The picture itself never changes.

### Painting and export

<p align="center">
  <img src="assets/readme/screenshots/references.webp" width="28.6%" alt="The reference board">
  <img src="assets/readme/screenshots/showcase.webp" width="33.3%" alt="A painting in a film frame">
  <img src="assets/readme/screenshots/slice.webp" width="34.6%" alt="A painting cut into nine tiles">
</p>

- **References** — a board for pictures beside the canvas: zoom, flip, turn, view in grey and pick colours from them.
- **Brushes** — rename many at once, sort into groups, import `.abr`, `.sut`, `.sutg`, `.brush` and `.brushset`, and share your own with their tips and textures. SAI2's brush settings are backed up before every change.
- **Actions** — record a series of steps and replay it with one click or a shortcut.
- **Time-lapse** — records while you paint and exports MP4. Off until you turn it on.
- **Slices** — cut the canvas into a grid or along your own lines, as PNG or JPG.
- **Showcase** — film, record, player, ticket, receipt and ring templates for posting.

<details>
<summary>More small helpers</summary>

- **Habits** — small helpers, each with its own switch: snap a moved layer to the middle of the canvas, turn the view in steps, hold a layer to see only that one, show the brush shape at the pointer, and more.
- **Pen sounds** — pencil, nib, marker or brush, in three volumes.
- **Drawing diary** — time, strokes, undos and the brushes you used, by day.

</details>

### Interface colours

Recolour SAI2's own interface part by part with a live preview, change its font, keep a set for light and one for dark, and import or export them as files.

<p align="center">
  <img src="assets/readme/screenshots/theme.webp" width="80%" alt="The panel for SAI2's interface colours">
</p>

### Why SAI2 Plugin

- **SAI2 stays as it is** — `sai2.exe` and the licence file are never changed. One DLL is added, and removing it restores everything.
- **One undo step** — filters and new layers can be taken back at once, and respect the selection and layer locks.
- **Careful with versions** — with any other build it does nothing at all.
- **Private** — it never goes online. Settings, palettes and recordings stay on your computer.

### Installation

1. Download the `.zip` from [Releases](https://github.com/oodadoudou/sai2-plugin/releases/latest) and extract it.
2. Close SAI2, then double-click **安装.cmd** (install). If it does not find SAI2, choose the folder that contains `sai2.exe`.
3. Open SAI2. The six buttons are in the menu row.

The installer checks the build first and changes nothing if it does not match. To remove the plug-in, close SAI2 and double-click **卸载.cmd** (uninstall).

If SAI2 ever has trouble starting, hold Shift while opening it: the plug-in then stays off.

### Where to find it

Six buttons sit at the right end of SAI2's menu row.

| Button | Inside |
| --- | --- |
| 取色 Pick | Colour picker, mixing, screen picker |
| 颜色 Colour | Palette, grey view |
| 滤镜 Filters | All filters, liquify, editable layers, stamp visible, canvas size |
| 画画 Paint | References, brushes, actions, 3D, habits, pen sounds |
| 成品 Finish | Time-lapse, animation, slices, showcase, merch, diary |
| 配色 Theme | Interface colours, font, and which buttons to show |

<img src="assets/readme/screenshots/menus.webp" width="100%" alt="The filter menu and the painting menu">

### Development

Put [Zig](https://ziglang.org/) into `.devtools/zig/`, then:

```powershell
tools\build.ps1 test       # the tests
tools\build.ps1 ui         # pictures of every menu and window, without SAI2
tools\build.ps1 release    # build\mscms.dll
```

To install your own build, copy `build\mscms.dll` next to the files in `installer`.

Colour sets of your own can go into `src/core/my_themes.inc`, written like those in `builtin.inc`. Git ignores that file.

Loading follows [SAI2-RefBoard](https://github.com/lebepoho-design/SAI2-RefBoard) ([MIT](licenses/SAI2-RefBoard.txt)). Icons come from [Lucide](https://lucide.dev) ([ISC](licenses/Lucide.txt)). Oil mixing uses the maths of [spectral.js](https://github.com/rvanwijnen/spectral.js) ([MIT](licenses/spectral.js.txt)). The painting in the filter screenshot is Van Gogh's *Café Terrace at Night*. The art on the merch and in the other screenshots comes from the Cleveland Museum of Art's [Open Access](https://www.clevelandart.org/open-access) collection (CC0): Mary Altha Nims, Pieter Holsteyn II, Balthasar van der Ast, Ohara Koson, Henri Charles Guérard, Utagawa Hiroshige, Pierre-Joseph Redouté and Kawanabe Kyōsai.
