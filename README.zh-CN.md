<p align="center">
  <img src="assets/readme/sai2-plugin-hero.svg" width="100%" alt="SAI2 Plugin">
</p>
<p align="center"><strong>在 PaintTool SAI Ver.2 里直接捏 3D、看烫金周边、加滤镜、按明度取色。</strong></p>
<p align="center">
  <a href="https://github.com/oodadoudou/sai2-plugin/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/oodadoudou/sai2-plugin?style=flat-square"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%2064--bit-lightgrey?style=flat-square">
  <img alt="PaintTool SAI Ver.2 2026.10.19" src="https://img.shields.io/badge/PaintTool%20SAI%20Ver.2-2026.10.19-lightgrey?style=flat-square">
</p>
<p align="center"><a href="README.md">English</a> | 简体中文</p>

<p align="center"><a href="#3d-模式">3D</a> · <a href="#周边">烫金周边</a> · <a href="#滤镜">滤镜</a> · <a href="#动画">动画</a> · <a href="#颜色">颜色</a> · <a href="#画画和导出">画画和导出</a> · <a href="#界面配色">界面配色</a> · <a href="#安装"><strong>安装</strong></a></p>

<p align="center">
  <img src="assets/readme/screenshots/goods-card.webp" width="61%" alt="狐狸和烫金月亮的立体卡慢慢转动">
  <img src="assets/readme/screenshots/goods-book.webp" width="36.5%" alt="烫了细金框的蝴蝶画册慢慢转动">
</p>

> [!IMPORTANT]
> 非官方插件，SYSTEMAX 不提供支持。只认一个版本：2026-10-19 的 64 位汉化版 PaintTool SAI Ver.2。不支持英文和日文原版。

---

### 3D 模式

捏一个大形，转到想要的角度，一键放进画布当新图层，照着画。

<p align="center">
  <img src="assets/readme/screenshots/3d.webp" width="100%" alt="3D 窗口，里面是一个抱着草莓的 Q 版猫耳女生，右边是她的部件列表">
</p>

<p align="center">
  <img src="assets/readme/screenshots/3d-looks.webp" width="100%" alt="同一个小人的灰模、线稿、颜色、赛璐璐和原色">
</p>

- **捏**：从球、方块或头模开始，也能打开现成的模型。支持笔压、左右对称和撤销。
- **上色和五官**：直接涂，把自己画的眼睛印上去，或者点一下得到整张脸，再用滑条调。
- **五种样子**：灰模、线稿、颜色、赛璐璐、原色。影子和线条都能调。
- **放进画布**：一键变成新图层。想换角度，转好再更新，原来那层直接换掉。

<details>
<summary>全部 3D 工具</summary>

- **从基本形开始**：球、方块、圆柱、圆锥、圆环、胶囊、平板、写实人头、漫画头，也可以打开 GLB、FBX、OBJ、STL、PLY 模型。
- **捏**：堆、膨胀、拉长、抓、抹平、压平、捏、刻线，支持笔压、左右对称和撤销。哪里要细节，用「加密」涂一下，只有那里变细。
- **上色和印花**：可以直接涂，也可以拖一下拉出两色渐变。眼睛画在普通图层上，点「印花」就按现在的角度印到模型上，画得多清楚就多清楚；之后随时能拖动、缩放、旋转、换图、删掉。
- **五官**：选中头，点「五官」，一套左右对称的眼睛、眉毛、嘴就印在脸上。眼睛大小、眼皮、虹膜、颜色过渡、睫毛、下眼线、眉毛、嘴角、腮红都有滑条，每样颜色都能换成 SAI2 当前色，也可以直接在脸上拖。喜欢的表情能存下来，换到别的头上。
- **分部件**：每个形状都是单独的部件，可以起名字，用模型上的手柄移动、旋转、缩放，还能隐藏、复制、镜像、合并、减去。打开「只动选中」，笔刷就不会碰到别的部件。
- **管子**：画一笔就是一缕头发、一条尾巴或一只手臂，之后拖圆点改弯度和粗细。「发片」画出来是扁的、带尖的头发。
- **轮廓**：画出想要的边线，模型就贴过去。
- **遮罩**：涂住不想动的地方，剩下的绕着遮罩边缘转，用来弯手臂、转脖子；遮住的地方还能变成有厚度的衣服。
- **陶轮和剪切**：画半边轮廓就转出花瓶、帽子；画一圈切掉一块，画一条线切成两半。
- **重铺表面**：大改之后点一下，表面重新变均匀，疏密自己定。
- **镜头和灯光**：随便转，也可以直接跳到正、侧、背、上和 3/4 角度；镜头从广角到长焦，灯光拖着走。
- **五种样子**：灰模看明暗，线稿拿来描，颜色直接用，赛璐璐是硬边影子，原色不受灯光影响，还能给模型加描线。影子的大小、软硬、颜色和线条粗细都能调。
- **阴影和光泽**：每个部件单独调，比如脸又平又哑光，头发照样有立体感。
- **放进画布**：可以合成一层，也可以把底色、影子、线条分成三层，都是一步撤销。想换角度，转好再点「更新图层」，原来那层直接换掉；也可以点「画布上转」，直接在画布上转模型。捏的时候还能把画布垫在后面对着看。
- **存下来**：可以存工程，也可以导出 OBJ、STL 给别的 3D 软件用。下次打开会接着上次的模型。选中以前放进画布的 3D 图层，点「取回模型」就能接着改。
- **动作**：打开「动作」，摆好一个姿势再加一个，中间的画面自动补出来。可以播放、换顺序、调快慢，镜头也能跟着动，满意了就放进时间轴变成动画。
- **转一圈**：模型转一圈，直接变成一段动画。

