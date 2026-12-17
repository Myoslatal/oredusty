# 外部内容：纯 ecfg 内容包与模组包

本体只做**核心逻辑**（tilemap、渲染、文字、传输、注册表、沙盒）。内容——定义与逻辑——从外部加载，
有三种形式，按需要选（此外，**游戏自己带的内容**放在 `games/mine/content/`，永远是加载顺序的第一段）：

| 形式 | 是什么 | 能带代码吗 |
|---|---|---|
| **内容包**（纯 ecfg） | **一个目录**：若干 `.ecfg` 内容文件 + 它们的资源，可选一个 `pack.ecfg` 说明自己是谁 | 不能 |
| **模组包** | 一个目录 + `mod.ecfg` 清单 + 若干内容文件 + 可选的共享库 | 能（C ABI，见 §3） |
| **代码表模组** | 一个 `.codetab` 文件（编好的 C++），启动时与本体合并 | 能，而且是**同一门 C++**（§3.5、[`TABLES.md`](TABLES.md)） |

大多数内容只需要第一种；需要"跑点什么"（按参数生成内容、将来挂 tick 钩子）时用第二种；需要**改本体自己
的函数或类**时用第三种——`dlopen` 做不到这件事，因为本体内部的调用在链接本体时就绑定好了。

加载顺序固定为：**本体内容 → 内容包 → 模组包**，三者进同一个注册表，id 按注册顺序分配。因此本体的 id
永远稳定，内容包只能在它后面追加，模组包再往后。

## 0. 纯 ecfg 内容包

### 先看这里：游戏自动加载可执行文件旁边的 `packs/`

把包放进**游戏自己所在目录**下的 `packs/`，运行游戏就会加载它——不用写任何参数，也不用管你是从哪个
目录启动的（找的是**可执行文件旁边**，不是当前工作目录旁边）：

    <游戏目录>/
      mine_game                 # 可执行文件
      packs/
        my_pack/                # 一个内容包（目录：内容文件 + 资源）
          pack.ecfg             #   可选：这个包是谁
          items.ecfg            #   内容文件
          art/wall.png          #   资源
        my_mod/                 # 一个模组包（目录 + mod.ecfg）
          mod.ecfg
          content/things.ecfg
      content/                  # 游戏自带的内容包（同样的形态，见下一条）

    cd /tmp && /path/to/mine_game --world sandbox --start 1     # 照样加载上面两个

* **同一个 `packs/` 放两种东西**：一个**包目录**是内容包，带 `mod.ecfg` 的子目录是模组包
  （目录本身是包也行：`packs/` 里直接放 `mod.ecfg`）。
* **模组包目录不会被当成内容包扫描**：它的内容文件由模组宿主按清单里 `content:` 的顺序加载（§2）。
  没有这条规则，同一个名字会被注册两次，第二次会被报成"已注册、未替换"的冲突——所以一个目录里
  同时放包和模组是安全的。
* **工作目录下的 `packs/` 也自动加载**（第二顺位）：`cd tile2d && ./build/mine/debug/games/mine/mine_game`
  会同时看到 `tile2d/packs`（你的工作区）和游戏目录下的 `packs`；两条规则指向同一个目录时只算一次。
* 两条都是**缺省**，只有不写 `--packs` / `--mods` 时才生效：目录不存在**不报错**（没人要求它存在），
  而显式写出来的路径不存在**会**报错。两个开关各自独立——只写 `--packs` 时，模组仍然从默认目录找。
* 启动日志里会有一行说明这次自动看了哪些目录；想知道**加载了什么、从哪儿来**，看开始界面的
  `CONTENT` 行、沙盒的 `F6` 或 `--content-list 1`：每个来源连**路径**一起列出来
  （`docs/SANDBOX.md` §10）。
* 想换个地方（比如把工作区的包和游戏自带的包分开）：`--packs <目录>` / `--mods <目录>` 显式指定，
  它们可重复，且一旦写了就不再套用默认目录。
* **游戏自带的内容也是一个包**（`content/`，同样的目录形态）：它跟着可执行文件走，
  找不到时才回退到源码树（开发时跑构建目录里的游戏）。它是加载顺序的第一段，所以它的 id 不会变——
  `--content <目录>` 可以在它之后再加几个自己的包（同一段）。

### 一个包就是一个**目录**

一个内容包是**多个 `.ecfg` 内容文件 + 它们的资源**，所以它的形态是目录：

    packs/my_pack/
      pack.ecfg               # 可选：这个包是谁（id / name / version / requires）
      items.ecfg              # 内容文件，想放几个放几个，放子目录里也行
      structures.ecfg
      art/wall.png            # 资源：内容条目用相对**声明它的那个文件**的路径引用
      README.md               # 不是 .ecfg 的东西都是你的（说明、草稿、配色表……）

    ./build/mine/debug/games/mine/mine_game --world story --start 1 --packs packs
    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 --packs packs/my_pack

![会话界面里的内容包](../games/mine/docs/images/session_packs_en.png)

`pack.ecfg`（可选）里是**顶层键**，和模组的 `mod.ecfg` 同一套：

```
id:"my_pack"                  # 唯一；其它包用这个 id 来 require。不写就是目录名
name:"My pack"                # 可选，给人看的
version:"1.0"                 # 可选
requires:["other_pack"]       # 可选：先加载这些包（字符串或数组）
```

内容文件里的表和本体内容文件的写法完全一样：

```
item::                        # 表名是内容类别，其余的表就是内容
    <name>::
        <设计者的字段>
structure::
    <name>::
```

**一个文件可以拆成几份**：`__include: #<路径>` 把那个文件的内容**放在这一行的位置上**再解析，路径相对
**写它的那个文件**（和美术资源同一条规则，见下）：

```
# items.ecfg
item::
    stone::
        image:"art/item_stone.png"
    __include: #items/more.ecfg      # 这一行的缩进，就是被包含内容的缩进

# items/more.ecfg —— 在它自己的文件里顶格写就行
coal::
    image:"art/item_coal.png"
```

被包含的文件**顶格**写：落进来时会缩进到 `__include` 那一行的缩进，所以同一份片段能放进任何位置
（上面这份片段是 `item::` 表里的一段）。**片段要带着 `_` 前缀**（`_items/ore.ecfg`、`_parts.ecfg`，目录也行）：
包扫描时**名字以 `_` 开头的文件（或目录）不是一个内容文件**，因为片段被自己读一遍、又被 include 一遍，
同一份内容就会注册两次。片段还可以**自己声明**：第一行写 `__not_main`，值从三个里选一个：

```
__not_main:"skip"      # 直接加载它时**跳过**它：不报错，就当这个文件不存在（推荐给片段）
__not_main:"true"      # 直接加载它时**报错**：'… is a part (__not_main is "true"): include it from another
                      # file instead of loading it on its own'，只允许别的文件 include 它
__not_main:"false"     # 与不写一样：普通文件（`true` / `false` 两个布尔字面量也接受）
```

名字与声明是两道保险，防的是手滑与重载：`skip` 是安静的那一道（重载也照样跳过），`true` 是响亮的那一道。
值不是这三个之一就是错误，不会被猜成 `false`。这个字段**属于文件**：被 include 时它不会跟着内容走，
所以包住它的那个文件照常是一个可以加载的主文件。`<< ... >>` 文本块的内容**原样**搬过去——那是值，不会被缩进。
读不到文件、绕成环（a 引 b、b 引 a）、嵌套超过 16 层，都是错误，而且错误信息里带着**是哪个文件的哪一行**
要的它。

* `--packs <dir>` 给一个目录：**它本身是一个包就用它，否则它里面的每个包目录都是包**
  （一个"工作区"）。不写 `--packs` 时用默认目录（见本节开头）。
* **模组包目录不会被当成内容包**：带 `mod.ecfg` 的目录是模组宿主的地盘（§2），它的内容文件按清单里
  `content:` 的顺序加载。所以一个 `packs/` 里同时放内容包与模组包是安全的。
* **散落的 `.ecfg` 文件会被报告**，不会被当成包：包是目录。旧写法（一个文件就是一个包）会得到一条
  明确的错误，而不是被静默忽略——静默不加载就是内容悄悄消失。
* 顺序：先按目录名，再按 `requires` 调整——**只移动必须移动的**，所以按 01/02/03 命名的包目录会保持
  你写的顺序；一个包内部的文件按**路径**排序加载。
* 同名内容、重复的包 id、依赖缺失或成环、语法错（带行列号）、`pack.ecfg` 里的未知键、一个内容文件里
  还写着旧的 `pack::` 表——全部**报告**，该包不加载或只加载不冲突的部分（列表上显示 PARTIAL）。
* **引擎只读这几个字段**，其余字段是你的：

  | 字段 | 用在哪 | 含义 |
  |---|---|---|
  | `image:"art/wall.png"` | 任何内容 | 这块内容画出来用的贴图。路径相对**声明它的那个文件**（包、本体内容文件、模组内容文件都一样）。**物品的 `image` 就是背包槽、配方、需求画它的那张图**；**掉落物的 `image` 是它躺在地上长什么样** |
  | `random_reverse:true` | **占格子的内容**（structure / machine / floor / ore） | 允许地图初始化时把这份内容的若干份**左右翻转渲染**（50%），避免同一份贴图重复成千上万次时全部朝同一边。**由内容作者决定**，不写就是不翻转；物品与掉落物不在格子上，所以它们没有这个字段（写了也只是设计者字段，引擎不读） |
  | `size::` | **任何占格子的内容**（structure / machine / floor / ore / drill / warehouse） | **占地尺寸**：`width` / `height`，各 **1..4096 格**，不写就是 **1×1**。**定义**属性：这份内容的每个地块都这么大；一次放置自己写了尺寸时以放置为准（存档记的是地块**实际**足迹）。与下面 `layer::` 的 `size::` **不是一回事**：那个是整张地图多大 |
  | `tile_type:"task_block"` | **任何占格子的内容** | 选中一个**已注册的 tile 类型**（内置的见 `docs/RUNTIME.md` 的 Built-in tiles；模组的见本文 §2），由它的组件决定这个地块会不会跑、装不装东西、接不接受拖入。不写就按 `ContentKind` 映射到内置类型；写了没注册的名字在构建地块时报告，地块建不出来 |
  | `dig_power:1.0` | **`drill::`** | **挖掘能力**：这台钻头每秒挖掉多少硬度。一个出料周期 = 矿的 `hardness` ÷ 这个数（`docs/GAME_DESIGN.md` §1.26）。不写、写 0 或写负数都会被**拒绝**：没有这个数就没有节奏 |
  | `hardness:2.0` | **`ore::`** | **矿物硬度**：挖穿它要多少"能力·秒"。同样**必须大于零**，否则被拒绝 |
  | `drop:"chunk"` | **`ore::`** | 这条矿挖出来是哪条**掉落物**（`drop::` 表里的名字）。不写、写空、或写了没注册的名字都会被拒绝——钻头没有东西可丢 |
  | `capacity:12` | **任何带 container 的地块**（今天：`warehouse::` 与任务方块） | **容量**：这个地块的 container 装得下多少件东西。必须是**大于零的整数**，否则被拒绝；不写就是装不下任何东西（不是被塞了一个谁也没写的尺寸）。没有 container 组件的地块读到它也没有地方放。`docs/GAME_DESIGN.md` §1.27、§1.51 |
  | `tasks::` | **任何带 task 组件的地块**（今天：任务方块） | **任务链**（`docs/GAME_DESIGN.md` §1.52、§1.53）：表里**从上到下依次执行**，每个条目是一个任务，条目名只用于报告；最多 **8** 条，空 `tasks::` 表示这个地块没有任务。每条**两种类型都可以写可选 `id`**（非空、≤128 字节；不写时有效 id = 条目名；同一内容内有效 id 必须唯一），`TASK` 存档 v3 按这个 id 恢复当前步骤（见 `docs/GAME_DESIGN.md` §1.59 ⑦、`docs/SAVE.md`）；教程链 `subobject:: tutorial::` 也在同一节（§1.59）。两种类型，**字段按类型区分**（写了本类型不认识的字段会被拒绝，消息里给出该类型允许的字段）：① `type:"deliver"` + `item`（物品内容名）+ `count`（大于 0 的整数）——容器里攒够 `count` 个即完成；② `type:"rate"` + `item` + `rate`（件/秒，>0 的实数）+ 可选 `window`（测量窗口秒数，>0，默认 **1.0**）+ 可选 `hold`（持续判定秒数，≥0，默认 **0**）——最近 `window` 秒的滑动窗口内累计输入 ≥ `ceil(rate*window)` 件；`hold` 为 0 时窗口达标即完成，大于 0 时这个条件还要**连续保持** `hold` 秒（条件一旦不成立立刻归零重新计时）。两种类型都通过地块**自己的 container** 交付：物品进容器就计入进度，完成时**正好消费需要的那几件**、超出部分留在容器里；速率窗口随物品滑出而减少，面板显示实测速率（窗口内件数 ÷ window）与要求的 `rate`。点击地块打开面板看当前 / 总进度。rate 的窗口与 hold 进度**会随存档保存**并在读档后继续（`TASK` chunk 版本 3，用剩余秒数记录，`docs/SAVE.md`、`docs/GAME_DESIGN.md` §1.55） |
  | `research::` | **任何占格子的内容** | **科技树节点**（`docs/GAME_DESIGN.md` §1.50）：`cost:["stone",20]`（研究消耗，名字/数量成对）、`parent:["a","b"]`（前置节点名，可多个；根节点不写）、`is_root:true`、`tree:"intro"`（分类）、`min_layer:1`（最小第几层允许研究）。节点名就是内容名，必须唯一；未知字段、坏类型、环、缺父都会被报告或拒绝 |
  | `size::` | `layer::` | 这一**层**多大：`width` / `height`（1..4096 格）/ `tile_layers`（1..32 个瓦片层）。不写的字段用会话/命令行的尺寸。注意别和上面**内容**的 `size::`（一个地块占几格）混了 |
  | `floor::` | `layer::` | 这一层的地板创建器：`layer`（铺在哪个瓦片层，默认 0）与规则，目前一条规则 `full_flash:"<地板名>"`——**把这一层的每个格子都设成这个地板** |

  加载时引擎校验：文件存在、是 PNG（Ore 自带解码器），不存在/不是 PNG 都会报告；`random_reverse` 写成
  非布尔值也会报告（`random_reverse:1` 不会悄悄当成假）。`item::` 的 `image` 同样读、同样校验——
  物品不在图上，所以它是物品**唯一**一个引擎字段（`docs/TYPES.md` §6）。沙盒直接画出**你写的贴图**而不是占位颜色：

  ![内容包里的贴图](../games/mine/docs/images/sandbox_pack_art_en.png)

  ```sh
  # 本体占位内容 + 仓库里的三个测试包（其中两个带 art/*.png），bands 填充：每项内容一条横带
  ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 \
      --content games/mine/tests/data/placeholder_content \
      --packs games/mine/tests/packs --fill bands
  ```

  美术风格是多边形，资源仍是图片：引擎不做矢量多边形渲染（见 `docs/GAME_DESIGN.md` §1.10）。

  **美术资源的规则**（`docs/GAME_DESIGN.md` §1.18，即 §7.13 的答案）：

  * **一块内容一张图**：不切片、不进大图集，也没有图集网格约定。引擎给每份带图的内容**单独建一张
    纹理**，画的时候按内容分组——**屏幕上出现几种图，就是几个批次**（沙盒一屏通常是个位数）。
  * **尺寸随意**：一格通常 **128 或 256 像素**见方，其它值也行；引擎**不缩放、不拒绝**，按原样上传
    （图越大占显存越多，仅此而已）。
  * **命名不限**；**官方内容包用蛇形命名**（`floor_dirt.png`、`ore_copper.png`），一眼看出归属。
* 内容包不能新增 `ContentKind`，也不能跑代码；要这两样就用下面的模组包。类别本身由引擎定义
  （`item` / `structure` / `machine` / `recipe` / `layer` / `channel` / `floor` / `ore` / `drop` / `drill` /
  `warehouse`，
  见 `games/mine/include/mine/registry.h`）：**`floor` 是地板**——其他东西站上去的那一层，
  **`ore` 是矿物**——一格一块、可以挖出来的东西，两者都是"地块"的一种
  （`mine::types::Floor` / `mine::types::SingleOre`，见 `docs/TYPES.md`）。
  新类别是**追加**的：旧的存档表里没有它，读出来就是"这一类一条内容都没有"，不是读不懂。

### 故事模式的层：`layer::` 表

**故事模式**（`--world story`）的层就是数据里的一层：`layer::` 下每写一个条目就是一层，
**写的顺序就是矿场的顺序**——第一个是第 0 层，第二个是第 1 层……这也是注册表发号的顺序，
所以第 n 层的内容 id 是 n+1，存档（按名字对）永远指向同一层。

一层的**创建器按固定顺序跑**，与文件里写的先后无关：**地板创建器先铺，`place_block` 放下固定的方块，散点生成器最后撒**——这正是散点
能问"这一格的地板是什么"的原因，也是它不会落在同一瓦片层已经有东西的格子上的原因。

```
# 本体内容里的第一层（games/mine/content/layers.ecfg）的节选，注释是这里加的：
layer::
    entrance::                    # 层名：注册表按它认这一层
        size::                    # 这一层多大（三个字段都可以不写）
            width:100
            height:100
            tile_layers:3         # 1..32 个瓦片层：地板、地里的矿、建筑
        floor::                   # 地板创建器
            layer:0               # 铺在哪个瓦片层（默认 0）
            full_flash:"dirt"     # 一条规则：每个格子都设成这个地板
        scatter::                 # 散点生成器，一个条目一个
            stone::               # 给它起的名字，报告里用它
                kind:"ore"        # 撒什么：内容类别（ore / structure / machine / floor）
                content:"stone"   # 注册表里的名字（content/ores.ecfg 声明了它）
                layer:1           # 撒在哪个瓦片层（默认 0）
                density:0.003    # 平均密度：每个可用格子按这个概率被选中
                min:20            # 最少几个（默认 0）
                max:35            # 最多几个（不写就是不限）
                floor:"dirt"      # 地板限制：只落在地板是 dirt 的格子上
```

完整的第一层还用 `place_block` 放下两座方块：石头仓库（(50,50)，一开始装着 10 块石头）与 2×1 的任务方块
（(52,50)，占 (52,50)-(53,50)，**不能建造**——它没有 `building::`，`docs/GAME_DESIGN.md` §1.51）。


**`place_block::` 与 `subobject::`**：`place_block::` 在固定的格子放下一个内容（`kind` / `content` / `layer`（瓦片层，默认 0）/ `x` / `y` 必写），可带 `subobject::` 子对象：

```
place_block::
    task_block::
        kind:"structure"
        content:"task_block"
        layer:2
        x:52
        y:50
        subobject::
            container::          # 一开始装着的物品（可选，见上）
                items:["stone",10]
            tutorial::           # 任务方块的教程链（可选；docs/GAME_DESIGN.md §1.59）
                ui::
                    x:0.02       # 0..1，屏幕比例：面板左上角；缺省 0.02
                    y:0.10       # 缺省 0.10（左上角、层标签下方）
                tutorials::
                    press_b::
                        id:"press_b"
                        description:"tutorial.press_b.description"
                        detector::
                            op:"key"
                            key:"B"
                            trigger:"press"
                    hold_w::
                        id:"hold_w"
                        description:"tutorial.hold_w.description"
                        detector::
                            op:"key"
                            key:"W"
                            trigger:"hold"
                            time:1.0
                    centre_and_zoom::
                        id:"centre_and_zoom"
                        description:"tutorial.centre_zoom.description"
                        detector::
                            op:"and"
                            detectors::
                                centre::
                                    op:"key"
                                    key:"C"
                                    trigger:"press"
                                zoom::
                                    op:"key"
                                    key:"Equal"
                                    trigger:"press"
```

`subobject::` 下今天有两个子对象：`container::`（容器槽位，见上）与 `tutorial::`（任务方块的教程链，`docs/GAME_DESIGN.md` §1.59）；写别的名字会被拒绝，消息里列出这两个。`tutorial::` 必须是表；写在不带 tutorial 组件的地块（如仓库、地板）上时，地块照放，build report 记一条 `was given a tutorial, and it has no tutorial sub-object` 并丢弃这条链——**没有 `tutorial::` 的任务方块有组件但没有教程程序，不显示面板**。

**`tutorial::` 的字段**（教程条目按文件顺序推进；错误消息以 `tutorial: ` 开头，并由层规则读取器带上 layer 与 place_block 名字）：

| 字段 | 含义 |
|---|---|
| `ui::` | 面板左上角在屏幕上的位置：`x`、`y` 各为 0..1 的屏幕比例（0,0 = 屏幕左上角），缺省 0.02 / 0.10（左上角、层标签下方）；面板整体会夹进屏幕内。 |
| `tutorials::` | 教程链，**文件顺序 = 进度顺序**；必填非空表，最多 **16** 条。 |
| 条目下的 `id` | **必写**，非空字符串、≤128 字节；同一块内唯一。它是**稳定读取键**：`TUTS` 存档按它找回当前教程（教程重排/前面插入/改名时按 id 对，见下）。 |
| 条目下的 `description` | **必写**（**§1.64 起 `dialog` 教程可选**：不写合法、面板无描述行；写了仍须非空字符串，非 dialog 仍必写）——非空字符串。可以是 `assets/text/ui.ecfg` 的字符串 id（如 `tutorial.press_b.description`，按当前语言显示），也可以直接写字面文字（字符串表里没有该 id 时原样显示）；面板把它显示为第三行。 |
| 条目下的 `detector` | **必写**，检测器表达式（见下）。 |
| 条目下的 `judge` | 可选，≥0 的有限秒数，缺省 **0**（不延时）。大于 0 时：根为真后先等这么多秒再判是否成功（见下，“延时判定”）。 |
| 条目下的 `retry` | 可选布尔，缺省 `false`。`true` 时失败后清当前教程状态、留在原教程重试。不能与 `on_fail` 同时写。 |
| 条目下的 `on_fail` | 可选非空字符串：失败后跳到的那条教程的 **id**。必须是本块的**另一条**教程（找不到或指向自己都拒绝）；与 `retry:true` 互斥。**§1.64 起 `dialog` 教程只接受 `id`、可选 `description`、`detector`：写 `judge`/`retry`/`on_fail` 字段出现即拒（`judge is not allowed in a dialog tutorial` / `retry is not allowed in a dialog tutorial` / `on_fail is not allowed in a dialog tutorial`，含 `judge:0`/`retry:false`）。** |