</details>

### 周边

把画直接套到立体的周边上，看看做出来是什么样。

<p align="center">
  <img src="assets/readme/screenshots/goods.webp" width="100%" alt="立体卡、画册、吧唧、立牌、信封、马克杯、手机壳、钥匙扣、抱枕、明信片、挂画和色纸，印着公版名画">
</p>

- **十五种**：立体卡、吧唧、精装书、平装本、信封、立牌、钥匙扣、镭射票、色纸、明信片、拍立得、挂画、马克杯、抱枕、手机壳。尺寸和摆法可以换。
- **烫金**：只烫一圈细框、只烫线条、只烫和前景色一样的地方，或者指定一个图层。金、银、玫瑰金、镭射，也能用画里自己的颜色。转起来，光会在金属上扫过去。
- **表面**：哑光、亮膜、镭射、细闪。立牌和钥匙扣会沿着画的轮廓切边。
- **导出**：图片可以透明底，动图存成 GIF 或 MP4。

### 滤镜

调色、模糊、特效、风格、漫画共 41 个，都能实时预览。「一览」会把滤镜并排套在你自己的画上，点哪个开哪个。

<p align="center">
  <img src="assets/readme/screenshots/filters.webp" width="100%" alt="滤镜一览，示例是梵高的《夜间露天咖啡座》">
</p>

<details>
<summary>全部滤镜</summary>

- **调色**：保明度调色、色阶、曲线、色彩平衡、自然饱和度、渐变映射、色调分离、二值化、反相，能读 `.cube` 颜色表。
- **模糊**：运动、缩放、旋转、路径、镜头、表面、移轴等。
- **特效和风格**：锐化、泛光、马赛克、杂色、色像差、描边、木刻、油画、铅笔素描、浮雕、网点、暗角、鱼眼、波浪、画框。
- **漫画**：集中线、速度线、分格、对话气泡，空图层上也能直接画。
- **液化和穿透橡皮**：用笔推动、膨胀、缩小、旋转画面，或者一次擦穿好几个图层。
- **可改图层**：描边和调色可以存成图层，随时回来改。

</details>

### 动画

名字里带「动画」的文件夹就是一段动画，里面一个图层是一帧。照常用 SAI2 的笔画，窗口跟着更新。

<p align="center">
  <img src="assets/readme/screenshots/animation.webp" width="54%" alt="动画窗口：预览、播放按钮和两行时间轴">
  <img src="assets/readme/screenshots/3d-turn.webp" width="43.5%" alt="猫耳女生慢慢转一圈">
</p>

- **时间轴**：每帧有缩略图，拖右边改停几格，拖动换顺序。可以同时有好几段，各自循环。
- **动一动**：一个图层直接变成飘动、摆动、呼吸、浮动、抖动、弹跳、转圈或淡入淡出，选好幅度和张数，一次撤销就能收回。
- **导出**：GIF、APNG、MP4、一张张 PNG，或者所有帧拼成一张图，背景可以透明，尺寸和循环次数自己选，也有表情包尺寸。

<details>
<summary>更多动画功能</summary>

- **画下一帧**：只显示正在画的那帧，前后几帧用红色和蓝色透出来当洋葱皮。
- **播放**：1 到 30 帧每秒，循环、来回或只放一次。
- **眨眼和移动**：眼睛图层一键变成眨眼；也可以在预览里把图层拖到别处、放大、转个角度，它就自己走过去，可以缓动、匀速或带点回弹，还能渐隐。
- **整段**：一次让所有帧都多停或少停，或者整段倒放。

</details>

### 颜色

<p align="center">
  <img src="assets/readme/screenshots/picker.webp" width="28.6%" alt="等明度色轮">
  <img src="assets/readme/screenshots/palette.webp" width="67.5%" alt="从画里提取的八个颜色">
</p>

- **取色**：方形、三角、等明度三种色轮。用等明度色轮换色相，明暗不变。HSV、RGB、LCH 滑条可以同时开，还能用放大镜取屏幕上任何地方的颜色。
- **混色**：前景色和背景色之间拉出一条色带，点哪里用哪里。油彩会让蓝加黄变绿，水彩越叠越深，墨水、光和均匀各有各的过渡。
- **色卡**：从画布或图片里提取主要颜色和占比，可以存下来、复制，或者变成渐变映射。
- **灰度**：开一个灰度小窗，或者把整个画布变成灰度，方便看素描关系。只改显示，不动画。