**`detector`**：每个节点是一个表。`op:"key"` 是按键叶子：`key`（必写，按键名）、`trigger`（`press` 缺省：按下当帧 / `hold`：持续按住、`time` 秒 / `down`：按住期间每帧 / `release`：松开当帧）、`time`（仅 `hold` 允许且必写，>0 的有限秒数；其它 trigger 写 `time` 会被拒绝）。`op:"and"` / `"or"` / `"xor"` 是多元算子：`detectors::` 至少 **2** 个子检测器；`and`=全部为真、`or`=任意一个为真、`xor`=**恰好一个**为真（不是奇偶校验）。`op:"not"` 必须**恰好 1 个**子检测器。每个节点（叶子或算子）可写 `mode:"persistent"` 或 `"temporary"`：**缺省叶子（key/build/container/research）是 persistent、算子是 temporary**（见下；**§1.64 的 `dialog` 叶没有 `mode`**）。除这些字段外都拒绝。**§1.64 起五种叶子是 `key`、`build`、`container`、`research` 与 `dialog`**（见下；`container` 还可写可选 `on_error`，见 `op:"container"` 的读取错误分支；`research` 见 `op:"research"`；`dialog` 见 `op:"dialog"`，必须独立成条教程、不参与算子组合）；单条教程最多 **16** 个节点、**8** 个叶子（key/build/container/research/dialog 共用）、嵌套深度 **8**。

**按键名**：大小写、空格、下划线、连字符都不敏感；规范名是字母 `A`..`Z`、数字 `0`..`9`（`Num0` 也收）、`Space`、`Enter`、`Escape`、`Tab`、`Backspace`、`Insert`、`Delete`、`Home`、`End`、`PageUp`、`PageDown`、`Up`、`Down`、`Left`、`Right`、`F1`..`F12`、`LeftShift`、`RightShift`、`LeftControl`、`RightControl`、`LeftAlt`、`RightAlt`、`Apostrophe`、`Comma`、`Minus`、`Period`、`Slash`、`Semicolon`、`Equal`、`LeftBracket`、`RightBracket`、`Backslash`、`GraveAccent`。别名：`RETURN`→Enter、`ESC`→Escape、`DEL`→Delete、`LEFTCTRL`/`RIGHTCTRL`→LeftControl/RightControl、`NUM0`..`NUM9`→0..9。未知键名拒绝。

**`op:"build"`（建造特定方块，`docs/GAME_DESIGN.md` §1.60）**：`op` 除了 `key`/`and`/`or`/`xor`/`not` 还有 `build`——它不看按键，只看**建造完成事件**（`build.completed`）。只接受这五个字段：`op`、`mode`（缺省 **persistent**，可 `temporary`）、`content`（**必写**、非空字符串：目标方块的内容名）、`kind`（可选、非空：注册表知道的 kind 名——`item`/`structure`/`machine`/`recipe`/`layer`/`channel`/`floor`/`ore`/`drop`/`drill`/`warehouse`；`"Drill"` 这种大小写或没注册的名字拒绝）、`dump_position`（可选：把匹配到的建造位置存进哪个变量，变量名规则见下）；`key`/`trigger`/`time`/`detectors` 写在 build 叶子上会被拒绝，`content`/`kind`/`dump_position` 写在 key/and/or/xor/not 上也同样拒绝。**内容名在不同 kind 间会重复**（`drill::stone` 与 `warehouse::stone` 都叫 `stone`），所以只写 `content:"stone"` 会匹配任意 kind 的 stone，写 `kind:"drill" content:"stone"` 才是“建造特定方块”；不写 `kind` 时同名任意 kind 都匹配，包括外部直接 `fire` 的 kind 为空的事件。build 叶子与 key 叶子共用每条教程 **8** 个叶子的预算、**16** 节点、深度 **8**。需求文案用 `tutorial.requirement.build`（en `BUILD {}`、简繁 `建造 {}`），参数是内容显示名：`content.name.<kind>.<content>`（写了 kind 才试）→ `content.name.<content>` → 内容原文；需求里不出现变量名或 `{占位符}`。

**`op:"container"`（container 对象跟踪，`docs/GAME_DESIGN.md` §1.61）**：`op` 的第三种叶子 `container`（§1.63 起还有第四种 `research`；§1.64 起第五种 `dialog`，独立成条教程）不看按键、也不读建造事件，而是按**变量保存的坐标**看目标格上最上层带 container 的地块里某物品的数量。只接受七个字段：`op`、`mode`（缺省 **persistent**，可 `temporary`）、`target`（**必写**字符串：变量名，必须是本块某条教程的 `dump_position` 声明过的变量——可以前向引用后面教程的声明；未声明拒绝 `target '<名>' is not a declared variable (declare it with dump_position)`，非法名按变量名规则拒绝；`target` 只是引用、不计入变量数）、`track`（**必写**：`"add"` = 新增指定物品 / `"count"` = 指定物品达到指定数量）、`item`（**必写**非空字符串：物品内容名；挂教程程序时用当前注册表解析成物品 ContentId，未注册/无注册表 → id 0，数量恒 0）、`count`（仅 `track:"count"` 必写、正整数 1..u32 最大值；0/负/浮点/字符串/布尔/超界拒绝，`track:"add"` 写 count 拒绝）、`on_error`（可选非空字符串：本块**另一条**教程的 id，读取错误时立即分支到它；非字符串 `on_error must be a string`、空串 `on_error must not be empty`、指向所属教程自身 `on_error '<id>' must name another tutorial`、全块找不到 `on_error '<id>' does not name a tutorial`；可前向引用，多叶可各自指定，与教程级 `retry`/`on_fail` 正交、不占预算；编译成 `TutorialLeaf.on_error` 目标教程下标，没写或手工规则无效 → `kNoTutorial` 即无错误分支）。`key`/`trigger`/`time`/`content`/`kind`/`dump_position`/`detectors` 等写在 container 叶子上拒绝；`target`/`track`/`item`/`count` 写在 key/build/算子上也拒绝；`on_error` 只 container 接受，写在其它 op 上拒绝 `field 'on_error' is not allowed in a '<op>' detector`。container 叶占 1 个叶子，与 key/build（§1.63 起还有 `research`；§1.64 起还有 `dialog`）共用 8 叶/16 节点/深度 8；未知 op 消息列出 `key, build, container, research, dialog, and, or, xor and not`（§1.64 起；§1.63 版无 `dialog`）。`track:"count"`：每 tick 检查目标容器当前该物品数量 `>= count` 的**状态**（不是事件）——persistent 首次达到锁存（之后取走仍算完成、不再探针）、temporary 只在保持 `>= count` 时为真（judge 到期低于阈值会失败）。`track:"add"`：相对上次观察的**增量**——每个 container 叶记住上次看的那一格该容器该物品的数量（`TutorialData.container[叶下标]`，只在内存里，**不入存档**）：第一次有效看到容器只取基线（已有库存不算新增、该帧为假），之后同一格同一容器数量超过上次观察才为真，观察值随每次观察更新（增加、减少都更新；持平为假）；persistent 首次增加锁存、temporary 只在增加那帧为真。基线在教程推进/失败 retry/on_fail 分支、`restore`、目标变量换格、容器消失后重现、变量未设置/非 Position 时重置。`target` 读的是变量里的 Position (x,y)：未设置/非 Position 时为假。探针由层在 `tick_tutorials` 提供：从最高瓦片层往下找该格第一个带 container 的地块（没有 container 的地块不遮挡下面的容器），返回该物品数量；该格没有容器为假。轮询限制：add 是相邻教程 tick 的库存差，同一帧先加后减净变化 ≤0 不触发（如物品进任务方块当场被任务结算消费）。需求文案：`track:"add"` → `tutorial.requirement.container.add`（en `ADD {} TO THE CONTAINER`、简 `把{}放进容器`、繁 `把{}放進容器`），`track:"count"` → `tutorial.requirement.container.count`（en `HAVE {} {} IN THE CONTAINER`、简 `容器中有 {} 个{}`、繁 `容器中有 {} 個{}`）；参数是物品显示名（`content.name.item.<item>` → `content.name.<item>` → 原文，如 stone → STONE/石头/石頭），count 参数先数量后物品名；叶子不加括号，需求不插值变量。`on_error` 不显示在需求文案里、不改变需求文案，也没有新文案 key/UI 字符串。本轮不新增事件监听（`trigger_count("build.completed")` 不变）。

**`op:"container"` 的读取错误分支（`on_error`，`docs/GAME_DESIGN.md` §1.62）**：只有**写了有效 `on_error`** 的 container 叶启用错误分支（`TutorialLeaf.on_error < 教程总数`）。该叶被求值时发生以下任一“读不到目标”即**读取错误**：a) `target` 变量无法解析（槽越界/未设置 kind None/非 Position）；b) 本帧探针缺失（`TutorialInput.containers == nullptr` 或 `count` 回调空）；c) 探针返回 false（目标格从最高瓦片层往下没有带 container 的地块：无容器地块/空地/越界/原先的容器消失）。**不是**读取错误：探针 found=true 但物品 id 0（未注册/无注册表）、数量 0、低于 `count`、无新增/下降、已锁存等。动作：**立即** `current = on_error 目标教程`，`reset_state` 清 latched/judging/judge_elapsed/elapsed 与 `container[8]` 观察记忆（**变量保留**），`tick` 返回 `TutorialTick::ReadError = 5`；本 tick 剩余节点、根、judge 与成功/失败都不再执行，目标教程下一 tick 才求值；仍每帧最多一次推进/跳转。读取错误**优先于**根真假、judge 到期与 and/or/xor/not 的其它子节点；多个带 `on_error` 的叶按求值顺序（后序节点、叶从左到右）第一个失败者分支（例如 `or(container(on_error X), key press B)` 容器读不到且 B 按着 → `ReadError` 分支而非成功；`not(container(on_error X))` 读不到 → `ReadError` 而非 true；`and(container, key)+judge` 计时中容器消失 → `ReadError` 并清 judging/latched）。**persistent 已锁存 + 有效 `on_error`**：仍每 tick 解析 target 并调探针（为了发现容器消失）；found=true → 维持 computed=true，不再比较库存、不更新 add 观察记忆；target 未解析/探针缺失/found=false → `ReadError` 分支。**没有 `on_error`**（或编译成 `kNoTutorial`）的 container 叶行为完全同前：读取失败只是 false、add 记忆清零、persistent 已锁存不调探针、不返回 `ReadError`。层 `tick_tutorials` 新 case：`++events;`（计入非 None 事件数）并写日志 `world: tutorial '<from>' read error; branching to '<to>'`（`before_id` 为跳转前教程 id、`tutorial.id()` 为目标 id）；不新增事件监听、不改 `EventTable`/触发计数；app 不改；`TUTS` 仍版本 2、无新字段（读取错误分支只是普通当前教程变化，按 id 照旧存/读；container 观察记忆一直不入档）。

**`op:"research"`（要求玩家研究指定内容，`docs/GAME_DESIGN.md` §1.63）**：`op` 的第四种叶子 `research` 不看按键、不读建造事件、也不读容器——它检查**当前存档是否已经研究了指定内容**（研究节点 = 带 `research::` 的 content，节点名即内容名）。只接受 `op`、`mode`（缺省 **persistent**，可 `temporary`）、`content`（**必写**非空字符串：要研究的内容名；解析期不查注册表，未知内容运行时不满足、不报错；缺 `a research detector needs content`、非串 `content must be a string`、空 `content must not be empty`）、`kind`（可选非空字符串：必须是注册表已知 kind 名——与 build 同样的 `content_kind_from_name` 校验：非串 `kind must be a string`、空 `kind must not be empty`、未知/大小写不符 `unknown kind '<值>'`，存规范小写；写 kind 只匹配该 kind 的研究节点，不写则同名任意 kind 的研究节点都算）。`key`/`trigger`/`time`/`dump_position`/`target`/`track`/`item`/`count`/`on_error`/`detectors` 等写在 research 叶子上拒绝 `field '<字段>' is not allowed in a 'research' detector`；research 叶占 1 个叶子，与 key/build/container 共用 8 叶/16 节点/深度 8 预算；不新增/不写变量（不能写 `dump_position`），也没有 `on_error`/读取错误分支（缺失探针只是 false、不返回 `ReadError`）。**求值**（`TutorialInput.research` 指向 app 提供的 `TutorialResearchProbe{void* context, bool (*researched)(context, content, kind)}`）：无 input/无 research/回调空/探针 false → 该叶 false；探针 true → true；`persistent` 首次为真即锁存，**锁存后不再调用探针**；`temporary` 每 tick 重新查询。`judge` 延时/失败 `retry`/`on_fail`、and/or/xor/not 组合按其它叶子的既有规则。**状态检查不是事件**：教程开始前或读档后已研究都算满足（“新研究”靠前置教程/条件）；读档/重载后按当前 `RSCH`（`ResearchState`）与注册表在下次世界界面 tick 求值；研究界面/内容列表/存档界面暂停教程，研究完成 Esc 回世界当帧即可见。app 的探针回调调 `research_researched(registry, research_state, content, kind)`（`include/mine/research.h`：content 空/未知 kind/未注册内容 → false；kind 空时遍历全部 `ContentKind`，任一 kind 同名内容已研究 → true；只查注册表+`RSCH`，**不依赖 `ResearchTree` 是否构建/科技树是否打开**）。层 `tick_tutorials` 只覆盖 builds/containers，`input.research` 原样透传（层不自造研究探针）。不改 `world.cpp`、不改事件表/触发计数（research 叶不新增监听）、不改 `TUTS`（仍版本 2、无新字段：研究状态由 `RSCH` 保存，教程进度仍按 id/锁存恢复）。需求文案：`tutorial.requirement.research`（en `RESEARCH {}`、简 `研究{}`、繁 `研究{}`），参数=内容显示名（`content.name.<kind>.<content>`（有 kind 时）→ `content.name.<content>` → 原文；如 `kind:"warehouse" content:"stone"` → `RESEARCH STONE WAREHOUSE`/`研究石头仓库`/`研究石頭倉庫`，不写 kind 的 `content:"stone"` → `RESEARCH STONE`/`研究石头`/`研究石頭`，未知 `bench` → `RESEARCH bench`/`研究bench`/`研究bench`）；叶子不加括号，复合/嵌套规则照旧，需求不显示 mode/kind/探针信息、不插值、不出现 XOR/xor/异或/異或；无额外界面文案。（**§1.64 起 `op` 还有第五种叶子 `dialog`（独立成条教程、非任务）；本叶仍可与其它叶组合。**）
**`op:"dialog"`（非任务：按预设顺序显示提示文本，蓝色 NEXT 点击，显示完进入下一阶段教程，`docs/GAME_DESIGN.md` §1.64）**：`op` 的第五种叶子 `dialog` 不看按键、不读事件/容器/研究状态、不是任务——它只把预设的提示文本按顺序显示，由蓝色 NEXT 点击推进，全部显示完后该教程才算完成并进入下一阶段教程。只接受两个字段：`op` 与 `texts`（其它所有字段——`mode`/`key`/`trigger`/`time`/`content`/`kind`/`dump_position`/`target`/`track`/`item`/`count`/`on_error`/`detectors`——拒绝 `field '<字段>' is not allowed in a 'dialog' detector`）。`texts` **必写**数组（缺 `a dialog detector needs texts`、非数组 `texts must be an array`）；至少 **1** 条（`texts needs at least one text`）；最多 **16** 条（`at most 16 dialog texts are allowed`，`kMaxTutorialDialogTexts`）；每项必须是非空字符串（非串 `a dialog text must be a string`、空串 `a dialog text must not be empty`）。每条是字面文本或 `ui.ecfg` 的字符串 id（显示时 app 用 `locale.text` 与 description 同规则），可含 `{变量}` 占位（显示时 app 跑 `tutorial.interpolate`，解析期不校验）。**必须独立成条教程**：dialog 不能嵌套在 `and`/`or`/`xor`/`not`、不能与其它叶混合、不能一条教程多个 dialog（解析后校验，消息 `a dialog detector must be the whole detector of its tutorial`）；该教程的 `description` 可选（不写无描述行；写了仍须非空字符串并照常显示为 dim），不接受 `judge`/`retry`/`on_fail`（见上表）。dialog 叶占 1 叶/1 节点，与 key/build/container/research 共用 8 叶/16 节点/深度 8 预算；不占变量、不写 `dump_position`、不用 elapsed/container、无 `on_error`/读取错误、无 `mode`（不分持久/临时）；未知 op 消息列表 `key, build, container, research, dialog, and, or, xor and not`。**显示语义**：`TutorialData.dialog[叶]` 记当前页（0 起；等于 `texts` 条数=全部显示完；临时状态不入档）；app 面板顺序：标题 `TUTORIAL n/m`（accent）→ 可选 description（dim，`locale.text`+`interpolate`）→ 当前段文本（`tutorial.dialog_text(page)`→`locale.text`+`interpolate`，正文色）→ 蓝色 `tutorial.dialog.next`（en `NEXT`/简繁 `下一段`，RGB **110,180,255**）；`page < dialog_texts()` 时每页（含最后一页）都显示 NEXT，点击它（app 的 NEXT 命中矩形）调用该面板 `tutorial.dialog_advance()` 推进一页并消费该次左键点击（不点选/不拖拽/不放置/不触发地图或侧栏点击；未命中 NEXT 的点击照旧）；多个面板重叠按绘制顺序最上层。核心 tick 的 dialog 叶为 `computed = data->dialog[叶] >= leaf->texts.size()`：全部显示完才为真，为真后根立即推进（`current+1`、`reset_state` 清 dialog 页、写 `world: tutorial '<id>' completed`），没有 judge/retry/on_fail/失败分支；未显示完/不点击时每 tick 返回 `None`；`reset_state`/`restore` 清 dialog 页；`TUTS` 仍版本 2、无新字段，读档/重挂从第一段重新显示（当前教程 id/锁存/计时/elapsed/变量照旧恢复；完成后的下一教程进度正常保存）；无需求文案（`tutorial_requirement_text` 空，不新增 requirement key）；不经过事件表、不新增触发器/触发计数。核心视图/函数表：`Tutorial::dialog()/dialog_texts()/dialog_text(i)/dialog_page()/dialog_advance()`；`TutorialFunctions` 末尾 `dialog_page`/`dialog_advance`（`TutorialData.dialog[8]`）。


**教程变量（`dump_position`）**：`dump_position:"built_at"` 声明一个变量，变量名规则是 `[A-Za-z_][A-Za-z0-9_]*`、1..32 字节（`kMaxTutorialVariableNameBytes`）；同一块 `tutorial::` 所有教程的 `dump_position` 去重后最多 **8** 个不同名字（`kMaxTutorialVariables`），同名可以在多个 build 叶/多条教程里重复使用（共用一个槽）。每个任务方块（它的教程链）一套变量，随教程程序编译、按首次出现顺序分配槽位；匹配到建造事件时，把**第一个匹配事件**的锚点写入变量（值种类目前只有 Position `(x, y)`）；持久 build 叶只在首次匹配（锁存）时写一次、之后不覆盖，临时 build 叶每次匹配都覆盖；变量在教程推进/失败重试/on_fail 分支时保留，`restore`（读档/重挂程序）时清空，TUTS 读档随后按名写回。变量现在有两个消费者：**描述插值**与 **container 检测器的 `target` 选块**（`target:"crate_at"` 用变量保存的 `(x, y)` 找到容器地块，见上 `op:"container"`；典型链是先 `op:"build"` 用 `dump_position` 记下刚建好的容器位置，后续 `op:"container"` 用 `target` 选它）；`on_error` 只指定读取错误时的分支目标，不新增变量、不改变变量的用途。描述插值：面板把描述先本地化（`locale.text`），再把 `{built_at}` 这种“已声明且已设置 Position”的变量替换成 `(x, y)`（如 `Drill built at (9, 4).`）；未设置/未声明/非法名字或不完整的花括号原样显示；需求文案不插值。事件来自层（或整局共享事件表）上的 `build.completed`：真实建造在 `sys_building` 被目标替换之前 fire（info=目标内容名、position=锚点），层用自己的待建目标解析出 kind；`events().fire("build.completed", …)` 这种外部直接触发也进教程收件箱，但 kind 为空。每个层在所在事件表上带一个内部监听（context=层），所以有层的表上 `trigger_count("build.completed")` 会多 1。container 检测器**不经过事件表**（层探针直接读地块的 container，不新增触发器，`trigger_count` 不变）；container 的观察记忆不存档：读档后 `track:"add"` 重新取基线、`track:"count"` 按当前库存立即检查。带 `on_error` 的读取错误分支也清 `container` 记忆而**保留变量**，只是当前教程指针变化（`TUTS` 仍版本 2，按 id 照旧存/读）。

**持久 / 临时**：`persistent` 节点一旦算出 true 就**锁存**为真，之后不再看它的输入（锁存按节点位存在 `TutorialData.latched`，直到当前教程结束/失败处理清零）；`temporary` 节点只看**这一帧**。`hold` 叶子的已按住秒数按帧累加、封顶在 `time`，没按住归零。于是“按过一次”的持久叶子 + 临时 `and` 表示先后按两个键；持久算子在同帧子树为真时锁存整个子树；“只在触发当帧成立”的瞬时任务用临时节点（`docs/GAME_DESIGN.md` §1.59 ③）。

**延时判定、失败与重试**：`judge <= 0` 时根为真即成功（推进到下一教程并清空锁存/计时/elapsed）。`judge > 0` 时：根第一次为真的那一帧开始计时（该帧不计 dt），之后每帧累加 dt，期间检测器照常求值；到 `judge_elapsed >= judge` 时根仍为真→成功，根已变假→失败。失败时：写了 `retry:true` → 清当前教程状态并留在原教程重试（**适合 `xor`**：判定期内两个键都按了会失败，`retry` 让它重来）；写了 `on_fail:"<id>"` → 跳到目标教程并清目标状态；两个都没写 → 清计时、**保留**锁存与 elapsed、当前教程不前进，之后根再为真会重新开始计时——持久锁存保留，所以可能导致教程卡住（设计者原话：“对于异或可能会导致教程卡住，可以在定义中设置是否允许重试或失败后分支”）。每帧最多推进/跳转一次；全部完成后不再求值、面板隐藏。