### 画画和导出

<p align="center">
  <img src="assets/readme/screenshots/references.webp" width="28.6%" alt="参考图">
  <img src="assets/readme/screenshots/showcase.webp" width="33.3%" alt="放进胶片框的画">
  <img src="assets/readme/screenshots/slice.webp" width="34.6%" alt="切成九张的画">
</p>

- **参考图**：把图片放在画布旁边，可以缩放、翻转、旋转、看灰度，也能直接从上面取色。
- **笔刷**：批量改名、分组，导入 `.abr`、`.sut`、`.sutg`、`.brush`、`.brushset`，导出时带上笔尖和纹理。每次改动前自动备份 SAI2 的笔刷设置。
- **动作**：录下一串操作，点一下或按快捷键就能重做。
- **缩时**：边画边录，导出 MP4。默认关闭，要自己打开。
- **切图**：按格子或自己拖的线切开，存成 PNG 或 JPG。
- **展示图**：胶片、唱片、播放器、车票、小票、环形，发图时直接套。

<details>
<summary>更多小功能</summary>

- **习惯**：一些小帮手，各有开关。移动图层时吸附中线、转画布时按固定角度停、按住图层只看这一层、鼠标处显示笔刷形状等。
- **落笔声**：铅笔、蘸水笔、马克笔、毛笔，三档音量。
- **绘画记录**：按天统计画了多久、多少笔、撤回几次、用了哪些笔刷。

</details>

### 界面配色

按部分改 SAI2 自己的界面颜色，边改边看；还能换字体。白天和夜间可以各用一套，也能导入、导出成文件。

<p align="center">
  <img src="assets/readme/screenshots/theme.webp" width="80%" alt="界面配色面板">
</p>

### 为什么用 SAI2 Plugin

- **不改 SAI2**：不动 `sai2.exe`，也不碰授权文件。只多放一个 DLL，删掉就和原来一样。
- **一步撤销**：滤镜和新图层都能一次撤回，也遵守选区和图层锁定。
- **只认对的版本**：遇到其他版本什么都不做。
- **不联网**：设置、色卡和录像都只留在你的电脑里。

### 安装

1. 从 [Releases](https://github.com/oodadoudou/sai2-plugin/releases/latest) 下载 `.zip` 并解压。
2. 关掉 SAI2，双击**安装.cmd**。如果没有自动找到 SAI2，就选 `sai2.exe` 所在的文件夹。
3. 打开 SAI2，菜单那一行会多出六个按钮。

安装前会先检查版本，对不上就不改任何文件。不想用了，关掉 SAI2，双击**卸载.cmd**。

万一 SAI2 打不开，按住 Shift 再打开它，插件就不会加载。

### 在哪里

SAI2 菜单那一行的右边会多出六个按钮。

| 按钮 | 里面 |
| --- | --- |
| 取色 | 色轮、混色、屏幕取色 |
| 颜色 | 色卡、灰度 |
| 滤镜 | 全部滤镜、液化、可改图层、盖印、画布大小 |
| 画画 | 参考图、笔刷、动作、3D、习惯、落笔声 |
| 成品 | 缩时、动画、切图、展示图、周边、绘画记录 |
| 配色 | 界面颜色、字体，以及显示哪些按钮 |

<img src="assets/readme/screenshots/menus.webp" width="100%" alt="滤镜菜单和画画菜单">

### 从源码编译

把 [Zig](https://ziglang.org/) 放到 `.devtools/zig/`，然后：

```powershell
tools\build.ps1 test       # 跑测试
tools\build.ps1 ui         # 不开 SAI2，画出所有菜单和窗口
tools\build.ps1 release    # 得到 build\mscms.dll
```

把 `build\mscms.dll` 和 `installer` 里的文件放在一起，就能安装自己编译的版本。

自己的配色可以写进 `src/core/my_themes.inc`，写法和 `builtin.inc` 一样。Git 会忽略这个文件。

加载方式参考了 [SAI2-RefBoard](https://github.com/lebepoho-design/SAI2-RefBoard)（[MIT](licenses/SAI2-RefBoard.txt)）。图标来自 [Lucide](https://lucide.dev)（[ISC](licenses/Lucide.txt)）。油彩混色的算法来自 [spectral.js](https://github.com/rvanwijnen/spectral.js)（[MIT](licenses/spectral.js.txt)）。滤镜截图里的画是梵高的《夜间露天咖啡座》；周边和其他截图里的画来自克利夫兰艺术博物馆的 [Open Access](https://www.clevelandart.org/open-access)（CC0），作者是 Mary Altha Nims、Pieter Holsteyn II、Balthasar van der Ast、Ohara Koson、Henri Charles Guérard、Utagawa Hiroshige、Pierre-Joseph Redouté 和河锅晓斋。