**id 与存档**：教程推进由主系统（`MineLayer::tick_tutorials`，世界界面每帧）负责，建造事件由层在每帧的 `tick()` 之间收集、在下一次 `tick_tutorials` 作为一帧批次交给所有教程、随后清空（`docs/GAME_DESIGN.md` §1.60 ②）；`TUTS` chunk（**版本 2**，`docs/SAVE.md`）保存每个有教程的地块（建造中的任务方块记在目标上）的当前教程下标与 **id**、当前教程的 `latched` 位、`judging`、`judge_elapsed`、每叶 `elapsed`，以及该方块已设置的**变量**（`variable_count` + 每变量 name/kind/x/y，只写已设置变量；完成态也写）。读档按 id 找回当前教程：重排/前面插入教程后仍落在同一条上；id 被改名/删除 → 按保存下标夹取并警告；同 id 但叶子数变了 → 状态清零并警告；保存时已完成而内容追加了教程 → 从新教程继续；整个 `tutorial::` 被删 → 该记录跳过并警告；删除/重排不会让整档失败，但除了“按 id 找到且叶子数相同”以外，当前教程的锁存/计时会重置。`TUTS` 记录**版本 1**（没有变量段）仍可读，变量视为全未设置；**版本 2** 的变量另**按名字**恢复（与教程 id/形状解析独立）：新内容还声明这个变量名就写回，已删/改名则丢弃并警告 `the tutorial variable '<name>' is no longer defined; dropped`。没有教程的存档不写 `TUTS`，旧存档没有它则从第 0 条开始。container 的观察记忆（`track:"add"`）属于运行时观察，**不进存档**（TUTS 仍版本 2）：读档后首个有效的 add 观察重新取基线，count 按存档里保留的库存立即判断；教程程序、物品 id 与探针在放置/读档时由层规则与当前注册表重建。带 `on_error` 的 container 读取错误分支（`TutorialTick::ReadError`）也只改当前教程：`TUTS` 仍**版本 2**、无新字段/新状态，当前教程按 id 照旧保存/恢复；`on_error` 本身随层规则重建，不入档。research 检测器同样不写 `TUTS`：它只读当前存档的 `RSCH`（`ResearchState`）与注册表（`research_researched`），`TUTS` 仍版本 2；读档后 research 叶按当前 `RSCH` 在下次世界界面 tick 求值（已被 TUTS 恢复锁存位的叶不再探针）；研究动作成功时 `RSCH` 随存档一起保存（`docs/SAVE.md`）。**§1.64 的 `dialog` 检测器页进度（每叶当前段）是临时显示状态，不写入 `TUTS`（仍**版本 2**、无新字段/新状态）；读档/重挂/`restore` 后当前 dialog 教程从第一段重新显示；完成 dialog 进入下一教程后下一教程进度照常保存；dialog 不经过事件表、不新增触发器/触发计数。**

**示例：建造特定方块并把位置写进描述**（`games/mine/tests/data/build_tutorial_demo/layers.ecfg` 的节选；双击仓库→按 B→选石头钻头→点矿石，建造完成后面板第 2 条描述里的 `{built_at}` 变成 `(9, 4)`）：

```
                subobject::
                    tutorial::
                        ui::
                            x:0.02
                            y:0.10
                        tutorials::
                            build_drill::
                                id:"build_drill"
                                description:"Double-click the stone warehouse, press B, pick the stone drill and place it on the stone ore."
                                detector::
                                    op:"build"
                                    kind:"drill"
                                    content:"stone"
                                    dump_position:"built_at"
                            centred::
                                id:"centred"
                                description:"Drill built at {built_at}. Press C to centre the view."
                                detector::
                                    op:"key"
                                    key:"C"
                                    trigger:"press"
```

**示例：先建造容器、再用 `container` 跟踪它**（`games/mine/tests/data/container_tutorial_demo/layers.ecfg` 的节选；同一个 `build_crate` 后面，层 1 接 `add_stone`（`target:"crate_at" track:"add" item:"stone"`），层 2 接 `hold_five`（`track:"count" item:"stone" count:5`）。双击石头仓库→按 B→STORAGE 里选 crate→点空地建出 crate 后，第 2 条面板要求 `ADD STONE TO THE CONTAINER` / `HAVE 5 STONE IN THE CONTAINER`，描述里的 `{crate_at}` 插值为建造位置 `(7, 4)`；把钻头掉的石头拖进 crate 触发 add / 攒够 5 块触发 count）：

```
                subobject::
                    tutorial::
                        ui::
                            x:0.02
                            y:0.10
                        tutorials::
                            build_crate::
                                id:"build_crate"
                                description:"Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell."
                                detector::
                                    op:"build"
                                    kind:"warehouse"
                                    content:"crate"
                                    dump_position:"crate_at"
                            add_stone::
                                id:"add_stone"
                                description:"Drop a stone on the crate at {crate_at}."
                                detector::
                                    op:"container"
                                    target:"crate_at"
                                    track:"add"
                                    item:"stone"
```

**示例：container 读取错误分支（`on_error`）**（`games/mine/tests/data/container_error_tutorial_demo/layers.ecfg` 的教程链；`await_crate` 的 `target:"crate_at"` 由后面的 `build_crate` 的 `dump_position` 前向声明——起层第一帧变量还没设置，`await_crate` 读取失败立即分支到 `build_crate`（日志 `world: tutorial 'await_crate' read error; branching to 'build_crate'`），面板直接是 `TUTORIAL 2/3` `BUILD crate`；建出 crate 后 `TUTORIAL 3/3` `HAVE 5 STONE IN THE CONTAINER`，把 5 块石头拖进 crate 完成 `hold_five`）：

```
                subobject::
                    tutorial::
                        ui::
                            x:0.02
                            y:0.10
                        tutorials::
                            await_crate::
                                id:"await_crate"
                                description:"Bring 5 stone into the crate at {crate_at}."
                                detector::
                                    op:"container"
                                    target:"crate_at"
                                    track:"count"
                                    item:"stone"
                                    count:5
                                    on_error:"build_crate"
                            build_crate::
                                id:"build_crate"
                                description:"Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell."
                                detector::
                                    op:"build"
                                    kind:"warehouse"
                                    content:"crate"
                                    dump_position:"crate_at"
                            hold_five::
                                id:"hold_five"
                                description:"Put 5 stone into the crate at {crate_at}."
                                detector::
                                    op:"container"
                                    target:"crate_at"
                                    track:"count"
                                    item:"stone"
                                    count:5
```
**示例：研究指定内容（`research` 检测器）**（`games/mine/tests/data/research_tutorial_demo/layers.ecfg` 的教程链；只用本体内容，任务方块在 (7,1) 层 2，ui 0.02/0.10。流程：双击 (5,4) 仓库 → 按 B 开侧栏 → 顶行 `TECH` 进科技树 → `Enter` 研究根节点石头仓库（扣 20 石、解锁）→ `Esc` 回世界：`study_storage` 当帧完成、面板 `TUTORIAL 2/2` `PRESS C` → 按 C 完成整条链）：

```
                subobject::
                    tutorial::
                        ui::
                            x:0.02
                            y:0.10
                        tutorials::
                            study_storage::
                                id:"study_storage"
                                description:"Select the stone warehouse, open TECHNOLOGY and research the stone warehouse."
                                detector::
                                    op:"research"
                                    content:"stone"
                                    kind:"warehouse"
                            press_c::
                                id:"press_c"
                                description:"Press C to centre the view."
                                detector::
                                    op:"key"
                                    key:"C"
                                    trigger:"press"
```
**示例：dialog 教程（非任务提示文本 + 蓝色 NEXT 点击）**（`games/mine/tests/data/dialog_tutorial_demo/layers.ecfg` 的教程链；只用本体内容，任务方块在 (7,1) 层 2、ui 0.02/0.10；`welcome` 不写 description，三段文本按序显示、每段都有蓝色 NEXT；点三次 NEXT 后当帧进入 `press_c`，按 C 完成；真输入冒烟里 NEXT 点击坐标 (50,147)、蓝色 RGB 110,180,255）：

```
                subobject::
                    tutorial::
                        ui::
                            x:0.02
                            y:0.10
                        tutorials::
                            welcome::
                                id:"welcome"
                                detector::
                                    op:"dialog"
                                    texts:["Welcome to the mine.", "Drag drops onto a warehouse to store them.", "Click NEXT to continue."]
                            press_c::
                                id:"press_c"
                                description:"Press C to centre the view."
                                detector::
                                    op:"key"
                                    key:"C"
                                    trigger:"press"
```
**任务条目的 `id`**：`tasks::` 的每条现在可写可选 `id`（deliver / rate 都可）：非空字符串、≤128 字节；同一内容的各条之间**有效 id**（写了 `id` 用它，没写用条目名）必须唯一——两个显式 id 相同、或显式 id 撞另一条目的条目名都拒绝，消息含两个条目名与 id。不写 id 的旧内容合法（有效 id = 条目名）。`TASK` 存档版本 3 保存当前任务的 id 并按 id 恢复当前步骤（内容重排/前面插入任务后仍对得上；id 找不到 → 回退到保存下标并警告；已完成而内容追加任务 → 从新任务继续；v1/v2 仍可读）。见 `docs/SAVE.md` 与 `docs/GAME_DESIGN.md` §1.59 ⑦。
矿物本身是一个内容条目（`games/mine/content/ores.ecfg`），`image` 是引擎读的两个字段之一（§1.18）：

```
ore::
    stone::
        image:"art/ore_stone.png"
```

物品也是内容条目（`games/mine/content/items.ecfg`），而 `image` 是它**唯一**一个引擎字段——它不在图上，
所以没有 `random_reverse`（`docs/TYPES.md` §6）：

```
item::
    stone::
        image:"art/item_stone.png"
```

矿物 `stone` 与物品 `stone` 同名，这不是冲突：id 按**种类**发号（`registry.h`），地图上那一格与能被搬走的
那个是两条互不相干的内容。

**掉落物**也是内容，用 `drop::` 表声明（`docs/TYPES.md` §8）。它是"躺在地上、不会被层更新、可以被指针
拖着走"的东西——这三件事是**掉落物这个东西本身**的性质，不是文件里的开关，所以条目下引擎只读 `image`：

```
drop::
    scrap::
        image:"art/drop_scrap.png"
```

条目的其余字段（例如"它是哪条物品掉出来的"）是设计者的：引擎现在不读它们（`docs/GAME_DESIGN.md` §1.25）。

**钻头**（`drill::`）与它挖的矿（`ore::`）是同一件事的两半（`docs/GAME_DESIGN.md` §1.26）：

```
drill::
    rig::
        image:"art/drill.png"
        dig_power:1.0        # 挖掘能力

ore::
    vein::
        image:"art/ore_vein.png"
        hardness:2.0         # 矿物硬度
        drop:"chunk"         # 挖出来的是哪条掉落物
```

这条矿出一个要 `2.0 ÷ 1.0 = 2.00` 秒，出的是 `chunk`。钻头站在矿**上面**：矿在它下面的瓦片层，
因为一个格子每层只放一个地块（`docs/GAME_DESIGN.md` §1.12）。

**仓库**（`warehouse::`）是"存放"的那一半（`docs/GAME_DESIGN.md` §1.27）：它是**场景地块**（不跑、不自动
更新），条目里说一件事——装得下多少。本体自己的那一个（`games/mine/content/warehouses.ecfg`，一字不改）：

```
warehouse::
    stone::
        image:"art/capacity_stone_warehouse.png"
        capacity:100         # 装得下多少件
```

把掉落物**拖到它上面**松手就进它的容器（满了会在 HUD 上说出来，掉落物留在原地）；**点一下**它，面板出现在
地块右下角，每一行是 **[贴图][本地化名称][数量]**——名字写在界面字符串表里
（`content.name.<种类>.<名字>`，其次 `content.name.<名字>`，见 `docs/TEXT.md`），没写名字就显示注册表里的 id。

**散点生成器的属性**：

| 属性 | 含义 |
|---|---|
| `kind` / `content` | 撒什么：内容类别与注册表里的名字（两者都必写）。只有地板、矿物、结构、机器占格子，撒别的东西在读文件时就被拒绝 |
| `min` / `max` | 数量的上下界。**可用格子不够时地图赢**：限制是规则，最小值是愿望——差多少会**说出来**（见下）。不写 `max` 就是不限 |
| `density` | **平均密度**：每个可用格子以它为概率被选中，所以数量在 `density × 可用格子数` 附近波动，再被 min/max 夹住。`density:0` + `min:5` 就是"正好 5 个，位置随机" |
| `floor` | **地板限制**：只落在**地板创建器那一层**上地板是这个名字的格子里。不写就是任何空格子；写了而这一层没有地板创建器 → **读文件时就拒绝**（它永远匹配不上） |
| `layer` | 撒在哪个瓦片层。通常是地板上面那一层：一格一个地块，所以撒在地板自己那层会一个也放不下 |

* 条目下**你自己的字段**（`name:`、`resources::`、以后的 `structures::` / `demands::`……）引擎不解释，
  和别的内容条目一样；但 `size::`、`floor::`、`scatter::` 里的字段**是引擎的**，写错名字会被**指名报告**
  （`size has no field 'widht'`），不会被忽略——被忽略的字段就是一层不是作者以为的那一层。
* **可用格子** = 在图内 + 散点那一层还没有东西 + 满足地板限制。地板先铺，所以"这一层已经有东西"包括
  地板；两个散点撒在同一层也不会互相压（后撒的避开先撒的）。
* **名字是数据，存在与否是注册表说了算**：名字没注册（或拼错）时，层照建，每个格子被拒一次，
  但**只报一条原因**（`world: 192 placement(s) refused in all, 1 reason(s) listed above`），
  画面上也写着原因——一个格子一条日志不是报告，是噪音。地板限制一个格子都不匹配时，散点放 0 个
  并说明（`asked for at least 6 and 0 cell(s) were eligible`）：空着不说才是问题。
* **撒下去的落点来自这一层的骰子**（`layer_seed(种子, 层号)`）：同一个种子给同一张图，不同种子给同一个
  矿场的不同布局——**数量由规则定，位置由骰子定**，和地块的翻转骰子是同一条规则。
* **一层一个地板地块**（不是一整张图一个）：这样每格都能单独换，`random_reverse` 也才有意义
  （一张覆盖全图的地块只有一个翻转决定）。实测（解析 → 规则 → 生成器 → 建层，同一台机器）：
  `full_flash` 铺 48×32 = **1536 个地块 / 769 个翻转 / 0.7 ms**；200×200 = 40000 个地块 / 23.6 ms；
  512×512 = 262144 个地块 / 130606 个翻转 / **154.6 ms**。

```sh
# 本体自己的故事：第 1 层 100x100，地板泥地，20 到 35 块石头（content/layers.ecfg）
./build/mine/debug/games/mine/mine_game --world story --world-view 1

# 一个包往故事里加层（games/mine/tests/data/story_content 是测试替身）：
# 它加的两层排在本体那层后面，成为第 2、3 层
./build/mine/debug/games/mine/mine_game --world story --world-view 1 \
    --packs games/mine/tests/data/story_content
```

![故事模式的第一层：本体内容里的 100×100 泥地，散点撒上去的 20 块石头](../games/mine/docs/images/world_story_en.png)

![放大之后：地板在下一层、矿石在上一层，各画各的](../games/mine/docs/images/world_story_zoom_en.png)

左上角那行 `层1/2` 是**玩家看的**：从 1 开始数，斜杠后面是故事描述的层数（故事没描述这一层、或者
无尽模式时只写当前层）。底部那行是**引擎的**编号（从 0 开始，与 `--mine-layer` 一致）。

数据里没有这一层、或者地板名写错时，画面**说明原因**而不是只显示一张空图：

![故事数据没有描述这一层](../games/mine/docs/images/world_story_none_en.png)
![地板名没注册：层照建，原因写在画面上](../games/mine/docs/images/world_story_bad_floor_en.png)

无尽模式（`--world endless`）仍然由 `(seed, 层号)` 推出来，规则未定（§7.9），所以它进的是空层。

    mods/
      example_data/             # 只有数据的模组：这是大多数模组的样子
        mod.ecfg
        content/structures.ecfg
      example_native/           # 带 C++ 模块的模组：用代码生成内容
        mod.ecfg
        native.cpp -> libexample_native.so

    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 \
        --content <一个内容包目录> --mods mods

`--mods` 可重复。不写 `--mods` 时用默认目录（与内容包同一批，见 §0 开头），所以模组也可以直接
放进游戏目录下的 `packs/`。模组的内容与本体内容进入**同一个注册表**，id 按注册顺序分配，本体内容先注册。

![本体内容 + 两个模组](../games/mine/docs/images/sandbox_mods_en.png)

```sh
# 上图（仓库里的两个示例模组，原生模块在构建目录里）：本体 6 项 + 游戏自带的 5 项（泥地、石头、第 1 层、
# 物品石头、石头仓库）+ 模组 6 项 = 17 项，bands 填充（M2.16 重出：这一屏的状态栏写着 17 CONTENT）
./build/mine/debug/games/mine/mine_game --world sandbox --start 1 \
    --content games/mine/tests/data/placeholder_content \
    --mods build/mine/debug/games/mine/tests/mods --fill bands
```

上图里 `structure #1..#3`、`machine #1..#2` 是本体内容，`structure #4..#5`、`machine #3..#6` 来自两个模组；
其中 `mod_tier_1_drill`…`mod_tier_3_drill` **不是写在数据里的**，是原生模组按自己的参数生成的。

---

## 1. 模组清单（mod.ecfg）

```
id:"example_native"            # 必填。唯一，只能用字母/数字/_/-/.
name:"Example (native)"        # 可选，给人看的；缺省用 id
version:"1.0"                  # 可选
description:"..."              # 可选
api:3                          # 原生模组必填：它编译时用的模组 API 版本（当前 3）
requires:["example_data"]      # 可选：依赖的模组 id（字符串或数组）
content:["content/a.ecfg"]     # 可选：要注册的内容文件，按顺序
native:"libexample_native.so"  # 可选：相对包目录的动态库
data::                         # 可选：模组自己的参数，本体不解释
    tiers:3
    label:"generated"
```

规则（都是"读不懂就拒绝"，不是猜）：

* 清单里出现**未知的键**会被拒绝——拼错的键就是一个不按作者意图工作的模组。模组自己的参数放
  `data::` 表里，本体只负责解析并通过 `mod_value()/mod_int()` 原样交回。
* `id` 必填且唯一；两个包用同一个 id 会被报告，第二个不加载。
* `requires` 指向不存在的模组 → 报错且**不加载该模组**（缺依赖不能半跑）。
* 依赖成环 → 报错，环上的模组都不加载。
* `native` 必须配 `api`；文件不存在、不是动态库、导不出入口、ABI 版本不符、库自称的 id 与清单不符
  → 报告并跳过，游戏继续跑。
* 内容文件先**全部解析**再注册：第二个文件坏了，这个包一个名字都不会进去。

## 2. 模组包的加载顺序

1. 扫描每个 `--mods` 目录（目录本身是包，或目录下每个子目录是一个包），文件名排序保证确定性。
2. 校验清单、查重、检查依赖。
3. 按依赖**拓扑排序**（同一层内按目录顺序，确定性）。
4. 逐个加载：先**解析**这个包的全部内容文件（不注册），然后打开库、校验、调用 `on_load`；成功后才把
   数据注册进注册表。这样 `on_load` 注册的自定义组件/tile 类型和接口覆写在任何该包内容注册、任何
   `ContentDefinitions::runtime` 构造对象之前就已经在共享注册表里。
5. 最后一次性把沙盒里已放置的格子**按名字**重新定位，并重建面板。

名字冲突**不合并**：谁先注册谁保留，后来者被报告为错误，但它的其它内容照常加载。冲突可能来自
本体内容、更早的模组，或同一个模组的更早文件——三种都报。

## 3. 原生模组

原生模组就是一个共享库，导出唯一一个符号：

```c
MINE_MOD_EXPORT const mine::MineModDesc* mine_mod_entry();
```

它编译时只需要头文件（`games/mine/include/mine/mod_api.h` 及其引用的 `t2d/core/types.h`、
`mine/registry.h`），**不链接本体的任何静态库**：模组是独立编译单元，用谁的编译器、哪个标准库都行。

因此跨过这条线的只能是**纯数据与函数指针**：没有 `std::string`、没有异常、没有布局未写明的 C++ 对象。
头文件本身是 C++（模组就是 C++），但它声明的 ABI 是 C。

```c
struct MineModApi {
    u32 abi_version;      // = kModApiVersion（当前 3）
    u32 struct_size;      // 这个结构体多大，见下
    void (*log)(void* self, u32 level, const char* message);
    ContentId (*register_content)(void* self, u32 kind, const char* name);
    ContentId (*find_content)(void* self, u32 kind, const char* name);
    const char* (*content_name)(void* self, u32 kind, ContentId id);
    const char* (*mod_value)(void* self, const char* key);   // 读自己的 data::
    i64 (*mod_int)(void* self, const char* key, i64 fallback);

    // 版本 2 追加：运行时类型与注册期接口覆写
    u64 (*find_component)(void* self, const char* name);
    u64 (*find_tile_type)(void* self, const char* name);
    int (*register_component)(void* self, const MineComponentDesc* desc);
    int (*register_tile_type)(void* self, const MineTileTypeDesc* desc);
    int (*override_component_interface)(void* self, u64 type_id, u32 interface_id,
                                        u32 expected_version, const void* replacement,
                                        const void** previous);

    // 版本 3 追加：整局游戏事件表的触发器提交（只在 on_load 里可用，见 3.2）
    int (*submit_event_trigger)(void* self, const char* event, MineEventTriggerFn trigger);
    int (*submit_event_info_trigger)(void* self, const char* event, MineEventInfoTriggerFn trigger);
};

struct MineModDesc {
    u32 abi_version; u32 struct_size;
    const char* id; const char* name; const char* version;
    int  (*on_load)(const MineModApi* api, void* self);   // 0 = 接受
    void (*on_unload)(void* self);
};
```

* `self` 是宿主交给这个模组的上下文。所有"代表这个模组"的操作都带着它，所以宿主没有全局状态，
  也不怕将来同时存在多个宿主。
* `struct_size` 让 API 可以**只追加**地长大：新函数加在末尾，老模组按自己的大小读，永远不会越界。
  只有已有字段改变含义时才动 `kModApiVersion`，那时老模组会被明确拒绝，而不是用错布局调用。
  当前 `kModApiVersion = 3`：版本 2 追加运行时类型与接口覆写，版本 3 追加事件表触发器提交；版本 1/2 的
  模组会被 `abi_version` 拒绝，要重新编译。
* `on_load` 返回非 0 即拒绝运行，宿主随即关掉这个库、什么都不留（包括它已提交的事件表触发器，见 3.2）。
  `on_unload` 在库被关闭**之前**调用，且保证此时宿主不在任何模组回调里（重载发生在帧之间）。
* 组件/tile 类型只能从 **`on_load` 里**注册或覆写；宿主用 `in_on_load` 限定。重载时先按相反顺序
  把所有覆写的 active 表恢复成注册表，再调用 `on_unload`、关库；同 id 的组件/tile 在新库的 `on_load`
  里是**原地刷新**（`ComponentType*`/`TileType*` 指针不变，已有对象继续有效），不是重复注册。
* 动态库**不是沙箱**：模组以游戏的权限运行，能做游戏能做的一切。ABI 校验管的是兼容性，不是安全。

一个最小原生模组（完整可运行版本见 `games/mine/tests/mods/example_native/native.cpp`）：

```cpp
#include <mine/mod_api.h>
#include <format>

static int on_load(const mine::MineModApi* api, void* self) {
    const i64 tiers = api->mod_int(self, "tiers", 1);          // 自己的 data:: 参数
    for (i64 tier = 1; tier <= tiers; ++tier) {
        const std::string name = std::format("mod_tier_{}_drill", tier);
        if (api->register_content(self, (u32)mine::ContentKind::Machine, name.c_str()) == 0) return 1;
    }
    return 0;
}

static const mine::MineModDesc g_desc{mine::kModApiVersion, sizeof(mine::MineModDesc),
                                      "example_native", "Example (native)", "1.0", &on_load, nullptr};

MINE_MOD_EXPORT const mine::MineModDesc* mine_mod_entry() { return &g_desc; }
```

### 3.1 自定义组件、tile 类型与接口覆写

版本 2 起，API 把运行时注册表交给模组（当前版本 3 继续提供这套接口）。一个组件就是一个 C 兼容的 ComponentDesc（数据布局 +
构造/析构 + 函数表），一个 tile 类型就是 TileTypeDesc（组件 id 列表 + 一张不透明函数表）。id
用和本体同一套 FNV-1a 算；ComponentDesc.abi_hash 必须是 mine::kModComponentAbiHash，否则宿主在
读取数据前拒绝。

完整可加载例子见 games/mine/tests/mods/example_runtime/native.cpp：注册一个自定义组件、一个
自定义 tile，并覆写内置 preview 接口；内容文件用 tile_type:"example:marker" 选中它。

* tile_type 为空时仍按 ContentKind 映射到内置 tile 类型；非空时必须命中共享
  TileTypeRegistry 里已注册的类型，TileRuntimeLibrary 按该类型的组件列表建 archetype。
* 自定义组件的数据块先零初始化，再调用 construct。TileTypeDesc 末尾追加了 shared 数组：每个
  组件一个 const void*，count 为 0 或 component_count；内置组件仍用内容数据里的 per-content
  shared（container/preview/drill；sys_building 的目标在实例数据里，不使用 shared），自定义组件用 tile type 给的 shared。shared 指针是
  模组静态数据，必须在该模组被加载期间有效。重载时宿主把已有 TileRuntimeLibrary 的 archetype
  shared 指针原地刷新，所以重载完成后旧对象和新对象都指向新库的 shared；从 on_unload 到新
  on_load 之间不要调用旧对象。
* 自定义 tile 通过 preview 组件接口绘制，所以要有内容可画就应包含 kPreviewComponent。它自己的
  不透明函数表会被保存、可按名查到，但游戏暂时不调用。
* ComponentDesc 末尾追加可选 save/load 回调，用于把自定义组件状态写进存档的 CMPT chunk：
  save(shared,data,out,capacity) 先以 out=null/0 查询大小，再写入；load(shared,data,in,size)
  返回消费的字节数，0 表示拒绝。两者必须同时给出，或同时为空。内置组件已由 PLOT 保存，CMPT
  不会再写它们。
* override_component_interface 只能在 on_load 里调用。宿主校验组件存在、expected_version 与
  注册的 schema 版本一致、接口存在、替换表以合法的 InterfaceTableHeader 开头；previous 返回
  原 active 表，可继续调用。覆写对已有对象和之后构造的对象都生效；on_unload 前宿主恢复注册表。
* 注册始终校验：descriptor 大小、ABI hash、同一次加载里的重复 id/name、未知接口、坏表头都会
  被报告，调用返回非 0。

### 3.2 事件表触发器（API 版本 3，`docs/GAME_DESIGN.md` §1.58）

版本 3 的 API 让模组把 C 回调**提交到整局游戏的事件表**（`mine/events.h` 的 `EventTable`；一张表由
`RuntimeContext` 持有，世界和每一层都通过 `MineWorld::use_events` 共享它，所以新世界/读档/换层后
触发器还在）。只有两种函数指针形状，且**不带 self**：

```cpp
using MineEventTriggerFn = void (*)();                          // 无参数
using MineEventInfoTriggerFn = void (*)(const char* info, i32 x, i32 y);  // 事件字符串 + 格子
inline constexpr const char* kModBuildCompletedEvent = "build.completed";
```

* `submit_event_trigger(self, event, fn)` 提交无参数回调；`submit_event_info_trigger(self, event, fn)`
  提交带字符串与位置的回调。事件名是 `kModBuildCompletedEvent`（或任意自己约定的命名事件）；`info` 是
  事件字符串（对 `build.completed`：目标内容名），`x`/`y` 是目标锚点格。
* **只在 `on_load()` 里提交**（和注册/覆写一样由宿主的 `in_on_load` 限定，别处调用记错误并返回非 0）。
  空事件名、null 回调、宿主没有 runtime context 都返回非 0 并记错误；成功返回 0。
* `info` 字符串是**宿主临时给的**，只在回调期间有效：模组要留下它必须自己拷贝。
* 回调里没有 `self`：不能用宿主 API，模组用自己共享库的静态状态（见 `tests/mods/example_runtime/native.cpp`
  的 `MarkerShared`）。
* **层也有一个内部监听**：每个 `MineLayer` 在自己所在的事件表上提交一个 `build.completed` 监听（`ContextInfoTrigger`，context = 层），用来把建造完成事件交给教程系统（`docs/GAME_DESIGN.md` §1.60）；它随 `use_events` 迁移（旧表摘掉、新表加上）、随层析构/换表移除。因此在一张有层的表上 `trigger_count("build.completed")` 比只算模组/用户触发器时多 1，`fire` 的返回值也把这一项算上；模组触发器的语义、顺序与回调参数不变。container 检测器不经过事件表（层探针直接读 container），不新增触发器、不改 `trigger_count`；container 的读取错误分支（`on_error`）也不经过事件表：读取失败直接改当前教程并写层日志 `world: tutorial '<from>' read error; branching to '<to>'`（`ReadError` 计一次事件），不新增触发器、不改 `trigger_count`（`docs/GAME_DESIGN.md` §1.62）；research 检测器也不经过事件表（只读 app 提供的 `TutorialResearchProbe`/`RSCH` 状态），不新增触发器、不改 `trigger_count`（§1.63）；dialog 检测器也不经过事件表（只由 app 的蓝色 NEXT 点击经 `dialog_advance` 推进页、核心 tick 读页），不新增触发器、不改 `trigger_count`（§1.64）。
* **生命周期由宿主管**：`ModHost` 在 `on_load` 失败（返回非 0）时、以及卸载（重载/关机）时在自己的
  `on_unload` 之后、关闭库之前把该模组提交的全部触发器用 `remove_context` 摘掉，绝不会调用已卸载或
  被拒模组的代码。触发器是代码，**不存档**；`on_unload` 期间不能再提交。
* C 接口只有"提交监听"：没有从模组 fire 或 remove 的入口（移除由宿主按模组整体做）。

最小示例：

```cpp
#include <mine/mod_api.h>

static void on_built() {
    // a build finished; only this module's own static state is reachable here
}

static void on_built_at(const char* info, mine::i32 x, mine::i32 y) {
    // info is only valid during the call; copy it to keep it
    (void)info; (void)x; (void)y;
}

static int on_load(const mine::MineModApi* api, void* self) {
    if (api->submit_event_trigger(self, mine::kModBuildCompletedEvent, &on_built) != 0) return 1;
    if (api->submit_event_info_trigger(self, mine::kModBuildCompletedEvent, &on_built_at) != 0) return 2;
    return 0;
}
```

完整可运行例子见 `tests/mods/example_runtime/native.cpp`（提交两种触发器、把观察写进自己的
`MarkerShared`），行为与卸载/重载清理由 `test_mod_runtime` 断言。

## 3.5 代码表模组：改本体自己的函数

共享库能注册内容、能跑自己的代码，但改不了本体**内部**的调用。代码表把这次链接推迟到启动时：**本体自己
也是一张表**（`mine.codetab`），`mine_game` 是一个**启动器**——它在内存里把本体表与模组表合并成一张符号表，
再填所有重定位（完整设计见 [`TABLES.md`](TABLES.md)）。

一个代码表模组就是**一个 `.codetab` 文件**，不需要 `mod.ecfg`、不需要目录结构：

    codetab build mod.cpp -o mod.codetab --id my_mod --version 1.0 --requires mine@1.0 --api engine.api

    <游戏目录>/
      mine_game
      mine.codetab              # 本体：整个游戏都在里面
      engine.api                # 引擎公开面
      engine.abi                # 启动器自己是什么 ABI 编的（模组的对照物）
      packs/
        my_mod.codetab          # 放进 packs/ 就会自动合并（按路径排序）

**用 dev 包里的 `codetab` 与头文件编，别的什么都不用管**：工具链会问编译器这次构建的 ABI 是什么，
把头文件按内容哈希，写进表里；加载时与 `engine.abi` 比，指纹相同就完全合并（`-O0` 编的模组和 `-O3` 编的
本体就是一个程序，差异只在日志里说一句），不同就拒绝并指名是哪个事实——另一个 `std::string` ABI、
头文件改了、机器没有这个 CPU 特性。**没有"降级加载"**：类型不同的模块调用本体时算出来的地址就是错的
（[`ABI.md`](ABI.md) §1.5）。

不想放进 `packs/` 就用启动器自己的开关指名：`./mine_game --table mods/demo_mod/mod.codetab`。

* **覆盖**：模组里的强定义顶掉本体的同名符号，**连本体自己的调用与 vtable 条目一起改道**；谁顶掉了谁写在
  启动日志里（`table: 'x' from 'my_mod' replaced 'mine'`）。弱定义（内联函数、模板实例、vtable）不覆盖，
  先到先得——那是 C++ 的 ODR，不是运行时的毛病。
* **改类**：重定义一个**非内联虚函数**就够了，vtable 里的那一项是重定位，合并时自动指向模组。
* **能碰什么由公开面决定**：模组向引擎索取的符号必须落在 `engine.api` 里——构建期 `--api` 就拒绝越界，
  加载期再查一遍并逐个指名。版本规则：清单内跨整个 major 放行，清单外同版本静默、相差一个 minor 警告后仍然
  加载、再远拒绝，major 不同一律拒绝（[`TABLES.md`](TABLES.md) §5.5、[`ENGINE_API.md`](ENGINE_API.md)）。
* **启动时合并，改表要重启**：表一旦放置，函数指针、vtable 指针、静态数据地址就散进了整个程序，热重载会把
  它们全变成悬空指针。`dlopen` 模组的热重载（`F5`）照旧。
* **例子**：`games/mine/tests/data/tables/mod_banner.cpp` → `mods/demo_mod/mod.codetab`：一个函数顶掉本体的
  同名函数，游戏自己的输出从 `Mine, unmodified` 变成 `Mine, modded`，报告里 1 条覆盖。
* **现在的缺口**：表只能放进 `packs/` 或用 `--table` 指名，**内容清单还看不见它**（`mod.ecfg` 没有 `table:`
  键）；数据侧的 `patch::` / `remove::` 也还没做（`TABLES.md` §9）。

## 4. 真机验证

仓库里带两个示例包（`games/mine/tests/mods/`，CMake 把它们组装进构建目录，和真实安装的布局一致），
`test_mod_package` 有 9 个用例 / 104 个断言覆盖它们，真机运行输出：

    mods: 2 of 2 loaded (1 native), 6 content registered, 0 error(s)
    sandbox: RELOAD: +0 -0   0 CELLS REMAPPED   0 LOST   MODS: 2 LOADED, 1 NATIVE, 6 CONTENT

覆盖到的失败路径（每一条都有断言）：清单缺 id、id 含非法字符、未知清单键、原生模组缺 `api`、
`requires` 指向不存在的模组、依赖成环、两个包同 id、两个模组注册同名内容、内容文件语法错（带行列号）、
内容表名拼错（警告而非错误）、原生库缺失、原生库不是库、ABI 版本不符、库自称 id 与清单不符、
`on_load` 返回非 0。以及：重载后 id 完全一致，不清理注册表而重复加载时全部报冲突。

## 4.5 游戏自己带的内容

`games/mine/content/` 是**游戏本体内容包**：它就是一个普通的内容包目录（同样的形态、同样的规则），
不同的是它在加载顺序的第一段，不需要任何命令行参数——而且它跟着**可执行文件**走：游戏目录下的
`content/` 优先，找不到时才回退到源码树。构建树里那一份是**构建时拷过去的**（"跑的就是构建出来的东西"），
所以改了 `games/mine/content/` 里的文件要**重新构建一次**再跑；发布包里那一份同样是拷进去的。
`--content <目录>` 是在它之后**追加**（不是替换，同一段，所以本体 id 仍然不会变）。

现在里面有：

    games/mine/content/
        pack.ecfg             id:"mine" name:"Mine"  —— 这个包是谁
        floors.ecfg           floor:: dirt::  —— 泥地，贴图 art/floor_dirt.png
        items.ecfg            item:: stone::  —— 石头（**物品**），贴图 art/item_stone.png（设计者给的第一件物品，§1.23）
        ores.ecfg             ore:: stone::   —— 石头（**矿物**），贴图 art/ore_stone.png（设计者给的第一块矿物，§1.21）
        layers.ecfg           layer:: entrance::  —— 故事的第 1 层：100×100、地板泥地、石头 20–35
        art/floor_dirt.png
        art/item_stone.png
        art/ore_stone.png

沙盒里打开就能看到它们：内容面板列出 `floor #1 DIRT`、`ore #1 STONE`（界面上的名字来自字符串表，`docs/TEXT.md`），空格键把泥地铺到格子上，
画的就是这张贴图；故事模式（`--world story`）进的就是 `layers.ecfg` 描述的那一层。**物品不在面板里**：
它不占格子，没有格子可以铺——但它的贴图照样在加载时解码好（展开内容列表里本体包那一行，会看到
`item #1 stone` 与 `ore #1 stone` 并列——注册表里的名字是小写的 `stone`，界面上显示的是本地化名称）。

![本体内容：泥地与石头](../games/mine/docs/images/content_dirt_floor_en.png)

## 5. 内容列表：在游戏里看谁加载了

加载结果不只在日志里。**开始界面**的 `CONTENT` 行（值就是 `1 PACK(S), 0 MOD(S)`）回车打开**内容列表**，
沙盒里按 `F6` 打开同一个列表，`--content-list 1` 直接以它启动。一行一个来源，按加载顺序排：
本体内容包 → 内容包 → 模组包；**没加载成功的也在列表里**——"哪个包没进来"正是打开它的原因。
每一行的路径是**包目录**（本体内容那行显示的是 `games/mine/content`）。

![内容列表](../games/mine/docs/images/content_list_en.png)

* 每行：`FILE` / `PACK` / `MOD` 徽标、id、版本、贡献的内容数与贴图数（`NATIVE` 标记带代码的模组），
  最右是状态 `OK` / `PARTIAL` / `FAILED`。**PARTIAL = 加载了但丢了东西**（例如某个名字已被先注册者占用）。
* 选中一行，下面给出它的路径；有错误先显示错误，否则显示它 `requires` 的东西或它自己的显示名。
* `回车`/`→` 展开选中的来源，列出**它注册的每一条内容**（`item #1 iron_ore`，就是存档里会写的那个 id）；
  一条内容都没注册的来源不展开（展开了也没东西可看）。`←` 收起。
* 最下面的 `MESSAGES` 是这次加载自己的报告：不属于任何一行的问题（目录不存在、表名拼错）在这里，
  错误与警告分色；某一行自己的错误不会在这里重复一遍。
* 列表里按 `F5` 就是重载：改完文件按一下，列表当场变成新的加载结果——这是设计者最常用的那个循环。

![展开一个来源：它注册的每一条内容](../games/mine/docs/images/content_list_fold_en.png)

![一个坏包：FAILED 行 + MESSAGES](../games/mine/docs/images/content_list_broken_en.png)

上面这些图不是手点出来的，而是**脚本隔着网络按键**跑出来的（调试输入服务器，见 `docs/SANDBOX.md` §10）：

```sh
./build/mine/debug/games/mine/mine_game --world sandbox --start --content <本体内容.ecfg> \
    --packs games/mine/tests/packs --mods build/mine/debug/games/mine/tests/mods \
    --input-server 7777 --headless --frames 100000 &
printf 'key press F6\nkey press RETURN\nshot /tmp/list.png\nquit\n' | nc 127.0.0.1 7777
```

## 6. 现在还不能做的（边界）

* **不能新增 `ContentKind`**：kind 列表是工程定义（`registry.h`），模组只能在既有 kind 里注册内容。
  设计者需要新类别时，那是本体的一处小改动。
* **实体没有内容表**：实体（`mine::types::Entity`，`docs/TYPES.md` §7）能被造出来、能跑、能被四叉树查到，
  但**没有 `entity::` 定义器**——设计者要的是"实体类"（`docs/GAME_DESIGN.md` §1.24），不是"实体 ecfg 注册器"。
  所以现在**能造出实体的只有 C++**：本体，或者代码表模组（`§3.5`）——数据侧暂时只能说"有这么一条内容"，
  说不了"在这一层放一个它"。**掉落物是例外**：它有 `drop::` 表（§0），所以"躺在地上的东西"能用数据定义。
* **没有数据说"哪里该有掉落物"**：`drop::` 说得清"有这么一种掉落物"，说不清"在这一层放一个"——
  世界视图的 `--layer-drops 1` 是**调试填充**（把注册表里的 `drop::` 每条铺一个），不是规则；
  拾取、背包、需求点名同样还没有（`docs/GAME_DESIGN.md` §1.25）。
* **没有数据说"哪里该有钻头"**：`drill::` 说得清"有这么一台机器"，说不清"在这一层放一台"——
  `--layer-drills 1` 同样是**调试填充**（每个 `drill::` 放在一个有矿的格子上），不是规则。
  **矿也不会被挖完**：一条矿脉有多少、挖完之后怎么办是设计者的（§7.3/§7.10），引擎只按时间出料。
* **仓库也没有"哪里该放"的规则**：`warehouse::` 说得清"有这么一种仓库、装得下多少"，说不清"在这一层放一个"；
  能放进容器的东西只有**掉落物**（`drop::`），而且**只有放进去的路**——`container` 的 `take` 还没有人调用
  （物流、机器取料都还没有，`docs/GAME_DESIGN.md` §1.27）。
* **没有 tick / 行为钩子**：游戏自己的模拟层还没写（M2），所以现在没有可以挂钩的地方。API 的追加式设计
  就是为它准备的：模拟出现后，`on_tick` 之类的函数加到 `MineModApi` 末尾即可。
* **内容侧仍没有补丁/覆盖机制**：同名内容报冲突而不是覆盖。运行时层现在允许 dlopen 模组在
  `on_load` 里覆写**组件接口的 active 函数表**（§3.1），这是行为覆写，不是内容字段 patch；修改
  别人定义的数值仍要等明确的内容覆盖语义。
* **原生模组改不了本体的内部函数**：`dlopen` 进来的库只能注册运行时类型、覆写组件接口表；它无法改变本体
  在链接时就绑定好的内部函数调用。要改内部函数
  与类，用**代码表**（§3.5、[`TABLES.md`](TABLES.md)）：**整个本体已经在表里**（`mine.codetab`，release
  806 节 / 2553 符号 / 9773 重定位，由 `codetab build` 编——工具链在打包前先把它链接成一个程序），`mine_game` 是启动器，模组表在启动时合并，
  强定义连 vtable 条目一起改道。表里还带一份**构建记录**（`abi=`）：`codetab build` 问编译器这个构建的 ABI 是什么，
  头文件按内容哈希；加载时指纹相同就**完全合并**（`-O0` 的模组与 `-O3` 的本体就是一个程序），
  不同就**拒绝并指名是哪个事实**（另一个 `std::string` ABI、头文件改动、CPU 缺特性）——没有"降级加载"
  （[`ABI.md`](ABI.md) §1.5）。所以模组请用 dev 包里的 `codetab` 与头文件编：指纹天然一致。
  测试：`test_code_table`（33 用例 / 333 断言）、`test_mine_table`（3 用例 / 17 断言）、
  `test_mod_runtime`（3 用例 / 61 断言，真实 dlopen 的组件/tile 注册、shared、状态存档
  CMPT、版本/ABI/重复注册拒绝、preview 覆写与卸载恢复）。加载时按 `requires`
  校验版本，并按**公开面**（`engine.api`）判断越界：清单内跨整个 major 放行，清单外同版本静默、相差一个 minor
  警告后仍然加载、再远拒绝，major 不同一律拒绝。
* **代码表模组有一层 ABI 边界**：名字解析只保证"符号找得到"，不保证类型布局、vtable 形状、内联函数体与编译开关
  一致。实测过十二处不一致（表里的 `try`/`catch` 不生效、vtable 槽位漂移段错误、`struct` 多一个字段静默读错、
  内联函数一个进程两种行为……），分析与方案见 [`ABI.md`](ABI.md)。
* **不隔离**：原生模组能崩溃游戏。调试工具、开发期加载，不要加载来路不明的包。
* **单线程**：加载与卸载都在帧之间；一个正在回调里的模组不会被卸载。
