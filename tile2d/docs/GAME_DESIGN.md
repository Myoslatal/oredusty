# 矿场自动化游戏 —— 需求与工程约束（工作稿）

> **本文档不预设游戏内容。** 资源、结构、需求的具体形式、配方、建筑、剧情、数值全部由设计者
> 提供，本文档只记录：① 已明确的需求；② 由这些需求推导出的工程约束；③ 需要设计者补充的内容清单。
> 模块与可执行文件用 `mine` 作临时名（来自"矿场"），最终命名随游戏定名一起改。
>
> **架构说明（M2.42）**：下文较早章节里的 `Tile`/`SceneTile`/`EntityTile`/`Warehouse`/`Drill` 类描述是
> 历史实现；当前模型是“对象只存数据 + 组件类型函数表 + regist/override”，见
> [RUNTIME.md](RUNTIME.md)。旧类已删除。

---

## 1. 已确认的需求（设计者原话，权威）

1. 游戏类型：**沙盒 / 工业自动化**。
2. 视角：**平面 2D**，不是横版。
3. 游戏内部存在一个**矿场**。
4. 矿场**有多层**。
5. **每层会生成不同的资源和结构**。
6. **每层会有一个或多个需求**。
7. 需求需要**通过特定方式提交原料或产物**。
8. 需求完成后**进入下一层**。
9. 存在两种模式：
   * **故事模式**：预先设定好的流程。
   * **无尽模式**：程序生成内容。
10. **贴图采用多边形风格**。
11. **没有玩家角色，所有玩家使用上帝视角操作游戏**。

12. **地块**：地图中**占据格子的固定物体**，包括地板、矿物、机器等。为保证之后的玩法，需要支持
    **2×2、3×3、2×3** 之类的大型结构地块。
13. **为了性能，地块分为两类**：
    * **场景地块**（场景、矿物、地板等）：**仅在需要时更新**；
    * **实体地块**（功能地块，例如机器）：**每 tick 或每 xx 秒更新**。

14. **实体地块继承场景地块**；**地块基类带一个布尔属性 `random_reverse`**，为真时在**地图初始化**时
    随机设定自身渲染：有 **50%** 的概率将自己**左右翻转渲染**。

15. **`random_reverse` 由内容作者定义**（写进内容数据），**`mirrored` 无需进入存档**；
    引擎会读的字段因此有两个：`image` 与 `random_reverse`。
16. **新增 `Floor` 类继承 `SceneTile`**，只多一个**地板标记**（告诉其他东西"我是地板"），
    并要有**对应的 `.ecfg` 定义器**（`floor::` 表）。
17. **第一份本体内容：泥地**（`floor:: dirt::`），贴图 `floor_dirt.png`。

18. **美术资源**：泥地的 `random_reverse` 为 **true**；**每个内容一个图片，不使用大图集**；
    命名不限，**官方内容包使用蛇形命名**；尺寸按需要**每 1 格 128 或 256 像素**，可以为其它值。
    （这就是 §7.13 的答案。）

19. **单矿物与散点生成器**（原话）："添加一个 single_ore（单矿物）类继承场景地块，层创建器添加
    散点生成器，以散点形式在指定 tile 层放置指定物体，包含最小生成数量，最大生成数量，平均密度，
    地板限制等属性。"

20. **左上角显示当前层数**（原话）："正式游戏中需要在左上角显示当前层数，格式为层1/层2"。

21. **故事模式第一层的内容**（原话）："设置故事模式第一层地图100*100,生成矿物石头，20-35个，贴图为给出图片"。
    本体内容因此有了**第一层**（`content/layers.ecfg`：100×100、地板是本体自己的泥地、散点撒石头 20–35 块）
    与**第一块矿物**（`content/ores.ecfg`：`ore:: stone::`，贴图 `content/art/ore_stone.png`）。这是设计者
    第一次给本体内容写数据，用的就是夹具与文档一直在演示的那套格式（§4、`docs/MODS.md` §0）。

22. **物品类与物品 ecfg 注册器**（原话）："添加物品类和物品ecfg注册器"。物品是**不在图上**的内容——机器
    产出、配方进出、需求点名、玩家携带的都是它——所以它有自己的一类（`mine::types::Item`）与自己的定义器
    （`item::` 表，`types/item_definition.h`）；引擎为它读的字段只有 `image`（§4、`docs/TYPES.md` §6）。

23. **第一件物品：石头**（原话）："创建物品石头 id=stone"。本体内容因此有了第一件物品
    （`content/items.ecfg`：`item:: stone::`，贴图 `content/art/item_stone.png`，64×64）。它与第一块矿物
    **同名而不冲突**：名字按**种类**发号，矿物是地图上占着格子的一格、物品是能被搬走的东西（§7.2 的第一项）。

24. **实体类与四叉树**（原话）："添加实体类，位置不与瓦片地图对齐，可以移动，交互，默认每tick更新除非
    特别声明更新间隔或不自动更新。为了保证性能，一个层运行时所有实体编入一个四叉树表便于快速检索一个位置
    一定范围内的实体"。（这一条先写成"位置不固定与瓦片地图对齐"，随即更正为"位置**不**与瓦片地图对齐"——
    按更正后的为准：位置是自由的，瓦片地图只是它旁边的参照，不是它脚下的格子。）

25. **掉落物类与定义器**（原话）："添加掉落物类和定义器，不自动更新，可以被鼠标拖动移动"。掉落物是
    **躺在地上、自己不变化、能被指针拖着走**的东西：它是实体的一种（§1.24），所以位置是自由的、进四叉树、
    能被查到；它有自己的 `drop::` 表，引擎为它读的字段是 `image`。

26. **钻头**（原话）："添加一个钻头类，类型为实体地块，可以被放置在矿物上，按照定义器设定的挖掘能力/矿物硬度
    计算时间，每段时间向外丢出一个矿物对应的掉落"。所以：钻头是**实体地块**（会跑的功能地块，§1.13），
    它站在矿**上面**（矿在它下面的瓦片层——一个格子每层只放一个地块，§1.12）；出一个掉落要多久 =
    矿的**硬度** ÷ 钻头的**挖掘能力**；时间到了就往外丢一个**那条矿对应的掉落物**（§1.25）。

27. **仓库**（原话）："添加仓库，类型为场景地块，通过定义器设定容量等参数，鼠标拖动掉落物到仓库上方即可把
    掉落物加入到仓库中，点击在地块右下角显示包含内部物品信息的ui，仓库对象中包含子对象container用于存储物品
    信息和处理存储功能并便于和其他代码交互，包含draginto子对象用于接收掉落物，包含click子对象接收点击信息"。
    拆开就是：**场景地块**（不跑、不自动更新）、定义器给**容量**、拖过来的掉落物进**容器**、点一下就在**地块
    右下角**看里面有什么；而 `container` / `draginto` / `click` 三个子对象各管一件事，并且都能被别的代码直接用。

28. **石头仓库与物品信息的显示**（原话）："我已经放置了贴图，添加一个石头仓库方块，容量100.以及我希望显示物品
    信息时包含物品的贴图，即[物品贴图][物品的本地化名称][数量]"。本体内容因此多了一个仓库
    （`content/warehouses.ecfg`：`warehouse:: stone::`，贴图 `content/art/capacity_stone_warehouse.png`——
    设计者自己放进本体包的那张，容量 **100**）；而仓库面板的每一行从此是
    **[贴图][本地化名称][数量]**：贴图是这条内容自己的那张，名称来自界面字符串表
    （`content.name.<种类>.<名字>`，其次 `content.name.<名字>`，都没有就显示注册表里的 id，`docs/TEXT.md`）。

29. **本地化名称功能**（原话）："添加本地化名称功能"。内容的名字是设计者写的 **id**（`stone`、`chunk`、
    `entrance`）——id 是存档与数据引用的东西，不是给人读的标签；界面上凡是显示一条内容的地方，现在都显示
    **本地化名称**：字符串表里有就用它，没有就用注册表里的名字（内容没了就是 `#<id>`）。查找只有一条链
    （`content.name.<种类>.<名字>` → `content.name.<名字>` → 注册表名字），实现在 `mine/content_name.h`
    的 `content_label()`，游戏里唯一的入口是 `MineApp::content_name(种类, id)`；**种类自己的词**
    （`ore`、`warehouse`…）是引擎的英文词汇，**不跟语言走**（设计者 M2.16 确认：不需要）。

30. **限制摄像头缩放为 40px-100px**（原话）："限制摄像头缩放为40px-100px"。游戏世界视图的相机因此只能把
    一格画成 **40–100 像素**：`mine/view_limits.h` 的 `kMinViewZoom = 40` / `kMaxViewZoom = 100`，
    在 `MineApp` 构造时交给相机（`set_zoom_limits`），所以**每一条**改缩放的路都受同一对数字约束——
    启动参数 `--view`、进层的自动取景、`+`/`-` 键、滚轮。40 是**还能看清并点中一格**的下限（再小一格
    只是一个点，指针挑不出来），100 是**一格占满屏幕**的上限；沙盒的相机是调试工具，仍保留自己的
    0.05–512（`docs/SANDBOX.md` §7）。这两个数是**常量**，不是内容数据：设计者 M2.16 确认不需要每层
    不同的范围。

31. **双击选中，上方居中显示物品信息**（原话）："使得包含container子对象的地块可以被鼠标双击选中，选中后会
    在游戏界面最上方居中显示物品信息"。拆开就是两条：**能被选中的是任何带 `container` 子对象的地块**——
    不是"仓库"一种，所以 `SceneTile` 多了一个问法 `container()`（默认 nullptr，仓库覆盖它，将来的机器输入侧也
    一样）；**双击**是选中的动作，落在有容器的地块上就选中它，落在别处（地板、矿、空地）就清掉选中。选中的
    地块把容器内容显示在**游戏界面最上方居中**：标题是它自己的本地化名字与"已用 / 容量"，下面每行
    **[贴图][名字][数量]**——与右下角面板同一份内容、同一个排版函数，只有位置不同。**一个指针一次只显示
    一处**：双击的第一次按下仍然是单击（右下角面板，§1.27），第二次按下选中、并把右下角的面板关掉；之后
    任何一次单击都把显示让回给右下角面板。双击的窗口是 0.4 秒（`mine/double_click.h` 的常量，不是内容）。
    设计者 M2.17 的三条补充：**"沙盒除了试玩部分需要该功能其他不需要"**——所以沙盒的**试玩**（按 `P` 进入的
    那个视图）也能双击选中，编辑状态不选；**"只需要装了什么就可以"**——面板只说容器里有什么，不说它是从
    哪来的（§7.10 的数据）；**"添加方框高亮提示"**——被选中的地块在**地图上**也标出来：占地大小的方框 +
    里面一层浅色（一格就是一格）。试玩里能被选中的是**能放在格子上的**内容，仓库现在是其中之一。
32. **`.ecfg` 的 `__include`**（原话）："为ecfg添加__include: #file 功能，加载时可以加载其他ecfg文件的内容
    放入include所在的位置解析"。所以：**一行 `__include: #<路径>` 被那个文件的内容替换掉，然后才解析**——
    不是"读进来当字符串"，也不是"另开一个文档"，而是**这一行的位置上就是那些行**。路径相对**写它的那个
    文件**（与内容文件引用美术资源同一条规则，`docs/MODS.md` §0）。被包含的文件顶格写，落进来时缩进到
    `__include` 那一行的缩进——所以一份片段能放进任何位置：顶层、`item::` 表里、表的表里。`<< ... >>`
    文本块的内容**原样**搬过去（那是值，缩进它会改掉值）。读不到、成环（a 引 b、b 引 a）、嵌套超过 16 层、
    `#` 后面没写路径，四种都是错误，而且错误信息里带着是**哪个文件的哪一行**要的它。片段要**带 `_` 前缀**
    （`_parts.ecfg`、`_ores/`）：内容包扫描时，名字以 `_` 开头的文件或目录**不是内容文件**——片段被自己读
    一遍、又被 include 一遍，同一份内容就会注册两次。片段还可以**自己声明**：`__not_main` 取三个值之一——
    `"skip"`（直接加载时**跳过**，不报错，重载也照样跳过）、`"true"`（直接加载时**报错**，只允许被 include）、
    `"false"`（与不写一样），两个布尔字面量 `true`/`false` 等价；别的值一律是错误，不会被猜成 `false`。引擎自带
    的三条加载路径（内容包扫描、模组宿主、沙盒重载）都按它跳过或拒绝，`EcfgDocument::main()` 让别的调用方也
    能问出文件自己说了什么。这个字段**属于文件**：被 include 时它不跟着内容走，所以包住它的主文件照常能加载
    （设计者 M2.18 的第三条："防止错误加载或重加载"）。
33. **层定义器的 `place_block`**（原话）："在层定义器中添加place_block字段，可以在指定位置放置具有指定属性的方块，格式为
    place_block:: / placement1:: / x:111... subobject:: / container:: / items:["aaa",100,"bbb",100]"（原文有换行与缩进）。
    于是：**一层可以在它自己说的位置上放一块指定的东西，并且一开始就装着指定的物品**。一条放置说四件事——**是什么**
    （`kind:"warehouse"` + `content:"stone"`，与 `scatter` 同一对字段）、**在哪个瓦片层**（`layer`，默认 0）、**在哪一格**
    （`x` 与 `y`，两个都要写：一格有两个坐标）、**装着什么**（`subobject:: container:: items:[名字,数量, …]`，名字是**物品**的
    名字、数量是正整数，写几个槽就是几个）。它在**地板之后、散点之前**落下——固定位置正是它的意义，而占住那一格之后
    散点就不会落在上面（与"一个格子一个瓦片层只放一个东西"同一条规则）。**"指定属性"今天只有容器一种子对象**
    （`subobject::` 是引擎的词，将来的机器输入侧、需求提交箱是同一层里的别的子对象）：别的名字直接报错，不会被忽略；
    读不到、装了注册表里没有的物品、容器装不下、格子在地图外，都会在**构建报告**里说清楚是哪一块、在哪一格。
34. **`building` 子对象与建造接口**（原话）："创建building子对象，包含对应地块的所需材料，建造时间，建筑分类（存储，
    加工，开采等，后续需要），提供建造相关的接口，包含can_place等方法在放置前判断对应的位置是否符合放着的条件，
    例如钻头必须放置在矿物上等"。于是：内容条目下可以写 `building:: materials:["stone",10,"chunk",2] time:5
    category:"extraction"`（材料是"名字, 数量"成对数组，与 `items` 同一套写法；时间是秒；分类今天有 storage /
    processing / extraction 三个，别的名字**报错**，将来要加新的就加名字）。地块通过 `SceneTile::building()`
    回答自己是不是建筑、要什么、多久、干什么用。**放置前的判断是 `MineLayer::can_place(placed, &why)`**：位置在
    不在图上、瓦片层有没有、那一格是不是空的、以及内容自己的条件——**钻头必须站在矿上**（同一格更低瓦片层里有
    矿），层构建时对钻头强制这一条，不合就进构建报告。
35. **定义属性与存档属性（享元）**（原话）："我们需要让地块和子对象的属性分为定义属性(例如1个仓库容量是100这一类
    固定属性)和存档属性（例如一个仓库里面有什么）并让他们区分起来，其中定义属性不可以在层设置中覆盖，地图上的所有
    同种地块读取同一份定义属性，参考享元设计"。于是：**一份内容条目 = 一份定义**（`TileDefinition`：容量、掉头、
    图片、挖掘力、硬度、掉落、`building`），它由 `ContentDefinitions` 持有、**活过所有从它建出来的层**；**一个地块
    实例 = 只存自己的状态**（容器里有什么、钻头挖到哪、脏不脏、朝向是哪次骰子给的）。地块通过 `SceneTile::definition()`
    拿到那一份共享记录，固定属性**都从它读**——所以一万块地板是一万个小对象加**一份**定义，不是一万份拷贝。
    **层设置只能写存档属性**：`place_block` 的 `subobject:: container::` 只认 `items`，写 `capacity:` 直接报错，
    定义属性改不动。
36. **建造侧边栏**（原话）："在游戏画面右边中间加入一个可以打开/收起的侧边栏，里面左边显示建筑类别，右边按照选择的
    建筑类别显示建筑贴图，可以选择，选择后会有方框高亮提示，以及在下方显示建筑名称和建造材料"。于是世界视图里按 `B`
    开合一条**屏幕右侧、竖直居中**的栏：左列是**建筑类别**（只有真的有建筑的类别才出现，顺序按数据声明），右列是
    该类别下**每一条建筑**（注册顺序，格子里画它的贴图，选中的那个加**强调色方框**），栏底一行写选中建筑的
    **名字**与**建造材料**（`材料 stone x10 chunk x2`，有建造时间就再写秒数）。它**只列有 `building::` 的内容**：
    没有建筑子对象的地板、矿不会出现在建造栏里。栏里的点击是栏的，不会同时落到地图上（与 §1.31 "一个指针一次只
    显示一处"同一条规矩）。**这一栏是模型加绘制**：`mine/build_sidebar.h` 管"有哪些类别、选中了谁、各部分在屏幕的
    哪里"，世界视图只负责画和把点击交给它。设计者随后定了形状：**紧贴屏幕右侧**、**竖长方形**、**大小固定**——
    所以栏宽 = 类别列 + 2 列小格子，栏高 = 4 行小格子 + 底部两行文字，不随内容伸缩；**贴图小一些**（每格 30 单位，
    原来 44）；一页放不下就**翻页**（右下角写 `1 / 2`，指针在栏上滚滚轮翻页，换类别回到第 1 页）。设计者又收窄了类别列
    （56 单位）把空间让给建筑：格子 34 单位、**一页 3 列 × 4 行 = 12 个**。栏的开合有一个**按钮**：紧贴右边缘、竖直居中的
    小方块：**收起时**它在屏幕右边缘竖直居中（箭头 `<`，是唯一的入口）；**展开时**它挪到**栏的左侧**（面板左上角，
    箭头 `>`，类别列在它下面），因为关掉一个东西的按钮该在它近的那一边。`B` 键照旧。

37. **建造的代价、选中的语义与建造动画**（原话）："使得玩家建造时使用选中的仓库内的物品（仓库选中后点击其他位置不要
    取消选中，改为再次双击取消选中），建造时要显示建造动画(一个扫描线经过地块，扫描线经过的地方显示按扫描线截断的地块
    贴图)"。于是：① **钱从选中的仓库里出**——放置前先按 `building:: materials` 逐项问 `can_afford`
    （`mine/build_cost.h`），不够就写一行"缺哪一样、差多少"并且**什么都不建**；没有选中仓库也不建（不是白送）；够才
    `pay_for` 再放。② **选中的语义**：点别处**不再**取消选中（"一个指针一次显示一处"说的是面板，不是"放下"），
    **再双击同一个地块**才取消；地块真的没了（换层、重载、`Esc`）仍然会清。③ **建造动画**：放下之后按条目的 `time`
    走一条**从下往上**的扫描线，线以下是**按线截断的贴图**（目标矩形切到线以下、UV 同比例切，不是新渲染特性），线本身
    是强调色亮带。模型在 `mine/build_animation.h`（谁在建造、走了多久、`progress()`、到点移出、离开层 `clear()`），
    所以这条扫描线是**可测的**，不靠看截图；**扫描线用的是地图自己的相机**（`world_camera_.screen_of`），不另算坐标。
    （注：本条的 `BuildAnimation` 类与 `under_construction` 运行时状态已在 §1.57 被 `sys_building` 中间方块取代；
    扫描线仍是"线以下画截断的完整预览"，只是现在画的是 `sys_building` 的**目标**预览，进度来自
    `SysBuildingData.elapsed/seconds`。）

38. **钻头的两张贴图与旋转**（原话）："修改钻头类，钻头应该拥有两个贴图，底座和可以旋转的顶部，绘制时要底座要直接绘制，
    顶部根据定义以每xx秒一圈的速度旋转"。于是：钻头的条目现在可以写 `image:"art/rig_base.png"`（**底座**，与别的
    内容一样）加 `top_image:"art/rig_top.png"`（**顶部**）与 `spin:4`（**每 4 秒一圈**）。两者都是**定义属性**
    （§1.35）：`Drill::spin_seconds()` 从那一份共享记录读，`Drill::spin_angle(秒)` 给出角度（`2π × frac(秒/圈)`，
    纯函数，不存每台的相位——所以同种钻头一起转，掉帧也不会让某一台变慢）。绘制时底座照旧一个四边形；顶部用**同一个
    四边形绕自己的中心转**那个角度画上去（引擎新增 `SpriteBatch::draw_quad_rotated`）。没有 `top_image` 的钻头就是
    一张图；没有 `spin` 的钻头不转；`top_image`/`spin` 写在**非钻头**的条目上不生效，写错类型/写成 0 会在读文件时报错。

    中心点：设计者随后补了一句——"在钻头定义器中添加spin_origin字段，表明顶部以贴图的哪个位置为中心旋转"，所以还有第三个
    字段 `spin_origin:: x:0.25 y:0.5`：**贴图自己坐标系**里的一点（(0,0) 是左下角、(1,1) 是右上角），不写就是正中，
    只写一半另一半取 0.5；越界、不是表、不是数字、表里有别的字段都在读文件时报错。它同样是定义属性，`Drill::spin_origin()`
    从那一份共享定义读。引擎为此把旋转中心做成参数：`core/math2d.h` 新增纯函数 `rotated_corners(矩形, 中心, 弧度)`，
    `SpriteBatch::draw_quad_rotated` 多一个带中心点的重载（原来那个等于"以正中为心"）。实测：`x:0.25` 的钻头转起来横杆会
    **甩出格子外**，以正中为心时不会。

39. **地块的完整渲染预览（`get_preview`），与从它取图的建筑侧边栏**（原话）："为地块基类添加get_preview接口，可以通过该接口
    获取地块的完整渲染预览，然后修改建筑侧边栏显示的建筑图标从该接口获取"。于是：地块基类 `Tile` 多了一个接口
    `[[nodiscard]] virtual TilePreview get_preview(秒 = 0)`（`types/tile.h`）。`TilePreview` 是一张**绘制清单**：按绘制顺序
    排好的图片（**第一张在最下面**），每张写清 `part`（空 = 条目自己的 `image`；`"top"` = 钻头会转的顶部，§1.38）、
    `mirrored`（是否左右翻转绘制）、`radians` 与 `pivot`（绕**图片自身坐标**里的一点转，`(0,0)` 左下、`(1,1)` 右上，§1.38）。
    它是**绘制清单不是像素**：逻辑层只说"画哪些图、怎么摆"，不碰纹理与 GPU——`types/tile.cpp` 里基类的默认实现返回空
    （基类没有定义，所以没有图）。`SceneTile` 答自己的 `image`，并按 `mirrored()` 决定是否翻转（§1.35 的定义属性；`秒` 不用：
    景物不转）；`Drill` 先答底座，**只有底座存在时**才把顶部追加成第二张——`radians = spin_angle(秒)`、`pivot = spin_origin()`，
    所以一次调用就得到"此刻完整的一台钻头"；没有底座时顶部**不单独出现**（世界视图此刻画的是回退色，预览跟着它）。建筑侧边栏
    不再自己按 `kind + name` 只查一张 `image`：`rebuild()` 用 `make_tile()` 造出该条目会放置的地块、问它的 `get_preview()`，
    存一份**0 秒静帧**（`BuildEntry::preview`，`mine/build_sidebar.h`），绘制时逐张画（`draw_quad_rotated`，查不到纹理的那张跳过）。
    **钻头的侧边栏图标因此第一次同时有底座和顶部**；世界视图的地图绘制路径本次不动。顺带修了一处页码 bug：图标与名字两个
    绘制循环原先拿**布局槽位下标**直接索引 `entries()`，第 2 页会画出第 1 页的条目，现在按 `page() * kPageSize + slot` 取
    （与模型自己的 `entry_at()` 一致）。

40. **建造中的建筑不更新、不接受交互；钻头预览带顶部**（原话）："钻头的预览图要带上top，以及建筑在建造过程中不应该更新/接受点击等，
    必须等到建造完成"。于是：① **钻头的完整预览就是两张图**——底座加会转的顶部（§1.39 的 `get_preview`，侧边栏 `rebuild()` 取 0 秒
    静帧），并且用**本体内容**（`content/` 里的石头钻头）钉了一条端到端断言；② 新增一个**地块实例状态**
    `SceneTile::under_construction()`——不是 `building::` 里的定义属性：同一种建筑的两块地可以一块在建、一块已完成（§1.35）。
    `BuildAnimation::start()` 真正开始扫线时置 true，扫线走完（`advance()` 到 `progress() >= 1`）或 `clear()`（离开这一层）时置回
    false；`time:0` 或没有时间的建筑一放下就是完成态；③ **建造中一律不做事**：`EntityTile::advance()` 不取回合，**时间也不攒**
    （cadence 不推进，所以建成后的第一回合是完整周期之后）、`SceneTile::refresh()` 跳过但把 dirty 留着（建成后补做）、仓库
    `Warehouse::on_click()` 不打开面板（已经打开的会关掉）、`PointerDrag` 跳过建造中的仓库（拖入判定当没人接，drop 留在原地）、
    app 的 `selected_plot()` / `select_at()` 不把建造中的建筑当选中、也不当付款仓库；④ **建造中的贴图用的是完整预览**：世界层
    跳过建造中的地块（`draw_world_layer`），由扫描线那一趟（`draw_builds`）拿 `get_preview(0 秒)` 的**每一张图**按线截断地画
    出来——钻头因此是底座**加顶部**的下半截，而不是只有底座；线上（还没扫到的地方）露出下面的地层。顶部取 0 秒静帧（不转），
    建成后照旧用世界时钟。

41. **建造菜单里选中的建筑要高亮**（原话）："建造菜单选中的建筑要高亮"。于是：§1.36 说的**强调色方框**现在真的看得见——
    方框原来在**界面那一趟**（`draw_build_sidebar`）画，而建筑的贴图在**图片那一趟**（`draw_panel_images`）画，贴图铺满整个格子，
    把先画的方框盖住了；现在方框改到图片那一趟里、**在该条目的贴图画完之后**再画（选中项指针比较，不再从槽位反推），所以
    有贴图的建筑选中时也有一圈强调色。格子里的名字仍在图片下面（本体的做法是名字与材料写在栏底那一行），本次只动方框。

42. **建造侧边栏的收起/返回按钮在任何选中状态下都可见**（原话）："修复选择建筑或建造时建造侧边栏返回按钮可见性切换的问题"。于是：
    侧边栏（展开时在面板左上、收起时在屏幕右边缘）的那个 `<`/`>` 按钮**始终画出来**，不随"有没有选中建筑"变化——原来
    `draw_build_sidebar()` 在"没选中建筑"的分支里提前 `return`，把末尾的 `draw_sidebar_button()` 一起跳过了，所以默认看不见、
    选中建筑才出现、放下建筑后选中被清空又消失；同一条提前返回也吞掉了翻页标签。现在**页码与按钮在分支之前无条件画**，
    详情行再按有无选中分别处理。

43. **掉落物堆：同物品靠近就自动合成一堆，一次只拖一个出来**（原话）："添加多个相同物品的靠得很近的掉落物自动合成一个掉落物堆的
    机制，掉落物堆和掉落物其他性质相同，但每次只能从中拖出一个物品来"。于是：`Drop` 多了一个 `count`（默认 1，**始终 >=1**），
    `count > 1` 就是**掉落物堆**——不新增子类，"堆"和"单个掉落物"是同一个类。判定与合并：同 `kind + id` 的两个 Drop 距离
    **<= `MineLayer::kDropMergeRadius`（0.75 格，与指针抓取距离是同一个数）** 时自动合成一个，**最近优先、距离相同取 serial 小者**，
    存活者**保持自己的位置**（后到的走进来，先到的不动）。谁会触发：钻头每次抛出改走 `MineLayer::drop()`（落地即并）；指针把东西
    **放开在堆旁**也会并回去（`Left` / `Refused` 两种结果都并，`Stored` 不并——它已经进仓库了）。**从堆里拖永远只拿 1 个**：按住
    一堆时堆自己 `count - 1` 留在原地，指针拿着一个**新造的 `count = 1`** 的 Drop 走（所以原地放回会并回去、拖远则地上变成
    "堆 + 单个"、总数守恒）；拖进仓库也只存 1 个（`DragInto` 一直是按 1 件收），**绝不可能一次存整堆**。堆的其它性质与掉落物
    完全一样：同一张图、同样大小、不被层 tick、identity 与位置就是它自己的（§1.25）。调试用：`MineLayer::dump_text()` 的实体行
    在堆上写成 ` at x,y xN`。

44. **建筑解锁：unlocked 是共享存档属性，只有解锁的建筑进建造栏**（原话）："为建筑子对象添加一个unlocked共享属性，进入存档，
    只有解锁的建筑才会出现在建造菜单里，可以通过定义器的default_unlock字段设置初始解锁状态"。于是：① `building::` 多了一个
    定义字段 `default_unlock`（bool，**默认 true**，不写就是解锁——老内容照旧可见，不会因为加了新字段突然从建造栏消失）；
    `unlocked` 本身**不是定义属性**，是**每份存档、每个建筑内容一份**的共享状态（不是每块地一份，也不是常量），住在
    `mine/building_unlocks.h` 的 `BuildingUnlocks` 里，key 是 `kind + id`，同一建筑的所有实例读同一份答案。② 建造栏（§1.36）
    只收 `unlocked` 的条目，所以一个类别里只有锁着的建筑时它整列都不出现；页面、选中、点击逻辑不变。③ 新存档 `reset()` 用
    每个建筑定义的 `default_unlock`；内容重载 `refresh()` 保留已有状态、新内容取默认、消失的丢掉（只适合 id 不变的重载）；
    游戏里的 F5 会重排 id，走的是**按名字**的存档路径：旧表 + blob → `ContentRemap::build(旧表, 新注册表)` → `apply_saved()`，
    这也是以后读存档的路径。④ 存档侧是版本化 blob：magic `'UNL1'`（`0x314C4E55`）+ version 1 + varint 条数 + 每行
    `kind(u8)` / `id(varint)` / `unlocked(u8)`；写**全部**条目（锁着的也写，否则默认值一改就丢信息）；读的时候 blob 里的 id
    属于存档自己的 `ContentTable`，所以必须经 `ContentRemap` 翻成当前 id——只改当前存在的建筑，解析不完整（magic/版本不对、
    截断、kind 越界、id 为 0 或过大、bool 不是 0/1、重复 kind+id、尾部多余字节）就**一行都不改**并返回 false。⑤ **本轮不落盘**：
    游戏还没有完整存档系统（设计者已确认），blob 与读回路径都已就绪，等存档接进来直接写。⑥ `set_unlocked()` 是以后科技/
    需求系统接进来的门（现在没有解锁 UI/触发器）。
45. **石头仓库成为建筑：造价 20 石头、10 秒、默认不解锁**（原话）："设置石头仓库为建筑，造价20石头，10s，默认不解锁"。于是：
    本体内容 `content/warehouses.ecfg` 的 `warehouse:: stone` 多了 `building:: materials:["stone",20] time:10
    category:"storage" default_unlock:false`（`image` 与 `capacity:100` 不变）——石头仓库现在是**存储类建筑**，而且是
    **默认锁定**的：新存档的建造栏里只有 Extraction（石头钻头，§1.34/§1.38），**Storage 整类都不出现**，直到以后有东西
    调用 `set_unlocked()`（§1.44）解锁它。造价 20 石头、10 秒建好；解锁后与别的建筑一样走"从选中的仓库里付钱 + 扫描线
    建造"（§1.37）。仓库本身的语义不变（场景地块、容器、拖入、点击，§1.27/§1.28）：**故事层里 `place_block` 直接放下的
    那块仓库不受影响**——层规则直接放置内容，不走建造栏，解锁与否不是放置条件。

46. **存档功能：`.t2dsave` 做成独立模块，Mine 的存/读入口接上**（原话）："做存档功能，格式命名为.t2dsave，存档做成单独的模块方便多个游戏，甚至是多个机制不同的游戏复用"。于是：
    ① **容器是框架的，内容是游戏的**：`t2d/save/archive.h`（header-only，CMake 的 `INTERFACE` target `t2d::save`）只做容器——
    magic、格式版本、游戏名、游戏版本、chunk 表；每个 chunk 是四字符 id + 游戏自己的版本 + 长度 + CRC-32 + payload，它不认识任何
    游戏的名字、格子或实体。格式、限制与"第二个游戏怎么复用"的完整说明在 `docs/SAVE.md`。
    ② **Mine 的六个 chunk**：`META`（会话、世界/层的种子与形状、世界时钟、镜头）、`CONT`（注册表名字表）、`UNLK`
    （`BuildingUnlocks`）、`PLOT`（按放置顺序的每块地：容器、计时、钻头产量、建造中）、`ENTT`（掉落物）、`BUIL`（进行中的
    扫描线）；`game` 是 `"mine"`，`game_version` 与每个 chunk 的版本都是 1。读档按**名字**把存档 id 翻成本次构建的 id，
    名字缺一个就整档拒绝（不会退回 id 相同的别的东西）。
    ③ **要么整座矿，要么什么都没有**：地块经 `MineLayer::place` 按存档顺序重放，放置规则第二次也照样生效——一块放不下、
    容器装不下存档里的东西，整档拒绝；`BUIL` 与 `PLOT` 的"建造中"必须一一对应（每块建造中的地恰好一条能恢复的扫描线）；
    只写 `alive()` 的掉落物；镜像计数在地块全部放好后用 `MineLayer::recount_mirrored()` 重算（放置时掷的骰子不是存档里的那个）。
    ④ **界面入口**：F7 保存、F8 读取，默认 `save.t2dsave`（当前工作目录），`--save <path>` 改路径、没写扩展名由
    `t2d::save::with_extension` 补上；`--load <path>` 启动即读档并直接进入世界视图（跳过开始/会话界面），失败回开始界面并报错。
    读档失败**不动当前世界**：`load_game_save` 先完整读、完整校验，成功才替换——替换前先 `building_.clear()`（旧地块还活着）、
    丢掉指针上拖着的掉落物，换世界后恢复会话/解锁/时钟/镜头、重建建造栏、清选中与双击。状态行文案进 `assets/text/ui.ecfg`
    （`world.save.ok/failed/no_layer`、`world.load.ok/failed/no_file`，三种语言）。
    ⑤ **不保存**：钻头的 RNG 流（读档后按内容 id/锚点重新播种，产出序列不保证逐位相同）、界面状态（选中、双击计时、
    拖拽、建造栏开合）；内容包/模组的加载列表本身也不进存档——存的是内容**名字**，读档用当前进程加载的那一套。
    ⑥ **测试**：容器 `tile2d/tests/test_save.cpp` 11/158（chunk、CRC、限制、两个机制完全不同的游戏共用一个容器）；模型
    `games/mine/tests/test_game_save.cpp` 9/152（会话/世界/地块/容器/掉落/建造/解锁/镜头的往返、换注册表按名字、缺内容/
    放不下/装不下/`BUIL` 不一致/坏容器整档拒绝、dead drop 不写、mirrored 计数重算）；全量 **35/35**（debug 与 release）。
    app 侧没有单测：存读入口靠模型测试 + 真机（见（三十六））。

47. **自动存档：每 5 分钟一次，手动退出游戏再存一次**（原话）："设置每5分钟/手动退出游戏（例如点窗口的叉）存档一次"。于是：
    ① **计时自动存档**：`MineOptions::autosave_seconds`（默认 300 秒，0 关闭；`--autosave-seconds <秒>`）与
    `MineApp::autosave_elapsed_`；`on_update()` 在世界视图的这一帧走完之后调 `maybe_autosave(dt)`：只有 `screen_ == World`
    且世界里还有层才累计，其它界面清零（**只在矿里计时**），到时先清零再 `save_game()`（失败不会每帧重试，等下一个周期）。
    手动 F7、成功的 `save_game`、`load_game_file`、`open_world` 都把计时清零——周期从最后一次存档起算。
    ② **退出存档**：窗口的叉（GLFW should_close -> 循环 break -> `on_shutdown`）与 `quit()`/调试 quit 都走 `on_shutdown`；
    在释放 `batch_` / `text_` 等 GPU 资源之前，只要内存里还有层（世界视图、会话/内容界面都算）且允许写，就 `save_game()`
    一次；失败只 warn，不阻止退出。开始界面没有层，所以不存。
    ③ **headless 约束**：headless 运行默认**不写存档**（截图/脚本不该污染 `save.t2dsave`），只有命令行显式给了 `--save` 或
    `--load` 才允许自动/退出写；窗口模式始终允许。判断集中在 `save_allowed()`，自动存档与退出存档共用；F7 是玩家明确按下
    的，不受这条限制。
    ④ **文案/日志**：成功沿用 `world.save.ok`（自动存档每 5 分钟在状态行显示一次 SAVED...），失败走 `world.save.failed`；
    自动触发与退出存档各多一条 `T2D_INFO("autosave: ...")`。没有新增语言键。
    ⑤ **没做**：存档槽位、自动存档的界面开关（只有命令行）、网络同步存档；本轮不新增测试二进制（app 无单测），靠模型层
    与既有的 F7/F8 真机路径验证。

48. **开始菜单子菜单：新建游戏输入名称、读取自动存档、存档列表**（原话）："在开始游戏菜单的子菜单内添加两个选项：读取自动存档和存档列表，存档列表子菜单内展示所有存档，每个存档展开后是最近的自动存档，原来的开始变为新建游戏，并需要输入存档名称，输入框功能要完备，例如cjk字符支持，退格，tab,方向键移动输入光标等"。于是：
    ① **菜单分页**：`MenuModel` 多一个 page（Main / StartMenu）。非沙盒主菜单是 World、Language、Content、Seed（无尽）、
    **Start Game**（进子菜单）、Host、Join、Quit；子菜单是 **New Game**、**Load Autosave**、**Save List**、Back（Enter 或 Esc 回主
    菜单）。Host/Join 仍在主菜单、不共享子菜单；沙盒没有子菜单（选沙盒时回到 Main 页）。
    ② **New Game 名称输入**：`TextInput`——UTF-8 文本 + 始终落在字符边界的字节光标，最多 48 个字符；CJK 与四字节 emoji 都算
    一个字符，C0 控制字符（tab 除外）、换行、DEL 与非法字节被跳过。编辑：Backspace 删前一个字符、Delete 删后一个、
    Left/Right/Home/End 移光标；**Up/Down 在 Input / Create / Back 三个焦点间环走**（Down 前进、Up 后退），**Tab 在输入框有
    焦点时插入制表符**（模型存真实的 tab，界面画成空隙；Create/Back 焦点下 Tab 不插入）。输入框画边框、文本、按前缀宽度画的
    caret，空时显示 placeholder；Enter 在 Input 或 Create 上都尝试创建，Back/Esc 回子菜单。错误按 `SaveLibrary` 的 locale id
    显示在面板与状态行（save.name.empty/invalid/long/exists/failed）。
    ③ **槽位即目录**：存档根目录是**当前工作目录下的 saves/**，每个槽位一个目录、目录名就是玩家输入的名字（CJK 允许），里面
    固定一个 **auto.t2dsave**（最近一次自动存档，不存历史）。名称规则：非空、合法 UTF-8、最多 48 字符/128 字节；不允许
    / \ : * ? " < > |、控制字符（tab 除外）、前后空格、结尾点、"."/".."、Windows 保留名 CON/PRN/AUX/NUL/COM1..9/LPT1..9（大小写不敏感，
    首个点前比较）；重名拒绝（目录已存在也算）。
    ④ **读取自动存档**：在所有槽位里取 auto.t2dsave 的 mtime 最新的一条（空槽不参与），设成 active 槽位后走与 F8 相同的
    `load_game_file`；没有自动存档时状态行说 `save.load_autosave.none`，失败留开始界面。
    ⑤ **存档列表**：打开时扫描 `saves/`；每个槽位一行（CJK 名原样显示），有自动存档的槽位可展开出一行"最近的自动存档"；
    上/下移动、Right 或 Enter 在头行展开/收起、Left 折叠、子行 Enter 读取、Esc 回子菜单；空列表说 `save.list.empty`，
    无自动存档的头行说 `save.list.no_autosave`。
    ⑥ **active 槽位**：New Game / Load Autosave / Save List 读取成功都把该槽位的 auto.t2dsave 设成 `active_save_path_`；
    `save_file_path()` 的优先级是 **--save > active > --load > 工作目录的 save.t2dsave**，自动存档、退出存档与 F7/F8 都跟随它；
    Host/Join 开始新会话时清掉 active，避免把别的槽位写坏。
    ⑦ **测试**：新 `test_text_input` 6/71、`test_save_library` 7/86、`test_save_list` 8/66；`test_mine_menu` 11/168 →
    12/274（子菜单行/进出、沙盒无子菜单、标签覆盖到存档界面 id）；`test_text` 9/367 → 9/439（三语言新键）；全量 **38/38**
    （debug 与 release）。app 的界面仍无单测：新游戏输入、读取与列表的真机流程见（三十九）。
    ⑧ **退出与平台**：世界视图按 Esc **先存档**再回本子菜单（不再经过会话屏，§1.49）；Linux 上窗口恢复默认 Auto（Wayland
    优先），中文输入法由 Ore 自己的 Wayland text-input-v3 客户端接（§1.49），`--platform x11` 只是兜底。

49. **四个界面问题的修复：Esc 回新开始菜单并存档、Tab 输入制表符、上下键切焦点、fcitx5 中文输入**（原话）："1) 游戏界面按 ESC 仍回到旧开始界面（Session 屏），不是新的 Start Game 子菜单；2) 按 ESC 回开始界面时也要存档一次；3) Tab 改为输入制表符，上下方向键用于切换焦点；4) 输入框无法触发 fcitx5 中文输入。"于是：
    ① **Esc 回开始菜单并存档**：世界视图的 Esc 先 `save_game()`（世界里还有层时；失败照旧在开始界面的状态行显示错误，但不阻止
    离开），再清掉选中/双击，`menu_.set_page(StartMenu)` 后 `screen_ = Screen::Start`——不再经过会话屏；开始界面画的就是
    Start Game 子菜单。
    ② **Tab 是字符，Up/Down 是焦点**：`TextInput::insert/set_text` 与 `SaveLibrary` 的名称校验都允许 0x09（tab），其它 C0
    控制字符、换行与 DEL 仍拒绝；含 tab 的槽位可以创建。名称界面里 Tab 不再切焦点：输入框有焦点时 Tab 插入一个制表符，
    Create/Back 焦点下不插入；Up/Down 在 Input→Create→Back 间环走（Down 前进、Up 后退）。输入框把 tab 画成两个空格宽的
    空隙，caret 用同一展开测量（模型里仍是 tab）。hint 改为 UP/DOWN choose、TAB insert、ENTER create、ESC back（三语言）。
    ③ **Wayland 原生 IME（zwp_text_input_v3）**：GLFW 3.5.1 的 Wayland 后端没有 text-input，所以由 **Ore 自己补**。新
    `src/platform/wayland_text_input.{h,cpp}`：从 GLFW 的 `wl_display`/`wl_surface` 拿显示与表面，registry 绑定
    `zwp_text_input_manager_v3`（version 1），创建 text input，监听 enter/leave/preedit_string/commit_string/
    delete_surrounding_text/done。输入框聚焦时 enable（set_content_type + set_cursor_rectangle + commit），失焦/换按钮/离开
    界面时 disable；commit_string 进 `InputState::add_text`，preedit_string 进新的 `InputState::preedit()`（`begin_frame()`
    不清它，commit/disable/leave 才清）；输入框把 preedit 画在 caret 处（accent + 下划线）。compositor 没有 manager 时
    warn 并 no-op。构建：root CMake `LANGUAGES C` + PkgConfig `wayland-client` + `wayland-scanner` + wayland-protocols 的
    `text-input-unstable-v3.xml` 生成协议代码（`ORE_HAS_WAYLAND_TEXT_INPUT`）；找不到就编译成 no-op，不阻塞任何平台。
    **X11 仍由 GLFW 的 XIM/char callback 工作；默认恢复 `WindowPlatform::Auto`（Wayland 优先），`--platform x11` 只是兜底。**
    ④ **测试/验证**：无新单测，测试计数不变（`test_text_input` 7/81、`test_save_library` 8/92）；全量 **38/38**（debug 与
    release）。窗口模式 `--platform wayland` 日志出现 `wayland text input: zwp_text_input_manager_v3 bound (version 1)` 与
    `text input object created`（`--platform x11` 没有这些行，走 GLFW 的 XIM）；lead 已在 Wayland + Vulkan 图形会话真机验证：
    名称框聚焦 `enter/enabled`，uinput 注入 `nihao`+空格，fcitx5 提交“你好”（`committed 6 byte(s)`）。无图形设备的环境仍可只验证协议对象创建。

50. **科技树：建造菜单的科技树按钮、分类、石头仓库根节点、研究扣料/解锁、WASD 视图**（原话）："在建造菜单返回按钮右边加科技树按钮；
科技树左边分类（暂时只有“入门科技”），添加石头仓库节点，研究消耗 20 石头，minlayer=1，根节点。research 子对象参数：cost（从选中的
仓库提取消耗）、parent（父节点，可多个，节点间画线）、is_root、tree（分类）、min_layer（最小第几层允许研究）。节点树位置由程序计算；
科技树界面支持 WASD 移动视图。"于是：
    ① **内容字段**：`TileDefinition` 多一个可选 `research`（types/research.h），`tile_definition.cpp` 解析 `research::` 表：cost
    （item 名字/count 成对，同 building materials）、parent（节点名字符串数组，可多个）、is_root（bool）、tree（非空字符串，分类）、
    min_layer（非负整数）；未知字段/类型错误报错。石头仓库本体内容（`content/warehouses.ecfg`）是根：cost `["stone",20]`、
    `is_root:true`、`tree:"intro"`、`min_layer:1`。
    ② **ResearchState**（mine/research_state.h）：每份存档每个研究节点一行（kind/id/researched），reset/refresh/researched/
    set_researched；编码 magic `RST1` + 版本 1 + varint 条数 + kind/id/bool，`apply_saved` 经 ContentRemap 按名字、坏 blob 整块
    不改。
    ③ **ResearchTree**（mine/research.h）：从有 research:: 的 tile 定义建节点（名字唯一），parent 必须存在、root 无 parent、
    非 root 至少一个 parent、不能成环；depth=从根最长路径，column=depth、同列按出现顺序排行（`kResearchColumnStep=4`、
    `kResearchRowStep=3`，`position()` 给布局单位）；`trees()` 按出现顺序去重；visible=根/已研究/任一 parent 已研究，
    prereqs_met=所有 parent 已研究；edges 是 parent→child。
    ④ **界面**：建造侧边栏返回按钮右边加 **TECH** 按钮（只在 sidebar 打开时显示），点它进入 `Screen::Research`（Esc 回世界）。
    左边分类列表（intro → `research.category.intro` "入门科技"），右边程序布局的节点图。树**自下而上**画：根在图底部居中，
    depth 越大越高（`y = graph.max.y - pan.y - depth*(node_height+gapY) - node_height`），同一 depth 的可见节点按出现顺序
    在图中心左右展开（`x = 图中心 + (place - (count-1)/2)*(node_width+gapX) - node_width/2`）；连线只画两端都可见的
    parent→child，起点是 parent 顶边中点、终点是 child 底边中点（多父各一条）。节点盒左边是图标方区（边长=节点高-8u），
    右侧是名称（min_layer>0 时下面再一行层号）；图标是节点内容自己的完整渲染预览：`definitions.find_tile` →
    `types::make_tile(def,node.id,0,{0,0})` → `get_preview(0)`，on_render 在 chrome 后按 preview image 逐张画
    （纹理 `image_key(kind,name,part)`、mirrored/pivot/radians 与侧边栏/地图一致），无贴图时只留背景与名称。
    鼠标悬停节点出现浮层 tooltip（鼠标右/下偏移、clamp 到屏内），内容：名称/ROOT、cost、min_layer、parents/ROOT、
    状态（已研究/可研究/前置未满足/层不够）；底部 details 保留选中摘要与 **RESEARCH** 按钮。
    节点颜色分已研究/可研究/前置未满足/层不够，选中框。鼠标可点分类/节点/按钮；键盘 Up/Down 选节点、Left/Right 切换分类、
    Enter 研究、Esc 返回；**WASD 按住按 dt 平移视图**，clamp 到图范围（树高超过图时可以向上平移看高层）。
    ⑤ **研究动作**：节点可见、未研究、所有 parent 已研究、按**玩家看到的层号**（第 1 层 = `index()+1`，`layer_reaches`）
    达到 `min_layer` 才可研究；从
    `selected_plot_to_change()` 的容器扣 cost（没选中仓库/不够给状态文案），成功后 ResearchState 记已研究、BuildingUnlocks 解锁
    同一内容（石头仓库研究后进建造栏）、`sidebar_.rebuild`、`save_game()` 写一次持久化（失败只报状态）。
    ⑥ **存档**：game_save 加 **RSCH** chunk（`R,S,C,H`，版本 1）保存 ResearchState；`GameSaveData.research`；旧存档没有 RSCH 时按
    无研究处理（后向兼容）。app 的 open_world reset、reload 按名字、load 应用、save 带上。
    ⑦ **测试**：新 `test_research` 13/141、`test_research_state` 5/35；`test_game_save` 9/152 → 10/159（RSCH 往返 + 无 RSCH 的
    旧档）；全量 **40/40**（debug 与 release）。界面真机截图见（四十一）。
    ⑧ **多节点测试**（设计者追加）：`test_research` 里造 1 root + 3 child + 1 grandchild（grandchild 一个多父），验证初始只
    root、研究 root 后 children 可见而 grandchild 不可见；研究一个 child 后 grandchild 可见（但仍需两个父才能研究）；只画
    两端都可见的边（0→3→5 条）；depth/同层位置。正式内容仍只有石头仓库一个节点。

51. **2×1 的任务方块 task_block**（原话）："进入mine游戏项目，添加一个2*1大小方块task_block（任务方块），包含task子对象用于处理任务系统，container子对象用于接收物品输入，先制作方块，任务系统之后实现"于是：
    ① **内容**：新 `content/task_blocks.ecfg`，用 `structure::` 表声明（存档里 kind 就是 structure，**不新增 ContentKind**），
    `tile_type:"task_block"` 选中新的内置 tile 类型，`capacity:100`（与石头仓库一致，设计者可改），`size:: width:2 height:1`；
    贴图 `art/task_block.png`（设计者给的 128×64 图）。**不写 `building::`**：先做方块，不进建造栏、没有造价与建造时间。
    **第 1 层放置**：`content/layers.ecfg` 的 `entrance.place_block` 在 (52,50) 放下它（2×1，占 (52,50)-(53,50)，
    石头仓库 (50,50) 右边隔一格），容器初始为空。**不能被建造**：它没有 `building::`，不进建造栏、没有解锁行，
    只由层数据放置（`place_block` 不经过建造栏与解锁，§1.33、§1.35）。
    ② **足迹机制（前置）**：内容定义的 `size::` 成为 `TileDefinition::width/height`（默认 1×1，1..4096；坏类型/越界/未知字段
    拒绝）；`make_tile` 的尺寸参数 0 = 用定义尺寸、非 0 显式优先；`MineLayer::place/can_place` 用同一规则解析足迹——
    place 的格子、越界、重叠、报告、写格全用整块足迹，can_place 对整块足迹做越界与占用检查，存档按放置时的实际足迹恢复。
    ③ **运行时组件**：新内置组件 `task`（`mine.component.task`；`TaskData` 只有一个预留 `u32`，**无接口表**、
    interface_count=0，注释写明任务系统以后给它状态与行为），并加入 `is_builtin_component`；新内置 tile 类型
    `task_block`（`mine.tile.task_block`，名字 "task_block"，组件顺序 task → container → drag → preview → building，
    role "task_block"）。`capacity` 的读取从只在 `warehouse::` 放宽到**所有地块种类**（任何带 container 的地块都能声明容量，
    坏值仍按现有风格拒绝）。
    ④ **测试**：`test_content_runtime` 八组件/五 tile 类型、task 名字/大小/无接口、task_block 组件顺序与 role、重复注册 13 条错误；
    `test_content_pack` 本体包图片 7 张/地块定义 5 个、task_block 的 image/tile_type/capacity/2×1 与 `make_tile` 建出地块的
    容器/拖入；`test_world` 的 2×1 定义足迹与 task_block 容器；`test_game_save` 存档往返 2×1 足迹与容器内容；
    `test_warehouses` 把"别种内容上的 capacity 被忽略"改为 floor 上的 dig_power，并注明原因；`test_mine_types` 的 `size::`
    解析与拒绝。
    ⑤ **任务系统**（当时留白；已在 §1.52 / M2（四十四）实现）：本条目只把方块、组件位与数据入口做好。

52. **任务系统：任务方块绑定多个任务，交付物品推进，点击查看进度**（原话）："实现任务，一个任务方块可以绑定多个任务，任务依次进行，首先实现第一个任务类型，为交付指定物品指定数量，通过container子对象交付。点击任务方块可以查看当前的任务进度和总进度，完成后交付截图作为证据"于是：
    ① **数据**：内容条目的 `tasks::` 表（`content/task_blocks.ecfg`）按书写顺序执行；本条目实现时每步只有一种类型 `deliver`（§1.53 增加了 `rate`）
    （`type:"deliver"`）+ `item`（物品内容名）+ `count`（大于 0 的整数），最多 **8** 条；空表 = 没有任务。`TileDefinition.tasks`
    保存定义，运行时 `TaskShared` 把 item 名字解析成本次构建的 item id（解析不到就报错并留空：该步永远无法完成，绝不跳过）。
    ② **交付**：`task` 组件从数据块变成带 `mine.interface.task`（count/current/step/advance）的组件；`settle_tasks` 在 container
    里数当前步的 (kind,id)，够数就**正好消费 count 个**并 advance，循环到下一个不满足的步为止。交付不是单独动作：物品一进
    container 就结算——拖动 `drag_receive` 之后、点击时、`place_block` 填充容器之后（`MineLayer::build`）、读档恢复容器与
    TASK 之后都跑一遍；没够数的物品留在容器里，就是“当前进度”。
    ③ **面板**：task_block 的 tile 组件顺序加了 `click`（Task + Container + Click + Drag + Preview + Building）。**单击**方块在它
    右下角打开任务面板：标题是本地化内容名；第一行 `TASK 当前/总`，第二行 `物品名 已有/需要`；全部完成第二行 `ALL TASKS DONE`，
    没有任务 `NO TASKS`（三语言字符串在 `assets/text/ui.ecfg`；面板没有图片行，它不是容器槽位列表）。
    ④ **存档**：新增可选 `TASK` chunk（count + 每条 plot 下标 + completed）；旧存档没有它则每个任务方块从 0 开始；内容把任务改短时
    completed **夹到任务总数**并往 `warnings` 写一条说明，不拒绝整档（`docs/SAVE.md`）。
    ⑤ **游戏本体内容**：`content/task_blocks.ecfg` 绑两条：`first_delivery` 10 石头、`second_delivery` 25 石头；第 1 层
    `place_block` 放下的那座方块容器空，玩家用拖动交付。`games/mine/tests/data/task_demo/` 是**只用于截图**的包：两层
    `task_progress`（26 石头 → 10 完成后剩 16：面板 TASK 2/2、STONE 16/25）与 `task_done`（40 石头 → 两个任务都完成剩 5：
    面板 TASK 2/2、ALL TASKS DONE）。
    ⑥ **截图证据**：![任务进度](../games/mine/docs/images/task_block_progress_en.png) 与
    ![任务完成](../games/mine/docs/images/task_block_done_en.png)（lead 用真实输入点开面板后截；文件名固定）。
    ⑦ **稳定 id（§1.59 加入）**：任务条目现在有可选 `id`（有效 id = `id`，缺省用条目名；非空、≤128 字节、同一内容内有效 id 唯一），`TASK` 存档升到 **v3**，在 `completed` 后保存当前任务 id、读档按 id 恢复（重排/插入后仍找对步骤，找不到则回退并警告；v1/v2 仍可读）。教程部分见 §1.59 与 M2（五十一）。

53. **第二种任务类型：按速率交付**（原话）："添加第二种任务类型，要求玩家至少以指定速度输入指定物品，例如>=3石头/s"于是：
    ① **数据**：`tasks::` 条目新增 `type:"rate"` + `item`（物品内容名）+ `rate`（件/秒，>0 的实数）+ 可选
    `window`（测量窗口秒数，>0，默认 **1.0**）。`rate` 步**不接受 `count`**，`deliver` 步**不接受 `rate/window`**；
    每种类型不认识的字段都拒绝，消息里给出该类型允许的字段。完成条件 = 最近 `window` 秒的滑动窗口内该物品
    累计输入 ≥ `ceil(rate × window)` 件（至少 1 件）；窗口内达标即完成，多出来的物品留在 container，完成时
    **正好消费需要的那些件数**。速率窗口随时间滑出而减少，面板显示实测速率（窗口内件数 ÷ window）与要求速率；
    如果这一步还有 `hold`（§1.54），面板再多一行"已持续 / 要求秒数"。
    ② **运行时**：`kTaskTypeRate`、`kMaxTaskWindowEntries=32`、`TaskDelivery{at, amount}`；`TaskData` 带
    `entries + recent[]` 窗口历史，`TaskFunctions` 加 `window_progress(now)` 与 `record(kind,id,amount,now)`
    （只记当前 rate 步的物品；`advance` 清空窗口，下一步从零测量）。`settle_tasks(object, now)` 按步类型分派：
    deliver 数容器，rate 问窗口；两者都正好消费 `count` 件才推进。`MineLayer::clock_seconds()` 由 `tick(dt)`
    推进（负数夹到 0，**不**计入“地块跑了一轮”的返回值）；`Tile::note_delivery` 记窗口，`drag_receive` 与
    `place_block` 填充容器都会记。
    ③ **存档**：后来升级为 `TASK` chunk **版本 2**，窗口与 hold 进度都会保存并在读档后继续（见 §1.55）。
    当时（§1.53 初版）窗口是实时状态、`TASK` 只存 `completed`。`docs/SAVE.md`。
    ④ **测试与 demo**：`test_tasks` 加 8 个用例（解析/ceil/window 默认与拒绝、窗口实测与滑出、可配窗口、
    deliver+rate 混合链、层时钟、新地块窗口初始为空、放不下的 rate 步永不完成；窗口随存档保留见 §1.55）。本体内容 `content/task_blocks.ecfg`
    的任务链**不改**（仍是两条 deliver，避免上一张截图失效）；rate 由测试与 `games/mine/tests/data/task_demo/`
    的 `machine:: task_block::`（`rate:3 window:5`，两层 `rate_progress` 10 石头 / `rate_done` 15 石头）演示。
    ⑤ **截图证据**：![速率任务进行中](../games/mine/docs/images/task_rate_progress_en.png) 与
    ![速率任务完成](../games/mine/docs/images/task_rate_done_en.png)（lead 用真实输入点开面板后截；文件名固定）。

54. **rate 任务的 hold：条件必须连续保持一段时间**（原话）："添加hold字段"（接上一轮"要不要持续判定"的提问）。于是：
    ① **数据**：rate 步新增可选 `hold`（秒，数字 **≥0**，默认 **0**）。`rate:3 window:1 hold:10` = 最近 1 秒窗口内
    ≥3 件，**并且这个条件连续保持 10 秒**才算完成；`hold` 省略或 0 保持上一轮"窗口内达标即完成"的语义
    （§1.53）。deliver 步不接受 `hold`（消息给出该类型允许的字段：rate 为 type/item/rate/window/hold）。
    ② **运行时**：`TaskStep.hold`、`TaskData.held`；`TaskFunctions` 加 `held()` 与 `tick(now, delta)` —— 当前 rate 步
    的条件成立时 `held += delta`，**条件一旦不成立立刻归零**（必须连续）；`advance` 同时清空窗口与 held。
    `MineLayer` 维护 task 地块列表，每个 `tick(dt)` 对它们先 `task_tick(dt)` 再 `run_tasks()`（跳过建造中），
    **不计入 tick 的返回值**——任务计时不是"地块跑了一轮"。
    ③ **结算**：`settle_tasks` 的 rate 分支在 `hold > 0` 时要求 `held >= hold`（否则仍是窗口达标）；两种都仍然
    正好消费 `count` 件并 advance，多出来的留在容器里。
    ④ **实时状态**：`hold` 的已持续秒数与窗口都由 `TASK` **版本 2** 保存并在读档后继续（见 §1.55；
    初版曾是不写档）。
    ⑤ **面板**：hold > 0 时面板在"TASK 当前/总"、"物品 实测/要求 每秒"之后**再加一行**
    `HOLD 已持续/要求 秒`（三语言 `world.task.hold`）；hold 为 0 的旧内容仍是两行。
    ⑥ **demo 与截图**：`games/mine/tests/data/task_demo/` 的 `rate_block.ecfg` 加 `hold:2`，并加一层
    `rate_hold`（20 石头，条件成立、HOLD 从 0 累计；用于"持续中"截图）。三张截图（`task_rate_progress_en.png`、
    `task_rate_done_en.png` 因面板多一行需重生成，以及新的 `task_rate_hold_en.png`）都由 lead 用真实输入生成：
    ![速率任务进行中](../games/mine/docs/images/task_rate_progress_en.png)、
    ![速率任务完成](../games/mine/docs/images/task_rate_done_en.png)、
    ![速率任务持续中](../games/mine/docs/images/task_rate_hold_en.png)。

55. **hold 与 rate 窗口进存档**（原话）："hold进入存档，完成后commit"。于是：
    ① **`TASK` chunk 升级到版本 2**：count u32；每条地块 plot u32 + completed u32 + **held f32** +
    **entries u32**（≤ `kMaxTaskWindowEntries`）；随后 entries 条 **remaining f32（剩余秒数）+ amount u32**。
    只写有 task 组件的地块；没有任务方块的存档仍不写这个 chunk（可选）。
    ② **为什么存剩余秒数而不是时间戳**：读档后层时钟从 0 开始，remaining 仍然准确，所以存档不必带层时钟；
    remaining = window - (now - at)，等于 0 的条目在保存时丢弃。读档恢复成 at = remaining - window——
    窗口在 at <= now - window 时丢弃，这个位置正好让这条交付**还剩 remaining 秒**（若照字面写 at=-remaining，
    会把交付放早整整一个 window，第一次 tick 就滑出）。**所以半程的窗口与 held 都会无缝续上**。
    ③ **读档顺序**：容器（PLOT）→ TASK（completed / held / 窗口）→ 对每个任务方块结算。若存档时 held
    刚好够 hold，读档的结算立即完成这一步并消费容器里的物品，和存档前一刻一致。
    ④ **旧档兼容**：`TASK` **版本 1**（count + plot + completed）仍可读，held=0、窗口为空；其它版本、越界/
    重复 plot、非 task 地块、entries 超限、remaining 非有限或 ≤0、amount=0、尾随字节都整档拒绝；缺 chunk
    的旧档仍全部从 0 开始。其它 chunk 的版本/格式**不变**。
    ⑤ **测试**：`test_game_save` 加 5 个用例——半程 hold 往返续跑（held≈0.8、窗口仍有 20 件、继续 1.3 秒后
    完成并正好消费 15 件、剩 5）、完成态往返、v1 兼容（completed 保留、held=0、窗口空、容器 20 件保留）、
    v2 坏记录整档拒绝（entries 超限/remaining 0、负、NaN/amount 0/held 负、NaN/非 task 地块/重复 plot/尾随
    字节/版本 3）、纯 deliver 往返（held 0、无窗口，payload 正好 count+4 字段）。
    ⑥ **提交**：commit 由 lead 在验证后统一执行（设计者原话的后半句），实现者不 commit。

56. **悬停框按地块足迹画**（原话）："做的非常好，现在继续，鼠标悬停在任务方块上显示的方块也应该是2*1的"。于是：
    ① 世界视图的悬停框不再只框指针所在的一格：先取 `top_plot_at(*world_pointer_)`，**有地块**就用
    `plot_box_on_screen(*plot)` 画整个 footprint（2×1 任务方块 → 2×1 框；1×1 地板/矿/仓库仍是一格；
    3×3 之类的大型结构自然是整个 footprint 的框），2.0f 强调色描边；**没有地块的空格**仍画原来的单格框。
    语义是"指针指着的是**它下面的这个地块**"（与双击选中框、建造扫描线同一套 `plot_box_on_screen`），
    不是"这一格"。
    ② **不改**：沙盒 / 试玩（playtest）视图的指针框仍按格画；`select_at`、底部状态栏文字（仍然说指针所在
    的格子与它上面的地块）、面板逻辑都不变。
    ③ **证据**：见（四十八）与截图 `task_block_hover_en.png`（lead 用真实输入生成；另外五张任务截图
    也由 lead 重新生成以体现 2×1 悬停框，文件名不变）：
    ![悬停框覆盖整个 2×1 任务方块](../games/mine/docs/images/task_block_hover_en.png)

57. **建造的中间方块 sys_building 与完成事件表**（原话）："非常感谢，现在修改一个游戏底层内容，一个方块被放置时先生成一个中间方块sys_building，该方块系统内置，无需内容包定义，大小可变，负责播放建造动画，建造完成后向触发监听建造行为的事件，执行事件表的所有触发器，触发器可由任意物体在游戏中携带对应的无参数/带string+位置参数的函数指针提交，随后把自己变成目标方块。顺便夸奖一下writer,token预算充足，全力去做"。于是：
    ① **中间方块**：`sys_building` 是**系统内置**的地块类型（`kSysBuildingTileType`，组件表只有 `sys_building` 一个组件：`SysBuildingData{target_kind, target_id, elapsed, seconds}` + `SysBuildingFunctions{progress, finished, advance}`），**无需内容包定义**：没有 `ContentKind` 条目、内容表里没有名字、任何内容包都不能声明它；它在存档里用保留身份（`kSysBuildingKind = Structure`、`kSysBuildingContentId = kMaxContentId - 1`），`PLOT` 写的是它目标的身份（见⑥）。大小**可变**：footprint 取目标内容的宽高（1×1 的钻头/仓库、2×1 的任务方块、3×3 大型结构都是同一种 `sys_building`）。`MineLayer::place_sys_building(registry, definitions, where, seconds, &report)` 在层里**先建好目标**（`make_tile`、钻头周期配置、随机镜像），把目标挂在层旁（`const Tile* build_target(const Tile& sys) const`/非 const 可达），再把一个 `sys_building` 地块放在目标占的格子上；`seconds == 0` 的条目一放下就是目标本身（不经过中间方块）。玩家从建造栏放置方块（app 的建造点击）：`can_place` 与"钱从选中的仓库出"（`can_afford`/`pay_for`）**不变**，通过后调用 `place_sys_building(..., picked->seconds, &report)`，日志在放置时说 `world: building <name> at x,y (<seconds>s)`；失败原因逐条 WARN。
    ② **建造动画**：层每个 `tick(dt)` 推进每个 `sys_building` 的 `elapsed`（`SysBuildingFunctions::advance`，负数时间夹到 0、不越界），**不计入 `tick()` 的返回值**（它不是"地块跑了一轮"）；`progress = clamp(elapsed / seconds, 0, 1)`，`seconds == 0` 视为已完成。世界视图按 `plot->sys_building().progress()` 画**从下往上**的扫描线，线以下画**目标**的完整预览（`target->get_preview(0)`，截断与 UV 同比例切），盒子用 `plot_box_on_screen(*plot)`——整个 footprint。`sys_building` 没有 click/drag/container/ticker/preview，因此**不取回合、不刷新、不接受点击和拖入，也不能被选中**（`selected_plot`/`select_at` 只认有 container 的地块，自然选不中；`pointer_drag` 的 `has_drag` 也找不到它）；HUD 对 `sys_building` 特判，显示目标内容、footprint、锚点和进度百分比（三语言字符串 `world.cell.building`：`BUILDING drill #1 STONE 1x1 AT 9,4 30%` 一类（种类名用 `content_kind_name`，名字用 `content_name`）；目标缺失时回退普通显示）。
    ③ **完成事件表**：`include/mine/events.h` 的 `EventTable`——**命名事件**（`kBuildCompletedEvent = "build.completed"`）与**四种触发器函数指针**：`void()`、`void(std::string_view info, GridPos position)`，以及带调用方 context 的 `void(void*)` 与 `void(void*, std::string_view info, GridPos position)`（带 context 的两种是 mod 宿主桥接 C 回调用的，见 §1.58）。`submit(event, fn)` / `submit(event, fn, context)` 提交，`fire(event, info, position)` 先拷贝当时匹配的触发器再按提交顺序**混跑全部形状**（触发器里再 submit 只影响下一次 fire），返回执行了几个；`trigger_count`/`clear`，以及 `remove_context(context)`（只删带该 context 的触发器并返回数量；null context 不删任何东西，没有 context 的 app/游戏触发器永不被它删）。`info` 是目标内容名，`position` 是目标锚点格。事件表是**整局游戏一张**：由 `ContentPipeline` 持有的 `RuntimeContext` 保存（`RuntimeContext::events()`/`event_table()`，跨内容重载存活）；`MineWorld` 默认自有一张（独立测试/工具），游戏里 `open_world` 与 `load_game_file` 在 world 建好/载入后调用 `world_.use_events(content_.runtime()->event_table())`（已有层随 world 一起换表），所以触发器跨新 world、读档和换层都在。**触发器是代码、不存档**：app 的 `log_build_completed` 在 `on_start` 首次 `load_content()` 之后由 `install_event_triggers()` 提交一次，之后不再重新提交；模组的触发器由 mod 宿主在卸载前移除（§1.58）。app 的触发器写 `world: built <name> at x,y`（旧日志从"放置时"挪到了"完成时"；放置时说的是 `world: building ...`）。
    ④ **变成目标**：扫完时层**先** `fire(kBuildCompletedEvent, target->definition()->name, plot.anchor())`（info = 目标内容名，position = 目标锚点格），**再**把目标换上去：同一 serial、同一批格子（网格每格 ref 从 `sys_building` 改写成目标的 kind/id）、同一 footprint；目标若 ticking 就进 `ticking_`、若带 task 就进 `task_plots_`；`sys_building` 地块销毁；目标在 spawn 时已配置好（钻头周期由矿的硬度 ÷ 钻头能力算出），所以落成后的第一个 tick 从整周期开始，**不补算建造时间**。
    ⑤ **旧机制移除**：`BuildAnimation` 类（`build_animation.h/.cpp`）、`Building` 运行时组件（`BuildingShared`/`BuildingData`/`BuildingFunctions`、`kBuildingComponent`/`kBuildingInterface`）与 `under_construction()` 运行时状态全部删除；§1.37/§1.40 的扫描线/"建造中什么都不做"由 `sys_building` 承担。内置注册终态：**组件 8 个**（container/click/drag/ticker/preview/drill/task/sys_building），**tile 类型 6 个**（floor/ore/warehouse/drill/task_block/sys_building）；floor `{preview}`、ore `{preview}`、warehouse `{container,click,drag,preview}`、drill `{ticker,preview,drill}`、task_block `{task,container,click,drag,preview}`、sys_building `{sys_building}`；generic structure `{preview}`、machine `{ticker,preview}`；重复注册的错误数 14。
    ⑥ **存档双向兼容**：`PLOT`/`BUIL` 的**字节布局与旧版完全一致**——`sys_building` 在 `PLOT` 里写成**目标**的 kind/id 和 ticking/drill/container 及其状态，`under_construction` 位写 **true**，layer/anchor/尺寸/mirrored 取 `sys_building`（与目标相同，镜像同时同步到目标）；`BUIL` 按 `PLOT` 下标写它的 `(elapsed, seconds)`，chunk 始终写出。所以**旧构建读新档**看到的就是"正在建造的目标地块 + BUIL 记录"；**新构建读旧档**时先读 `BUIL` 做下标/重复预校验，再逐条重建：有 `BUIL` 记录的地块要求 `under_construction==true`、`seconds>0`、`0<=elapsed<seconds`，用 `place_sys_building(seconds)` 重建 `sys_building` + 目标并恢复 elapsed、镜像和目标的 ticking/drill/container（与目标实际有没有该组件核对）；没有 `BUIL` 的 `under_construction` 地块整档拒绝；不一致（缺记录、记录指向非建造中、重复、越界、时间非法）都拒绝而不是猜。`TASK`/`CMPT` 仍按 `PLOT` 下标写读，**拥有者**解析为 `sys_building` 的目标（读写与读档结算都落在目标）；全档仍是"要么整座矿、要么什么都没有"。`docs/SAVE.md`。
    ⑦ **测试与 demo**：新 `test_events` 8 用例 / 43 断言；新 `test_sys_building` 9 用例 / 169 断言；`test_game_save` 17/263 → **19/334**（半程 sys_building 往返续跑到完成并触发事件、新档 PLOT/BUIL 逐字段字节检查、旧格式读入成 sys_building 与目标、BUIL 配对拒绝补全）；`test_content_runtime` 12/413 → 12/392（去 building 组件）；`test_world` 21/230、`test_drills` 10/136、`test_warehouses` 7/114 改为 `sys_building` 场景；`test_tasks` 20/235、`test_mine_types` 13/169、`test_mod_runtime` 3/61 去旧状态；全量 **48/48**（debug 与 release）。新 demo 包 `games/mine/tests/data/build_demo/`（一层 16x9 `build_showcase`：泥地、层 2 的 (5,4) 石仓库装 10 石、层 1 的 (9,4) 石矿）演示"双击选仓库 → B → extraction 石头钻头 → 点矿放置 → 中途进度 → 完成日志 → 钻头落成"：无头冒烟退出 0，日志 `content: ... 2 story layer(s), 0 error(s)`、`world: layer 1 is 16x9 with 3 tile layer(s): 146 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`。
    ⑧ **截图证据**（lead 用真实输入生成，文件名固定）：![sys_building 建造中](../games/mine/docs/images/sys_building_progress_en.png) 与 ![sys_building 完成后的目标](../games/mine/docs/images/sys_building_done_en.png)。

58. **事件表的 C 接口（native mod 提交触发器）**（原话）："非常棒，加上c接口，顺便夸奖writer"。于是：
    ① **整局一张表**：`RuntimeContext` 持有 `std::shared_ptr<EventTable>`（`events()` 两重载 + `event_table()`）；`ContentPipeline` 的 `runtime_` 跨内容重载存活，所以新 world、读档、F5 重载之后还是同一张表。`MineWorld` 新增 `use_events(std::shared_ptr<EventTable>)`（null → 给自己一张新的；已有层立即 `layer_->use_events(events_)`），默认仍自建一张（独立测试/工具）；app 的 `open_world` 在 `world_ = MineWorld(...)` 之后、`load_game_file` 在 `world_ = std::move(*loaded->world)` 之后各调 `world_.use_events(content_.runtime()->event_table())`；app 的日志触发器在 `on_start` 首次 `load_content()` 之后由 `install_event_triggers()` 提交一次，不再随新世界/读档重新提交。
    ② **EventTable 扩展**：四种形状按提交顺序**混合**执行——`void()`、`void(std::string_view info, GridPos)`、带 context 的 `void(void*)` 与 `void(void*, std::string_view info, GridPos)`；context 原样交回，`remove_context(context)` 只删带该 context 的触发器并返回数量（保持其余顺序；null context 不删任何东西；没有 context 的 app/游戏触发器永不被它删）。`fire` 仍先拷贝匹配项；空函数指针四种形状都忽略；`trigger_count` 统计全部形状。
    ③ **mod API 版本 3**：`kModApiVersion = 3`（版本 2 的模组建在 `abi_version` 被明确拒绝，manifest/夹具改 api:3）。`MineModApi` 末尾追加 `int (*submit_event_trigger)(void* self, const char* event, MineEventTriggerFn trigger)` 与 `int (*submit_event_info_trigger)(void* self, const char* event, MineEventInfoTriggerFn trigger)`；`MineEventTriggerFn = void (*)()`、`MineEventInfoTriggerFn = void (*)(const char* info, i32 x, i32 y)`、`kModBuildCompletedEvent = "build.completed"`（与 `kBuildCompletedEvent` 同文本）；`info` = 目标内容名，`x`/`y` = 目标锚点格；info 字符串只在回调期间有效（模组要保留得自己拷）。只能在 `on_load()` 里提交（`loaded_slot` 检查并记错误）；空事件名、null 回调、没有 runtime context 都返回非 0 并记录；成功返回 0。示例：`api->submit_event_trigger(self, mine::kModBuildCompletedEvent, &on_built)`。
    ④ **宿主桥接与生命周期**：`ModHost::Slot` 持有 `std::vector<std::unique_ptr<EventTrigger>>`（`EventTrigger{plain, informed}`），事件表里提交的是 `ModHost::event_trigger_plain` / `event_trigger_informed` 两个**静态适配器** + record 指针作 context（地址稳定）；informed 适配器把 `string_view` 先拷成以 0 结尾的 `std::string` 再调 `informed(text.c_str(), x, y)`。`unload()`（重载/关机）在每个 slot 的 `on_unload` 之后、`module.reset()` 之前 `remove_context` 掉该 slot 的全部触发器并释放记录；`load_native()` 里 `on_load` 返回非 0 的失败分支在 `restore_slot_overrides` 之后、关库之前同样清理——**不会调用已卸载/被拒模组的代码**。`self` 仍是 `on_load`/`on_unload` 期间的临时上下文，C 回调**不给 self**（严格保持无参数 / string+位置两种形状），模组用自己共享库的静态状态。
    ⑤ **测试**：`test_events` 8/43 → **14/87**（六种 context 行为）；`test_mod_runtime` 3/61 → **6/110**（两形状提交与参数、重载后重新提交、`unload` 后 `trigger_count==0`/`fire==0`、world/层共享表完成 `mod_marker` 的 `sys_building` 触发 C 回调、`EXAMPLE_RUNTIME_SUBMIT_FAIL` 返回 34 时宿主清掉已提交触发器且 `native_count==0`）；`test_mod_package` 9/104（"needs api:3"）；`test_sys_building` 9/169 → 10/187（`use_events` 换表）；全量 **48/48**（debug 与 release）。
    ⑥ **限制**：触发器不存档；C 回调没有 self（不能用宿主 API 提交/查询，只能靠模组自己的静态状态）；info 字符串只在回调期间有效；C 接口只提供"提交监听"，不提供从模组 fire/remove；不调用 `use_events` 的独立 `MineWorld`（测试/工具）仍用自己的一张表；旧 api:2 模组要重新编译（`abi_version` 拒绝）。


59. **任务方块子对象 `tutorial`：新手教程（检测器 / 主系统 / UI）**（原话，逐条）：
    a) "现在为任务方块添加一个子对象tutorial，负责新手教程部分，分为检测器，主系统，ui显示三个部分。教程记录进入存档，主系统负责处理教程进度，教程先后可以在地图ecfg定义里，每个教程需要分配一个id便于教程变更后游戏正常读取（顺便给任务系统也加上id），检测器定义里要支持与，或，异或等常规位运算表示需要同时完成/任意完成部分要求进入下一阶段教程，首先添加第一个检测器，检测按下制定按键，支持检测单点，长按一定时间等。ui显示位置在游戏左上角，可以ecfg定义中修改（数值为0-1,含义为屏幕比例），显示时显示教程要求和定义的教程描述"
    b) "异或，与等判断可以设置为持久，临时两种模式，持久模式完成后就标记为完成，对于异或可能会导致教程卡住，可以在定义中设置是否允许重试或失败后分支。临时模式只查看当时是否完成，一些瞬时完成的任务（例如建造特定建筑，只在建造完成触发一次成功的任务）可以选择单独持久记录/保持临时"
    c) "xor好像并不是那么容易失败，可以设置一个教程的某个任务完成一段时间后才对教程是否成功作判断，这样可以制作一些复杂教程，也会导致出现两个任务同时完成导致异或失败的情况并可以应用重试设计，对了，逻辑运算要支持多位与/或（多个任务全部完成/完成一个），以及嵌套"
    d) "直接说异或太出戏了，写成“只完成其中一个”"（UI 不出现"异或/XOR"，异或需求显示为"只完成其中一个：…"，英文 `ONLY ONE OF: …`；见本节 ⑥ 与 `docs/TEXT.md`）。于是：
    ① **配置位置**：地图 ecfg（`layers.ecfg`）的 `place_block::` 条目下 `subobject::` 里、与 `container::` 并列的 `tutorial::` 子对象（语法与字段表见 `docs/MODS.md` §0、`docs/GAME_DESIGN.md` §4）：`ui:: { x, y }`（0..1 的屏幕比例，缺省 0.02/0.10，即左上角、层标签下方）与 `tutorials::`（**文件顺序 = 进度顺序**）。每个教程条目：`id`（必写，非空、≤128 字节、同一块内唯一；**稳定读取键**，存档按它找回）、`description`（必写非空——**§1.64 起 dialog 教程的 `description` 可选**：不写合法（面板没有描述行），写了仍须为非空字符串（非串/空照旧拒绝）并照常显示为 dim 描述；非 dialog 教程仍必填；可以是 `assets/text/ui.ecfg` 的字符串 id，也可以是字面文字——本地化时 `locale.text(description)` 有表就翻、没有就原样显示）、`detector`（必写，下面 ②）、可选 `judge`（秒，≥0 的有限数，缺省 0=不延时）、可选 `retry:true`（失败重试）或 `on_fail:"<id>"`（失败后跳到另一条教程；必须是本块的另一条教程，不能指向自己；与 `retry:true` 互斥）。一份 `tutorial::` 最多 **16** 条教程，每条最多 **16** 个节点、**8** 个叶子、嵌套深度最多 **8**（**§1.63 起 `key`/`build`/`container`/`research` 四种叶子共用这 8 叶；§1.64 起含 `dialog` 五种叶子共用**）；超限/未知字段/坏值都在读地图时拒绝（`tutorial: ...`，由层规则读取器带上 layer 与 place_block 名字）；在带 tutorial 组件的地块（今天：`tile_type:"task_block"` 的方块）以外声明 `tutorial::` 时，地块照放，build report 记一条 `was given a tutorial, and it has no tutorial sub-object`。**没有 `tutorial::` 的任务方块没有教程程序**（组件在，但不显示面板）。
    ② **检测器**：`detector` 是一棵表达式树。`op:"key"` 是叶子——`key`（必写，按键名；大小写/空格/下划线/连字符不敏感，规范名如 `A`..`Z`、`0`..`9`、`Space`、`Enter`、`Escape`、`LeftShift`、`Equal`、`LeftBracket` 等，另收 `RETURN`/`ESC`/`DEL`/`LEFTCTRL`/`RIGHTCTRL`/`NUM0`..`NUM9` 别名，完整表见 `docs/MODS.md`）、`trigger`（`press` 缺省 / `hold` / `down` / `release`）、`time`（仅 `hold` 允许且必须 >0 的有限秒数；其它 trigger 写 `time` 拒绝）。`op:"and"/"or"/"xor"` 是多元算子（`detectors::` 至少 2 个条目、每个都是子检测器）；`op:"not"` 必须**恰好 1 个**子检测器（§1.60 新增 `op:"build"` 叶子与变量，见 §1.60 ①②；**§1.61 加第三种叶子 `container`、§1.62 给 container 加 `on_error` 读取错误分支、§1.63 加第四种叶子 `research`（研究内容状态检查）；§1.63 起未知 op 消息列表为 `key, build, container, research, and, or, xor and not`；§1.64 加第五种叶子 `dialog`（必须独立成条教程、非任务、无 mode、无需求），§1.64 起未知 op 消息列表为 `key, build, container, research, dialog, and, or, xor and not`**）。**多位与/或/异或 + 任意嵌套**：`and`=全部为真、`or`=任意一个为真、`xor`=**恰好一个**为真（不是奇偶校验：三项里 2 真/3 真都为假）、`not`=取反。每个节点（key 叶子或算子）可写 `mode:"persistent"` 或 `"temporary"`，缺省见 ③。
    ③ **持久 / 临时**：**缺省：key 叶子是 persistent、算子是 temporary**。`persistent` 节点一旦算出 true 就**锁存**在 `TutorialData.latched` 的对应节点位里，之后不再看它的输入（锁存值保持真，直到当前教程结束/失败处理清零；`latched()` 按当前教程的节点数取掩码）；`temporary` 节点只看**这一帧**。于是"按过一次"的持久叶子 + `and` 临时算子，就是先按过的键一直算数；持久算子在其子树同帧为真时锁存整个子树；临时叶子/算子可以表达"只在触发当帧成立"的瞬时任务（设计者原话里的"单独持久记录/保持临时"就是每个节点自己选 mode）。hold 叶子的已按住秒数存在 `TutorialData.elapsed[叶序号]`（按帧累加、封顶在 `time`，没按住归零），已经锁存的 hold 叶子不再关心 elapsed。
    ④ **主系统（每帧 tick）**：主系统是运行时组件 `tutorial`（`mine.component.tutorial`、接口 `mine.interface.tutorial`、`TutorialFunctions`；编译/解析在 `include/mine/types/tutorial.h` 与 `src/tutorial.cpp`，输入在 `include/mine/types/tutorial_input.h`）。每帧 `MineLayer::tick_tutorials(input, dt)` 按 `plots_` 顺序推进每个有教程程序的地块：先按**后序**（叶子按出现顺序编号）对整棵树求值——根为真后：`judge <= 0` 立即成功，当前教程 `current+1`，锁存/计时/elapsed 全部清零；`judge > 0` 的**延时判定**：根第一次为真的那一帧开始计时（`judging=1, judge_elapsed=0`，该帧不计 dt），之后每帧 `judge_elapsed += dt`（期间检测器照常求值、持久锁存与临时状态继续更新），直到 `judge_elapsed >= judge` 时看根：**仍真 = 成功**（推进到下一教程并清状态），**变假 = 失败**。**每帧最多推进/跳转一次**，下一教程从下一帧才开始求值；教程全部完成（`current == count`）后不再求值、面板隐藏。失败处理：`retry:true` → 清当前教程状态（锁存/计时/elapsed 归零）留在原教程重试（日志 `world: tutorial '<id>' failed; retrying`）；`on_fail:"<id>"` → 跳到目标教程、目标状态清零（日志 `world: tutorial '<id>' failed; branching to '<目标id>'`）；两者都没写 → 清 `judging`/`judge_elapsed`、**保留** latched 与 elapsed（当前教程不前进；之后根再为真会重新开始计时——持久锁存保留，所以可能卡住；设计者原话的"异或可能卡住，需要重试或分支"，例如 `xor(A,B)` 里 A、B 在 judge 期内都按了会判失败，写 `retry:true` 就能重来）；成功日志 `world: tutorial '<id>' completed`，若全部完成再加一行 `world: all tutorials completed`。`tick_tutorials` 的返回值是非 None 事件数，**不计入** `MineLayer::tick()` 的返回值；教程只在世界界面推进（研究/内容列表/存档界面暂停）。**§1.64 起 dialog 叶以 `dialog_page >= texts.size()` 为真（须所有预设文本显示完；tick 从不改页），由点击蓝色 NEXT（app）推进；最后一页点击后同帧完成并推进下一教程。**app 每帧用 `ore::InputState` 填 `TutorialInput`（`TutorialKey` 与 `ore::Key` 的键码逐个 `static_assert` 相等，见 `src/app.cpp`）。
    ⑤ **存档 TUTS（按 id 恢复）**：可选 chunk `TUTS`（fourcc `TUTS`，版本 1——§1.60 ④ 升为版本 2，记录多变量段，v1 仍读；`docs/SAVE.md`；**§1.64 dialog 页进度是临时显示状态、不写入 `TUTS`，读档/重挂从第一段重新显示，`TUTS` 仍版本 2、无新字段**）：每条记录 plot u32（`PLOT` 下标）、current u32、当前教程 id（完成时为空串）、latched u32、judging u8、judge_elapsed f32、elapsed_count u32（当前教程叶子数，完成时 0）、elapsed f32 × 数；建造中的任务方块状态在其目标上（拥有者同 TASK）。**没有教程的存档不写 TUTS**，旧存档没有它则全部从第 0 条开始。读档时 `load_game_save(..., const LayerRules* layers)` 新增最后一个参数（app 传 `&content_.report().layers`；nullptr 不重建教程、TUTS 记录按"内容已移除"警告跳过）：重建每个 `PLOT` 时按"瓦片层 + 锚点 + kind + content 名"在层规则的 `place_block` 里找 `tutorial::` 重新挂上程序，再读 TUTS：在程序里按 id 找当前教程——**找到**就恢复该下标与它的锁存/判定/elapsed（若叶子数与保存的不同 → 状态清零并警告 `changed shape; its progress restarted`）；**找不到** → 用保存下标夹到新教程数并警告 `the tutorial '<id>' this save names is no longer defined; resuming at step N`（保存下标超出新长度时再加一条 `clamped`）；保存时**已完成**（id 为空）且新内容追加了教程 → 从旧总数（新教程）继续、状态清零；id 为空且内容缩短 → 夹到新总数并 `clamped`；TUTS 记录指向的地块已没有教程程序（层规则删了 `tutorial::`）→ 整条跳过并警告 `names a plot that no longer carries a tutorial; skipped`；当前教程 `judge<=0` 时 judging 归 0（无效计时不恢复）。畸形 TUTS（版本不是 1、count 超过 `PLOT` 数、plot 越界/重复、judging>1、judge_elapsed 或 elapsed 非有限/负数、elapsed_count 超过 8、id 超 128 字节、截断、尾随字节）**整档拒绝**（`report.ok=false`，错误带 `TUTS`）。
    ⑥ **UI 面板**：世界视图的 overlay 最后一步画教程面板（`MineApp::draw_tutorial_panels()`，`src/app.cpp`；所以它压在其他 chrome 之上）：每个"有程序、valid、教程数 > 0、尚未完成"的地块各画一块（多个带教程的地块各自画、**不堆叠**）；位置 = `ui_x × 屏幕宽, ui_y × 屏幕高`（0,0 是屏幕左上角），再夹进屏幕内。三行：标题 `tutorial.title`（`TUTORIAL {}/{}`，accent 色，`current+1 / count`）、需求（text 色，由**当前检测器表达式**递归生成，空不占行）、描述（text_dim 色，`locale.text(description)`，空不占行）。（**§1.64 起 dialog 教程面板：标题 accent → 可选描述 dim（`locale.text`+`interpolate`）→ 当前段文本 正文色（`locale.text(dialog_text(page))`+`interpolate`）→ 蓝色 `tutorial.dialog.next`（NEXT/下一段/下一段，RGB 110,180,255）可点击行（仅 `page < dialog_texts()` 时显示，每页含最后一页）；无需求行；非 dialog 面板仍是只读三行文本、不能点击/跳过/静音、无动画**）。需求文案的 locale id 是 `tutorial.requirement.{press,hold,down,release,and,or,xor,not}`：press→`PRESS {}`/`按下 {}`，hold→`HOLD {} FOR {}s`/`长按 {} {} 秒`，down→`HOLD {}`/`按住 {}`，release→`RELEASE {}`/`松开 {}`，and→`{} AND {}`、or→`{} OR {}`（左折叠二元、多位重复）、not→`NOT {}`/`非 {}`；**xor 显示为"只完成其中一个：A / B"**（en `ONLY ONE OF: A / B`），子项用 `" / "` 连接；复合子检测器在非根处加括号（`(…)`），根不加。**任何语言都不出现 "xor"/"XOR"/"异或"**（`test_tutorial` 断言；§1.60 新增 `tutorial.requirement.build`）。完成或无效（无程序/空教程）时没有面板、`requirement` 为空。
    ⑦ **任务系统同时加稳定 id（TASK v3）**：`TaskSpec.id`（`docs/GAME_DESIGN.md` §1.52 ⑦）；有效 id = `id`（非空时）否则条目名 `name`（`task_id()`），`id` 非空 ≤128 字节，同一内容内**有效 id 必须唯一**（两个显式 id 相同、或显式 id 撞另一条目名都拒绝）；不写 id 的旧内容照旧合法。`TASK` chunk 升到**版本 3**：每条记录在 `completed` 后多一个当前任务 id 字符串（有效 id；已完成或链空写空串），读档时按 id 找回当前步骤（内容重排/前面插入任务后仍对得上；id 找不到 → 按保存下标夹取并警告 `the task '<id>' this save names is not in the content any more; resuming at step N`；id 为空 → 旧逻辑夹取，超过链长时保留 `clamped` 警告；已完成且内容追加任务 → 从旧总数继续）；v1/v2 仍可读（v2 没有 id、按保存下标加载）。细节见 `docs/SAVE.md`。
    ⑧ **游戏本体内容**：`content/layers.ecfg` 的第 1 层 `task_block` 的 `subobject:: tutorial::` 挂三条教程：`press_b`（按 B 单点按下；描述 `tutorial.press_b.description`：en "Press B to open the build menu." / 简 "按 B 打开建造菜单。" / 繁 "按 B 開啟建造選單。"）、`hold_w`（长按 W 1.0 秒；`tutorial.hold_w.description`："Hold W for a second to pan the view." / "长按 W 一秒移动视野。" / "長按 W 一秒移動視野。"）、`centre_and_zoom`（C 与 = 两键都按过；`and` 的持久叶子让 C 先锁存、之后单按 = 也算；`tutorial.centre_zoom.description`："Press C to centre the view, and = to zoom in." / "按 C 居中视野，按 = 放大。" / "按 C 居中視野，按 = 放大。"）；ui x:0.02 y:0.10。三条按文件顺序推进。演示/冒烟用的内容包是 `games/mine/tests/data/tutorial_demo/`（加一层 `tutorial_showcase`，16×9×3，泥地，层 2 的 (7,4) 放一块 2×1 任务方块）：三条教程 `warm_up`（按 B）、`hold_space`（长按 Space 1.0 秒）、`choose_one`（`xor` A 或 D 恰好一个 + `judge:0.6` + `retry:true`），描述是字面英文（演示"不在字符串表里的描述原样显示"），ui 0.02/0.10。
    ⑨ **测试与冒烟**：新 `tests/test_tutorial.cpp` **35 用例 / 860 断言**（键名/别名/键码往返；解析默认值与完整规则、逐项拒绝表、上限、唯一 id/on_fail/retry 互斥；tick 语义：press/hold/down/release、persistent 锁存与 temporary 每帧、and/or/xor/not 多位与嵌套、judge 延时开始帧不计/到期判真/变假、缺省失败保留锁存、retry、on_fail 分支、每帧最多推进一次、restore 夹取；需求文案 en/zh-Hans/zh-Hant 逐条 + 全文不含 XOR/xor/异或/異或；地图侧：place 挂程序/无程序/普通地块拒绝消息/在建 sys_building 的 target、tick_tutorials 逐帧只推进一条/事件数/无效跳过、两块独立、owner 是 target；存档侧：无教程不写 TUTS、原始 payload 逐字段、往返续跑、按 id 重排/插入、id 被删警告与 fallback、整块 tutorial 移除跳过、完成后追加、同 id 结构变化重启、畸形 TUTS 13 类拒绝）。`test_layer_rules` **28 / 912**（subobject tutorial 解析/拒绝/生成器透传、本体故事层教程挂载）；`test_game_save` **22 / 388**（TASK v3 原始字节、按 id 恢复/重排/删除/追加、v1/v2 兼容、版本 4 拒绝）；`test_tasks` **21 / 248**（任务 id 解析、空/非串/超长/重复拒绝）；`test_content_runtime` **12 / 425**（组件 9、tutorial 接口/实例大小、task_block 六个组件、重复注册 15 条错误）；全量 **49/49**（debug 与 release；`test_mod_runtime` 6/110、`test_events` 14/87 不变）。真输入无头冒烟（debug `--input-server`，`--content games/mine/tests/data/tutorial_demo --world story --world-view 1 --mine-layer 1`）：`content: ... 2 story layer(s), 0 error(s)`、`world: layer 1 is 16x9 with 3 tile layer(s): 145 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`、`world: tutorial 'warm_up' completed`、`world: tutorial 'hold_space' completed`、三张 1280×720 截图；`--lang zh-Hans` 推进到第 3 条时面板显示"新手教程 3/3"、"只完成其中一个：按下 A / 按下 D"。
    ⑩ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_press_en.png`（本体 story 层第一个教程：`TUTORIAL 1/3`、`PRESS B` 与描述）、`tutorial_hold_zh.png`（中文"长按 Space 1 秒"）、`tutorial_xor_zh.png`（中文异或需求"只完成其中一个：按下 A / 按下 D"，证明 UI 不出现"异或/XOR"）：
    ![Tutorial panel in English: TUTORIAL 1/3, PRESS B and the description](images/tutorial_press_en.png)
    ![Tutorial panel in Chinese: hold Space for one second](images/tutorial_hold_zh.png)
    ![Tutorial panel in Chinese: only one of them, press A / press D](images/tutorial_xor_zh.png)

60. **教程检测器 `build`（建造特定方块）与教程变量（`dump_position`）**（原话）：
    "非常不错，现在添加下一个教程类型，建造特定方块，可以通过建造事件trigger检测，同时支持把检测结果存入变量例如 dump_position:aaa"
    （ecfg 里字符串要带引号，示例写作 `dump_position:"aaa"`；下文是实现。）于是：
    ① **build 检测器**：`op:"build"` 是一种新叶子，只接受 `op`/`mode`/`content`/`kind`/`dump_position` 五个字段（`key`/`trigger`/`time`/`detectors` 写了拒绝）。`content` 必写、非空字符串：要检测的**目标方块内容名**；`kind` 可选、非空且必须是注册表知道的 kind 名（`item`/`structure`/`machine`/`recipe`/`layer`/`channel`/`floor`/`ore`/`drop`/`drill`/`warehouse`，存规范小写名，`"Drill"` 这种写法拒绝）：**内容名在不同 kind 间会重复**——`drill::stone` 与 `warehouse::stone` 的内容名都叫 `stone`，所以写 `kind` 才是“建造特定方块”，`kind:"drill" content:"stone"` 只匹配钻头；不写 `kind` 时同名任意 kind 都匹配（包括外部事件里 kind 为空的事件，见 ②）。`dump_position` 可选、必须是合法变量名（见 ③），表示把这次匹配的建造位置存进哪个变量。`mode` 缺省同 key 叶子=**persistent**（可 `temporary`）；按键的 trigger/time 不适用于 build 叶子。build 叶子和 key 叶子共用每表达式 **8** 个叶子上限，以及整个表达式 **16** 节点/深度 **8** 的界限（**§1.63 起 key/build/container/research 四种叶子共用这 8 叶预算**）。需求文案由 `tutorial.requirement.build` 生成（en `BUILD {}`、zh-Hans/zh-Hant `建造 {}`），参数是**内容显示名**：先 `content.name.<kind>.<content>`（仅当写了 kind），没有该字符串（`Locale::text` 返回 key 本身）再试 `content.name.<content>`，都没有就用 `content` 原文——所以 `kind:"drill" content:"stone"`（`ui.ecfg` 没有 `content.name.drill.stone`）显示 `BUILD STONE` / `建造 石头`，`kind:"warehouse" content:"stone"` 显示 `BUILD STONE WAREHOUSE` / `建造 石头仓库`，`content:"bench"` 显示 `BUILD bench`；需求文案**不**包含变量或 `{占位符}`。复合/嵌套/括号规则与 key 叶子相同（build 是叶子，不加括号）。`key`/`and`/`or`/`xor`/`not` 的允许字段不变（不接受 `content`/`kind`/`dump_position`）。解析期拒绝消息：缺 content `a build detector needs content`；非字符串/空 `content must be a string`/`content must not be empty`；未知 kind `unknown kind '<值>'`；非法变量名 `dump_position '<名>' must be 1..32 characters of ASCII letters, digits or '_', starting with a letter or '_'`；未知 op 消息列出 `key, build, and, or, xor and not`（§1.61 加 container 后为 `key, build, container, and, or, xor and not`；**§1.63 起加 `research` 后为 `key, build, container, research, and, or, xor and not`；§1.64 起加 `dialog` 后为 `key, build, container, research, dialog, and, or, xor and not`**）；全块 9 个不同变量名 `at most 8 dump_position variables are allowed`；叶子预算超限消息为 `at most 8 leaves`（key/build 共用；**§1.63 起 key/build/container/research 四种叶子共用；§1.64 起含 dialog 五种叶子共用**）。
    ② **检测经事件触发**：build 检测器不直接读世界状态，它读的是**建造完成事件**（`kBuildCompletedEvent = "build.completed"`，§1.58）：每个 `MineLayer` 在**自己的事件表**（与 `MineWorld`/整局共享同一张表，`events()`）上提交一个内部触发器监听 `build.completed`（`ContextInfoTrigger`，**context = 层**；构造时提交；`use_events` 换表时先从旧表 `remove_context(this)` 再在新表 submit，并清空尚未交给教程的收件箱——旧表的事件不带入；析构时 `remove_context(this)`；`MineWorld::use_events` 与 `install_layer` 都走层的 `use_events`，所以整局换表时监听随之迁移）。事件仍在目标替换 `sys_building` **之前**由层 fire（§1.57；info = 目标内容名，position = 目标锚点），所以真实建造事件在回调里还能查到待建目标：回调 `on_build_completed_event` 把它放进层的**教程收件箱** `tutorial_builds_`（`{content=info, kind, at=position}`），其中 `kind` 从本层 `build_targets_` 里找“system building 锚点 == position 且目标内容名 == info”的项得到 `content_kind_name(目标 kind)`；同一位置/同名匹配到多个不同 kind 时 kind 置空，找不到（例如 `layer.events().fire(kBuildCompletedEvent, "stone", pos)` 这种外部直接触发）时 kind 为空串。`MineLayer::tick_tutorials(input, dt)` 每次调用把收件箱物化成 `std::vector<TutorialBuildEvent>`（content/kind 是 string_view 指向收件箱字符串，仅本次调用期间有效），复制 `TutorialInput frame_input = input`，填 `frame_input.builds = events.data(); frame_input.build_count = events.size();`，每个有教程程序的地块用这份输入 tick；**调用末尾无论有没有教程地块、有没有事件都清空收件箱**。于是：`tick()` 里完成的建造在**同帧随后**的 `tick_tutorials` 里可见；同一帧多个事件按输入顺序取**第一个**匹配的（对每个 build 叶子单独找）；事件只在这次 tick 有效，下一帧不复用——持久叶靠锁存记住，临时叶只在事件所在帧为真；外部直接 `events().fire` 也进收件箱但 kind 为空，只匹配未写 kind 的检测器；教程每帧最多推进/跳转一次仍然成立（一帧里推进到下一教程，下一教程从下一帧开始看事件）；judge 延时与事件的相互作用照旧（事件帧起点/判定期内事件继续更新锁存；judge>0 时到点根假照样失败，`retry`/`on_fail`/缺省保留按 §1.59）。app 的键盘输入（`TutorialInput`）保持 `builds=nullptr/build_count=0`。
    ③ **变量**：每个任务方块（它的教程链）**一套**变量：槽位是 `TutorialData.variables[kMaxTutorialVariables]`（8 个），名字表是 `TutorialProgram.variables`（编译教程程序时按 `dump_position` 首次出现顺序分配，同名重复使用同一槽；解析器限一块最多 8 个不同变量名 `kMaxTutorialVariables`，变量名 `[A-Za-z_][A-Za-z0-9_]*`、1..32 字节 `kMaxTutorialVariableNameBytes`）。`dump_position` 只能写在 `op:"build"` 叶子上；匹配时把**第一个匹配事件**的锚点写成 `TutorialValue{kTutorialValuePosition, x, y}`（类型目前只有 `None=0`（未设置）与 `Position=1`；`TutorialFunctions.variable_get/variable_set` 读写，越界/未知 kind 归一化为 None/忽略）。持久 build 叶（含 `mode` 缺省）在**首次匹配并锁存**的那次写变量，之后即使再有匹配事件也不覆盖（已锁存的叶子直接为真，不再找事件）；临时 build 叶每次匹配都覆盖变量。变量**跨教程推进、失败 retry、on_fail 分支保留**（这些路径的 `reset_state` 只清 latched/judging/judge_elapsed/elapsed，不清 variables）；`restore`/重新挂教程程序时清空全部变量（`restore` 清，TUTS 读档随后按名写回，见 ④）；教程完成后变量仍在（属于这个任务方块），面板隐藏。变量当前唯一的消费者是**描述插值**（没有其它规则读它；后续检测器/条件可以再用）——**§1.61 起 `container` 检测器的 `target` 也读取 Position 变量做选块，并加入第三种检测器（见 §1.61 ③）；§1.62 起 container 可写 `on_error` 读取错误分支（变量保留）；§1.63 起 `op` 加第四种叶子 `research`（研究内容状态检查，不占变量、不写变量、无 `on_error`；变量仍只有 Position、仍只有描述插值与 container `target` 两个消费者；§1.64 起 dialog 叶也不占变量、不写变量、无 `on_error`）**。
    ④ **TUTS v2**：`TUTS` 升到**版本 2**（`docs/SAVE.md`）：每条记录在 `elapsed f32 × N` 之后加 `variable_count u32`，随后每个已设置变量（只写 `kind != kTutorialValueNone` 的槽，按槽位顺序）：`name`（字符串，u16 长度 + 字节，≤32 字节）、`kind u8`（目前只能是 `1` = Position；0 或其它值拒绝）、`x i32`、`y i32`。完成态也写已设置的变量（它们属于方块）。**版本 1 记录仍可读**（没有变量段，变量视为全未设置；新构建总写版本 2）；版本不是 1/2 拒绝：`the TUTS chunk is at version <v>, and this build reads versions 1 and 2`。变量段先按字段顺序读完再校验（与记录其它字段同一次读完再整体校验）：`variable_count > 8` 拒绝 `holds <n> variables, and a tutorial block has at most 8`；名字必须过 `tutorial_variable_name_valid`（消息 `names variable '<name>', and a variable name is 1..32 characters of ...`）；`kind != 1` 拒绝 `says variable '<name>' has kind <k>, and this build reads kind 1 (position)`；同一记录内变量名重复拒绝 `names variable '<name>' twice`；截断/超长名 → `a TUTS record cannot be read`；尾随字节、记录级畸形照旧拒绝。恢复：`PLOT` 重建与教程程序按 §1.59 的 id/形状规则 restore 之后（restore 已把变量清空），**按变量名恢复**——`view.find_variable(name)` 找到槽就 `set_variable(slot, {Position, x, y})`，找不到（内容删了/改名了变量声明）→ 整条记录仍然成功读入、该变量丢弃并往 `report.warnings` 写 `the tutorial variable '<name>' is no longer defined; dropped`（每条一次）。变量恢复与教程 id 找不到/叶子数变化/current 夹取/全部完成**互相独立**：只要新内容里还声明这个名字，变量照样恢复；反之 TUTS 记录因 owner 没有教程程序被整条跳过时不恢复变量，也不额外加变量警告（已有跳过警告）。
    ⑤ **触发器计数与生命周期**：每存在一个 `MineLayer`，它所在的事件表上就多一个 `build.completed` 内部触发器——`events().trigger_count("build.completed")` +1；`layer.use_events(new)` 把监听从旧表摘掉（旧表 -1）放到新表（新表 +1），同一张表重复设仍是 1 个；`world.use_events`/换层/`install_layer` 随层迁移；层析构从当前表摘掉（表若是整局的/外部还持有的，计数回落）。用户/模组触发器的语义、顺序、`fire` 的返回（按提交顺序跑完全部触发器，含层的内部监听那一项）都不变；只是有层在表上时 `fire("build.completed", …)` 的返回值比没有层时多 1，测试期望据此更新（`test_sys_building` 10/187、`test_mod_runtime` 6/110，用例/断言数不变，只改期望）。`test_events`（独立表）不变。
    ⑥ **UI 描述插值**：`draw_tutorial_panels` 里描述先 `locale_.text(tutorial.description())` 本地化，再调 `Tutorial::interpolate(description)`：把文本里 `{变量名}`（名字必须合法且在本块 `TutorialProgram.variables` 里**已声明**，且该变量**已设置 Position**）替换成 `(x, y)`（`std::format("({}, {})", x, y)`，负坐标同样写成 `(-2, 13)`）；未设置、未声明、非法名字的 `{…}` 以及不构成 `{名字}` 的括号（`{`、`}`、`{}`、`{aaa` 等）**原样保留**；`{aaa}` 在文本里出现多次就替换多次。插值只用于**描述**；需求文案（`tutorial.requirement.build` 等）不插值，也不显示变量名；标题不插值。示例：`Drill built at {built_at}. Press C to centre the view.` → `Drill built at (9, 4). Press C to centre the view.`。
    ⑦ **演示内容**：新内容包 `games/mine/tests/data/build_tutorial_demo/`（`pack.ecfg` id `build_tutorial_demo` name `Build tutorial demo` version `0.1`；只给 story 加一层 `build_tutorial_showcase`，排在游戏本体 `layer:: entrance::` 之后成为层 1/index 1；不进本体内容，不改本体的 `layers.ecfg`/教程链）：16×9、3 瓦片层、地板泥地（层 0）；层 2 的 (5,4) 石头仓库（`warehouse::stone`，`container:: items:["stone",10]`）；层 1 的 (9,4) 石头矿（`ore::stone`）；层 2 的 (7,1) 2×1 任务方块（`structure::task_block`，占 (7,1)-(8,1)），`subobject:: tutorial::`（ui 0.02/0.10）两条：`build_drill`（`op:"build" kind:"drill" content:"stone" dump_position:"built_at"`，描述 `Double-click the stone warehouse, press B, pick the stone drill and place it on the stone ore.`）→ `centred`（`op:"key" key:"C" trigger:"press"`，描述 `Drill built at {built_at}. Press C to centre the view.`）。两条描述都是**字面英文**（演示不在字符串表里的描述原样显示 + `{built_at}` 插值）；需求文案由 `tutorial.requirement.build` + 内容显示名生成：`content.name.drill.stone` 不存在，回退 `content.name.stone` = `STONE`/`石头`，所以第 1 条面板要求是 `BUILD STONE`（中文 `建造 石头`），第 2 条是 `PRESS C`。
    ⑧ **测试与冒烟**：`test_tutorial` **56 用例 / 1304 断言**（§1.59 的 35/860 + §1.60 新增：解析默认值与全 kind、拒绝表与 8 叶/8 变量边界、编译叶与共享槽、视图读写/interpolate/变量名规则、持久/临时 build tick、同帧首匹配 dump、持久只 dump 一次/临时每次覆盖、and/嵌套 or/xor、变量跨 advance/retry/branch 保留、restore 清变量与再 set、需求文案三语言、一帧最多推进一条；层侧：监听与收件箱、批次首匹配与清空、外部事件无 kind、监听生命周期/迁移/析构、TUTS v2 原始 payload 与按名恢复/重排/删声明/形状变化/完成+追加、TUTS v1 仍读、畸形变量拒绝）。`test_sys_building` 10/187、`test_mod_runtime` 6/110（只改计数期望）；`test_game_save` 22/388；全量 **49/49**（debug 与 release）。真输入无头冒烟（debug `--input-server 39481`，`--content games/mine/tests/data/build_tutorial_demo --world story --world-view 1 --mine-layer 1`）：双击 (470,365) 仓库（日志 `world: selected warehouse #1 at 5,4`、`world: it holds 10 of 100 (1 slot(s))`）→ `key press B` → 点 extraction 分类的石头钻头条目 (1098,246) → 点矿石 (742,365)（`world: building stone at 9,4 (5s)`）→ 等 5.2 s+ → 截图 → `key press C` → 截图 → quit，退出码 0。日志关键行：`world: built stone at 9,4`、`world: tutorial 'build_drill' completed`、`world: tutorial 'centred' completed`、`world: all tutorials completed`；三张 1280×720 截图（/tmp/build_tutorial_smoke_1.png、_2.png、_3.png）；第 2 张面板显示 `TUTORIAL 2/2`、`PRESS C`、`Drill built at (9, 4). Press C to centre the view.`（lead 用真实输入复跑生成正式截图）。
    ⑨ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_build_en.png`（`build_tutorial_demo` 第 1 条：`TUTORIAL 1/2`、`BUILD STONE` 与建造说明描述）、`tutorial_build_done.png`（第 2 条：`TUTORIAL 2/2`、`PRESS C` 与插值后的描述 `Drill built at (9, 4). Press C to centre the view.`）：
    ![Tutorial panel before the build: TUTORIAL 1/2, BUILD STONE](images/tutorial_build_en.png)
    ![Tutorial panel after the build: TUTORIAL 2/2, PRESS C, Drill built at (9, 4)](images/tutorial_build_done.png)

61. **教程检测器 `container`（container 对象跟踪：新增指定物品 / 指定物品达到指定数量，变量选块）**（原话）：
    "非常不错，现在加入第三种检测类型，container对象跟踪，支持通过变量选择方块，跟踪类型包括新增指定物品，指定物品达到指定数量"
    于是：
    ① **container 检测器**：`op:"container"` 是第三种叶子（**§1.63 起 `op` 还有第四种叶子 `research`；§1.64 起第五种叶子 `dialog`（必须独立成条教程、非任务、不参与组合）**），只接受 `op`/`mode`/`target`/`track`/`item`/`count` 六个字段（**§1.62 起还接受可选 `on_error`，共七个**；`key`/`trigger`/`time`/`content`/`kind`/`dump_position`/`detectors` 等写了拒绝，消息 `field '<字段>' is not allowed in a 'container' detector`）。`target` 必写字符串、合法变量名（`tutorial_variable_name_valid`：`[A-Za-z_][A-Za-z0-9_]*`、1..32 字节；非法消息 `target '<值>' must be 1..32 characters of ASCII letters, digits or '_', starting with a letter or '_'`），并且**必须是本块某条教程的 `dump_position` 声明过的变量**——解析完全部教程后才校验（可前向引用后面教程的声明；未声明拒绝 `target '<名>' is not a declared variable (declare it with dump_position)`；全块没有 `dump_position` 也是同一句）；运行时 `target` 是变量槽位（`TutorialProgram.variables`），读 `TutorialData.variables[槽]` 的 Position `(x, y)` 作为**目标格**；变量未设置、不是 Position（None 或未知 kind）、或探针缺失时叶子为假（不调用探针）。（**§1.62 起：若该叶写了有效 `on_error`，目标变量未解析/探针缺失/探针 found=false 这些读取失败改为立即分支到目标教程并返回 `ReadError`；无 `on_error` 时仍是为假且不调用探针。**）`track` 必写字符串，只接受 `"add"`（新增指定物品）与 `"count"`（指定物品达到指定数量）；其它值拒绝 `unknown track '<值>'; the tracks are add and count`。`item` 必写非空字符串：物品内容名（解析期不查注册表；挂教程程序时用当前注册表解析成 `ContentKind::Item` 的 ContentId，`build_tutorial_program(rule, &registry)`；无注册表/未注册名 → `item_id = 0`，该叶永不匹配/数量 0；内容里没有这个物品不报错）。`count` 仅 `track:"count"` 必写，必须是正整数（Ecfg Int，1..u32 最大值；0/负数 `count must be a positive integer, and got <值>`；浮点/字符串/布尔 `count must be a positive integer`；超出 u32 `count <值> is larger than 32 bits`）；`track:"add"` 写 `count` 拒绝 `count is only allowed with track count`。缺字段分别是 `a container detector needs target` / `a container detector needs track` / `a container detector needs item` / `a container count detector needs count`。`mode` 可选 persistent/temporary，缺省同其它叶 = **persistent**。container 叶与 key/build 叶共用每条教程 **8** 叶子、**16** 节点、深度 **8** 的预算（**§1.63 起 `research` 叶也共用；§1.64 起 `dialog` 叶也共用**）（占 1 个叶/节点，不用 `elapsed`）；`target` 只是引用已有变量、不新增变量（每块 8 个不同变量名的上限不变）；`key`/`build`/`and`/`or`/`xor`/`not` 的允许字段不变。未知 op 消息列出 `key, build, container, and, or, xor and not`（**§1.63 起为 `key, build, container, research, and, or, xor and not`；§1.64 起为 `key, build, container, research, dialog, and, or, xor and not`**）。需求文案：`track:"add"` → `tutorial.requirement.container.add`（en `ADD {} TO THE CONTAINER`、zh-Hans `把{}放进容器`、zh-Hant `把{}放進容器`），参数 = 物品显示名；`track:"count"` → `tutorial.requirement.container.count`（en `HAVE {} {} IN THE CONTAINER`、zh-Hans `容器中有 {} 个{}`、zh-Hant `容器中有 {} 個{}`），参数 = count（`std::format("{}", count)`）后物品显示名。物品显示名与 build 的内容显示名同一回退：先 `content.name.item.<item>`，没有该字符串再 `content.name.<item>`，都没有用 `item` 原文（如 `stone` → `STONE`/`石头`/`石頭`，未知 `bench` → `bench`）；叶子不加括号，复合/嵌套规则照旧，需求不插值 `{变量}`、也不显示 `target` 或 `item` 名以外的字段。
    ② **两种跟踪语义**：`track:"count"` 每 tick 检查目标容器**当前**该物品数量 `>= count` 的状态（不是事件）：persistent 首次达到就锁存（之后即使取走仍算完成、也不再调用探针，judge 延时内保持真；**§1.62 起仅无 `on_error` 时不再调用探针——写有效 `on_error` 时每 tick 仍探针以发现容器消失/读取失败并分支**）；temporary 只在数量保持 `>= count` 时为真（降下即假；judge 到期时低于阈值会失败）。`track:"add"` 是相对上次观察的**增量**：每个 container 叶在 `TutorialData.container[kMaxTutorialLeaves]` 有一份观察记忆 `TutorialContainerSeen{x, y, count, valid}`（按叶子序号存）；目标变量首次有效且探针找到容器（found）时**取基线**——记录该容器当前数量、`valid=1`，这一帧为假（教程开始前或取基线时已有的库存不算“新增”）；之后同一格同一容器每 tick：`computed = (当前数量 > 上次观察)`，随后观察值总是更新成当前数量（增加/减少都更新：持平为假；减少不触发，但之后从更低的数量再增加仍能检测）；persistent 首次检测到增加即锁存并返回真，之后不再调用探针、不再更新记忆；temporary 只在检测到增加的那一帧为真（下一帧持平即假）。下列情况让 `valid=0`（下次有效时重新取基线）：教程推进、失败 `retry`、`on_fail` 分支（这些路径 `reset_state` 清 latched/judging/judge_elapsed/elapsed 与 `container`，变量保留）；`restore`/重挂教程程序清 `container`；目标变量位置（x/y）改变；容器找不到（found=false）后重新出现（**§1.62 起带有效 `on_error` 的叶在 found=false 那一帧立即分支，不会再等到重现**）；变量未设置或非 Position。judge 失败但没有 `retry`/`on_fail`（Failed）时保留记忆（与 latched 保留一致）。**轮询限制**：add 比较的是相邻教程 tick 的库存差，同一帧内先加后减净变化 `<= 0` 不会触发（例如物品进入任务方块当场被任务结算消费掉）；层探针读到的是本帧处理完输入/世界 tick 之后的容器状态。容器观察记忆是临时状态，**不写入存档**（TUTS 仍版本 2）：读档后 add 叶取新基线（读档后先有库存变化也先当基线），count 叶按当前库存立即判断。
    ③ **变量新用途**：Position 变量现在有两个消费者——教程描述 `{变量}` 插值（§1.60 ⑥）与 container 检测器的 `target` 选块（`target:"crate_at"` 用该变量保存的坐标找到方块）。`target` 必须由本块的 `dump_position` 声明并赋值，因此典型教程链是：先用 `op:"build"` + `dump_position` 记下刚建好的容器方块位置，后续 `op:"container"` 用 `target` 选它（或同块里更早的教程已 dump 该变量；也允许 container 教程在前、声明在后面的教程里，解析期允许前向引用——运行时变量未设置时该叶为假）。变量类型仍只有 Position（`None=0`/`Position=1`），没有算术/条件/取变量的检测器，也没有其它消费者。
    ④ **层探针与接线**：`MineLayer::tick_tutorials` 每次调用构造一个局部 `types::TutorialContainerProbe containers{this, &tutorial_container_count}` 并填入 `frame_input.containers`（只在本次调用期间有效；无论有没有教程地块都可用；app 构造的键盘 `TutorialInput` 默认 `containers=nullptr`，app 不改）。回调（`context = MineLayer*`）：先把 `out_count` 置 0；`context` 空或 `(x, y)` 在层外 → false；从**最高瓦片层** `layer_count()-1` 往下 `plot_at(tile_layer, cell)`，跳过没有 container 组件的地块（不带 container 的地块不遮挡下面的容器，继续往下找），找到第一个 `has_container()` 的地块：`container().count_of(ContentKind::Item, item)` 写入 `out_count`（超出 u32 夹到最大值）并返回 true（即使 `item` 是未知/0 的 id 也返回 true、数量 0）；都没有 → false。物品 id 在**挂教程程序**时解析：`attach_tutorial(plot, where, layer_index, cells, registry, report)` 内部调 `build_tutorial_program(*where.tutorial, &registry)`；`place()` 与 `place_sys_building()` 都把自己已有的 registry 传进去；读档重建走 `place`/`place_sys_building`，所以新档与读档用当前注册表解析一致（`game_save.cpp` 不需要改）。本轮**不改事件表/触发计数**（不新增触发器；`events().trigger_count("build.completed")` 仍只多层的内部监听那 1 个，`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 不变），也**不改 TUTS 格式**（仍版本 2；`container` 记忆不进存档）。
    ⑤ **演示内容**：新内容包 `games/mine/tests/data/container_tutorial_demo/`（不进本体内容）：`pack.ecfg`（id `container_tutorial_demo` name `Container tutorial demo` version `0.1`）；`content.ecfg` 新增一个可建造的容器 `warehouse:: crate`（`image:"art/crate.png"`（从本体石头仓库图复制）、`capacity:10`、`building:: materials:["stone",2] time:1 category:"storage"`，不写 `default_unlock` → 新存档默认解锁）；`layers.ecfg` 给 story 加两层，排在游戏本体 `layer:: entrance::` 之后成为层 1、2（index 1、2，HUD LAYER 2/3、3/3），均 16×9×3、地板泥地（层 0），布局相同：层 2 (5,4) 石头仓库（`warehouse::stone`，`container:: items:["stone",10]`）、层 1 (9,4) 石头矿（`ore::stone`）、层 2 (9,4) 石头钻头（`drill::stone`，直接放在矿上：层放置时配置，每秒在钻头周围 1 格产一块石头掉落物）、层 2 (7,1) 2×1 任务方块（`structure::task_block`，占 (7,1)-(8,1)，`subobject:: tutorial::` ui 0.02/0.10）。层 1 `container_add_showcase`：`build_crate`（id `build_crate`，`op:"build" kind:"warehouse" content:"crate" dump_position:"crate_at"`，字面描述 `Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`）→ `add_stone`（id `add_stone`，`op:"container" target:"crate_at" track:"add" item:"stone"`，字面描述 `Drop a stone on the crate at {crate_at}.`）；层 2 `container_count_showcase`：`build_crate` 同 → `hold_five`（id `hold_five`，`op:"container" target:"crate_at" track:"count" item:"stone" count:5`，字面描述 `Put 5 stone into the crate at {crate_at}.`）。两条描述字面英文，`{crate_at}` 由面板插值为建造位置 `(7, 4)`；需求文案由 `tutorial.requirement.container.*` + 物品显示名 `content.name.stone` 生成：层 1 `ADD STONE TO THE CONTAINER`、层 2 `HAVE 5 STONE IN THE CONTAINER`。不改本体 `content/` 与 `layers.ecfg`/本体教程链。
    ⑥ **测试与冒烟**：`test_tutorial` **72 用例 / 1725 断言**（§1.60 的 56/1304 + 本轮新增 16 个：解析默认值/前向 target/同 target 多叶/嵌套、字段与 target/track/item/count 拒绝表、带 registry 编译 target 槽与 item_id（未注册/无 registry → 0）、需求文案三语言与未知物品回退、探针按 target 指格（未设置/非 Position/无探针/无回调/未找到/错 item id/低于/达到/未注册 item id 0）、count 的 < == > 与 persistent 锁存/temporary 到期失败/retry/保持成功/切目标立即检查、add 的基线/持平/上升/下降后上升/persistent 锁存/临时每升/跨延迟、基线重置（新教程/变量未设置后设置/容器消失重现/换格）、前向引用运行时、and/or/xor/not 与 and 中锁存、retry/on_fail 清 latched 与记忆、restore 清记忆与 count 立即检查；层侧：build 事件 dump 后 count（空箱/4/别处容器/5 完成/完成后不再看）、add 先取基线再上升、无容器/越界/空地/未设置变量/下层容器被上层无容器地块遮挡仍找到、TUTS v2 原始 payload 与读档保留 crate 库存/变量且 container 记忆不入档（add 读档后先加石再首 tick 取新基线））。`test_text` 9/521（新增 2 条 × 3 语言）；`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 不变；`test_game_save` 22/388；全量 **49/49**（debug 与 release）。真输入无头冒烟（debug 二进制，`--content games/mine/tests/data/container_tutorial_demo --world story --world-view 1 --lang en`）：内容加载 `world: the story describes 3 layer(s)`、content `10 registered, 6 plot definition(s), 1 item definition(s), 3 story layer(s), 0 error(s)`、`world: the drill 'stone' at 9,4 mines ore 'stone' (hardness 1.00 / power 1.00 = 1.00s per drop of 'stone')`。层 1（`--mine-layer 1`，HUD LAYER 2/3）：双击 (470,365) 仓库（`world: selected warehouse #1 at 5,4`、`world: it holds 10 of 100 (1 slot(s))`）→ `key press B` → 点 STORAGE 分类 (963,270) → 点 crate 条目 (1102,246) → 点空位 (7,4) 中心 (606,365)（`world: building crate at 7,4 (1s)`）→ 等 1s 以上（`world: built crate at 7,4`、`world: tutorial 'build_crate' completed`）→ `key press B` 关侧栏：面板 `TUTORIAL 2/2`、`ADD STONE TO THE CONTAINER`、`Drop a stone on the crate at (7, 4).`；把钻头掉的石头（截图定位的灰色斑块，约 (676,344)）从 `mouse down left` 经分步 `mouse move` 到 crate 中心 (606,365) `mouse up left` → `world: STORED item #1 STONE`、`world: tutorial 'add_stone' completed`、`world: all tutorials completed`。层 2（`--mine-layer 2`，HUD LAYER 3/3）：同流程建 crate；面板 `TUTORIAL 2/2`、`HAVE 5 STONE IN THE CONTAINER`、`Put 5 stone into the crate at (7, 4).`；重复拖拽 5 次掉落物/堆到 crate（5 行 `world: STORED item #1 STONE`）→ `world: tutorial 'hold_five' completed`、`world: all tutorials completed`；退出码 0。截图 1280×720（/tmp/container_smoke_add_step2.png、/tmp/container_smoke_layer2_step2.png；lead 用真实输入复跑生成正式截图）。
    ⑦ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_container_add_en.png`（`container_tutorial_demo` 层 1 第 2 条教程：`TUTORIAL 2/2`、`ADD STONE TO THE CONTAINER` 与描述 `Drop a stone on the crate at (7, 4).`）、`tutorial_container_count_en.png`（层 2 第 2 条：`TUTORIAL 2/2`、`HAVE 5 STONE IN THE CONTAINER` 与描述 `Put 5 stone into the crate at (7, 4).`）：
    ![Tutorial panel before the stone is dropped: TUTORIAL 2/2, ADD STONE TO THE CONTAINER, Drop a stone on the crate at (7, 4).](images/tutorial_container_add_en.png)
    ![Tutorial panel before five stone are in: TUTORIAL 2/2, HAVE 5 STONE IN THE CONTAINER, Put 5 stone into the crate at (7, 4).](images/tutorial_container_count_en.png)
62. **教程 container 检测器的读取错误分支（`on_error`：找不到 container 对象、方块消失等读取失败时立即分支）**（原话）：
    "非常好，为这个检测器添加一个读取错误分支，例如找不到container对象或者方块消失等情况"
    于是：
    ① **`on_error` 字段、校验与编译**：`op:"container"` 现在接受七个字段：`op`/`mode`/`target`/`track`/`item`/`count` 与新的可选 `on_error`（只 container 接受；`key`/`build`/`and`/`or`/`xor`/`not` 写 `on_error` 拒绝 `field 'on_error' is not allowed in a '<op>' detector`）。`on_error` 必须是字符串（非字符串 `on_error must be a string`）、非空（`on_error must not be empty`），且必须命名本块**另一条教程**的 `id`：指向所属教程自身 → `on_error '<id>' must name another tutorial`；全块所有教程 id 里都找不到 → `on_error '<id>' does not name a tutorial`（错误消息都带 `tutorial: ` 前缀）。校验在全部教程解析完之后、与 `target`/变量校验同阶段进行，所以 `on_error` 可前向引用后面教程的 id（也可后向）。同一表达式里的多个 container 叶可各自写不同的 `on_error`；它与教程级 `retry`/`on_fail` 正交；不占节点/叶/`elapsed`/变量预算，也不新增变量。编译（`build_tutorial_program(rule, registry)`）把每个 container 叶的 `on_error` 解析成目标教程下标写入 `TutorialLeaf.on_error`（没有写 → `kNoTutorial`；手工构造的规则若目标是自身或找不到 → 同样 `kNoTutorial`，按“无错误分支”处理）；`TutorialDetector.on_error` 保留原始字符串。**需求文案不变**：`on_error` 不出现在 `tutorial_requirement_text` 里，两种 container 模板（`ADD {} TO THE CONTAINER` / `HAVE {} {} IN THE CONTAINER` 等）与物品显示名回退照旧；本轮不加任何 UI 字符串/locale key（`ui.ecfg`、`docs/TEXT.md` 无新文案）。`TutorialTick` 在 `Failed = 4` 后加 `ReadError = 5`（`Tutorial::tick` 的返回值上界同步到 `ReadError`）。
    ② **何时算读取错误**（仅当该 container 叶有**有效已解析的 `on_error` 目标**——`TutorialLeaf.on_error < 教程总数` 时启用错误分支）：该叶被求值且发生以下任一“读不到目标”的情况：
        a) **target 变量无法解析**：槽位越界/未声明，或 `TutorialData.variables[槽].kind == kTutorialValueNone`（未设置），或 kind 不是 `kTutorialValuePosition`（非 Position 值）；
        b) **本帧探针缺失**：`TutorialInput.containers == nullptr` 或探针的 `count` 回调为空；
        c) **探针返回 false**（found=false）：目标格从最高瓦片层往下找不到带 container 的地块——目标格只有无 container 的地块、空地、越界，或原先找到过的容器地块现在不再有 container（容器/方块消失）。
        **不是**读取错误（探针 found=true 时）：物品 id 为 0（名称未注册/无注册表）、数量为 0、数量低于 `count`、add 没有新增或下降、已经锁存等——这些照常按 §1.61 的跟踪语义算出 true/false。**没有 `on_error`（或未解析成有效目标）的 container 叶**行为与 §1.61 完全一致：读取失败只是该叶为假（computed=false），track add 的观察记忆清零，persistent 已锁存仍不再调用探针，不返回 `ReadError`、不分支。
    ③ **立即分支动作**：节点求值循环里遇到带有效 `on_error` 的 container 叶且发生读取错误时，**立即**把当前教程切到目标：`data->current = leaf->on_error`，执行 `reset_state` 清空本教程运行状态（`latched = 0`、`judging = 0`、`judge_elapsed = 0`、`elapsed[] = 0`、`TutorialData.container[8]` 观察记忆全清零），**变量保留**（`variables[8]` 不动，目标教程可以使用之前 build 叶 dump 的位置），然后返回 `TutorialTick::ReadError`。本 tick **不再**求值剩余节点/剩余子节点、不再求根、不跑 judge 计时或到期判定、不返回成功/失败/重试/分支；目标教程从**下一 tick** 才开始求值（本 tick 不立即推进/不立即完成）；每帧仍最多一次推进或跳转（这次就是那一次跳转）。状态清理与 `on_fail` 分支等价，区别是返回 `ReadError` 与独立日志。
    ④ **优先级与求值顺序**：读取错误优先于根为真/根为假、`and`/`or`/`xor`/`not` 其余子节点、judge 到期与成功/失败。例：`or(container(on_error X), key press B)` 容器读不到且 B 按着 → 返回 `ReadError` 并分支到 X（不是成功）；`not(container(on_error X))` 容器读不到 → 返回 `ReadError`（不是 true）；`and(container(on_error X), key press B)` + `judge` 延时中容器消失（即使 judge 本帧到期、即使根原为假）→ `ReadError` 分支并清 judging/latched。多个带 `on_error` 的 container 叶按编译后**后序节点、叶从左到右**的求值顺序：**第一个**读取错误的叶立即触发它的分支并返回（后续叶不再求值）；例 `and(containerA(on_error X), containerB(on_error Y))` 两者都读不到 → 分支到 X；只 B 读不到 → 分支到 Y；只 A 读不到 → 分支到 X。注意同一表达式里若带 `on_error` 的 container 叶排在 build 叶之前且该变量尚未 dump，求值到 container 时会先触发读取错误（见 ⑩）。
    ⑤ **persistent 锁存 + `on_error` 与无 `on_error` 的对照**：若 container 叶已锁存（persistent 且 latched 位为 1）且**有有效 `on_error` 目标**：此后每 tick 仍解析 target 并调用探针（为了发现容器消失/读取失败）；探针 found=true → 维持 computed=true（不再比较库存、不重新计算 `count`、不更新 track add 的观察记忆），错误状态不变、继续按原状态走根/judge；target 未解析、探针缺失或 found=false → 立即 `ReadError` 分支并清锁存与 judging/observation。**没有 `on_error`** 的已锁存叶保持 §1.61 的优化：不再调用探针、不返回 `ReadError`。无 `on_error` 的未锁存叶读取失败仍只是 false 并清 track add 观察记忆。
    ⑥ **层日志与事件计数**：`MineLayer::tick_tutorials`（`src/world.cpp`）的 `TutorialTick` switch 新增 `case types::TutorialTick::ReadError:`：`++events;` 并写日志 `world: tutorial '<from>' read error; branching to '<to>'`（`before_id` 是跳转前教程 id，`tutorial.id()` 已是目标教程 id；原文格式 `world: tutorial '{}' read error; branching to '{}'`）。层返回的事件数把 ReadError 计为一次非 None 事件；不新增事件监听、不改 `EventTable`/触发计数（每层仍只有那一个内部 `build.completed` 监听；`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 不变）；app 不改（app 构造的键盘 `TutorialInput.containers` 仍为空，app 不产生 `ReadError`）。
    ⑦ **状态与存档**：读取错误分支只是当前教程指针的普通变化（`current` → 目标教程下标，目标下一 tick 正常求值）。`TUTS` 仍**版本 2**，无新版本/新字段/新状态：当前教程按教程 id 照旧保存/恢复；`TutorialData.container[8]` 观察记忆一直不入档；`restore`/`reset_state` 清空 container 记忆，retry/on_fail/ReadError 分支都走同一 `reset_state`（变量保留）。不改 app、不改游戏本体内容/教程链，也不改 `container_tutorial_demo`。
    ⑧ **演示包与真输入冒烟**：新增独立演示包 `games/mine/tests/data/container_error_tutorial_demo/`（不进本体内容；`container_tutorial_demo` 保持两层不变）：`pack.ecfg`（`id:"container_error_tutorial_demo"`、`name:"Container error tutorial demo"`、`version:"0.1"`）；`content.ecfg` 与前者相同的可建造仓库 `warehouse:: crate`（`image:"art/crate.png"`（从本体石头仓库图复制，878 字节）、`capacity:10`、`building:: materials:["stone",2] time:1 category:"storage"`，不写 `default_unlock` → 新存档默认解锁）；`layers.ecfg` 给 story 追加**一层** `container_error_showcase`（排在 `entrance::` 之后 → index 1，故事共 2 层，HUD LAYER 2/2），16×9、三层瓦片层、地板泥地（层 0）：层 2 (5,4) `warehouse::stone` 装 10 石（`container:: items:["stone",10]`）、层 1 (9,4) `ore::stone`、层 2 (9,4) `drill::stone`（直接放在矿上，每秒产一块石头掉落物）、层 2 (7,1) 2×1 `structure::task_block`（`tutorial::` ui 0.02/0.10），教程链三条：
        1) `await_crate`（`id:"await_crate"`，字面描述 `Bring 5 stone into the crate at {crate_at}.`）：`op:"container" target:"crate_at" track:"count" item:"stone" count:5 on_error:"build_crate"`——`crate_at` 由后面 `build_crate` 的 `dump_position` 前向声明；起层第一帧变量未设置 → 读取错误 → 立即分支到 `build_crate`；
        2) `build_crate`（`id:"build_crate"`，字面描述 `Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`）：`op:"build" kind:"warehouse" content:"crate" dump_position:"crate_at"`；
        3) `hold_five`（`id:"hold_five"`，字面描述 `Put 5 stone into the crate at {crate_at}.`）：`op:"container" target:"crate_at" track:"count" item:"stone" count:5`。
        **真输入无头冒烟**（本机实跑，debug 二进制 `--content games/mine/tests/data/container_error_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en --input-server`，headless 1280×720）：内容加载 `content: 2 base pack(s) with 9 and 8 image(s), 1 pack(s) ... -> 9 registered, 6 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`；起层第一帧（无任何按键前）日志已出现 `world: tutorial 'await_crate' read error; branching to 'build_crate'`，面板直接是 `TUTORIAL 2/3`、`BUILD crate`、`Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`（不是 `TUTORIAL 1/3` 的 `Bring 5 stone into the crate at ...`）。沿用前两轮坐标：双击 (470,365) 选仓库 → `key press B` → 点 STORAGE 分类 (963,270) → 点 crate 条目 (1102,246) → 点空位 (7,4) 中心 (606,365) → 日志 `world: building crate at 7,4 (1s)` → `world: built crate at 7,4` → `world: tutorial 'build_crate' completed` → `key press B` 关侧栏，面板 `TUTORIAL 3/3`、`HAVE 5 STONE IN THE CONTAINER`、`Put 5 stone into the crate at (7, 4).`；把预置钻头 (9,4) 产出、散落在钻头周围的 5 个石头掉落物（灰色石头图标 RGB `(116,116,116)`，每块约 194–199 像素连通块；截图定位坐标如 (741,426)、(687,399)、(704,300)、(674,344)、(808,350) 等）逐个从掉落物中心 `mouse down left` → 分步 `mouse move` 拖到 crate 中心 (606,365) → `mouse up left`：日志 5 行 `world: STORED item #1 STONE` → `world: tutorial 'hold_five' completed` → `world: all tutorials completed`。
    ⑨ **测试**：`test_tutorial` **86 用例 / 2142 断言**（§1.61 的 72/1725 + 本轮新增 14 个：核心 10 个 + 层 4 个）。核心 10 个：`a_container_on_error_parses_compiles_and_keeps_the_requirement`（:6680，add/count、persistent/temporary、前向/后向目标、多叶各自目标、嵌套；编译出目标下标 2/0/2 与 `kTutorialLeaf.on_error=kNoTutorial`；需求文案不变：`HAVE 5 STONE IN THE CONTAINER` / `ADD STONE TO THE CONTAINER` / `ADD STONE TO THE CONTAINER AND PRESS C`；手工规则无效/自指 → `kNoTutorial`）、`the_tutorial_rule_refuses_bad_container_on_error_fields`（:6786，非字符串、空串、自指 `must name another tutorial`、未知 id `does not name a tutorial`、空 id；key/build/and/or/xor/not 上 `field 'on_error' is not allowed in a '<op>' detector`）、`a_container_read_error_branches_immediately_and_clears_the_tutorial_state`（:6853，变量未设置/非 Position(kind 7)/探针缺失(containers 空或回调空) → `ReadError`，变量未设置时不调探针；current 直跳目标教程、latched/judging/judge_elapsed/elapsed 清零、变量保留（kind 7 与 (5,4) 保留）；目标下一 tick 才求值）、`a_container_read_error_fires_for_both_tracks_when_the_container_is_gone`（:6932，count/add 首看 found=false、add 取基线后容器消失、add 取基线后变量移到无容器格、count 读取成功后变量移到空地 → 全部 `ReadError` 分支）、`a_container_reading_a_cell_does_not_error_while_the_stock_is_read`（:7020，count 低于/达到阈值正常推进；未注册物品 item_id=0 的 count/add 读取不是错误；add 基线/下降/上升照旧；temporary count+judge 到期低于阈值 → `Failed` 非 `ReadError` 且不分支）、`a_container_without_on_error_keeps_the_plain_false_read_failure`（:7123，无 on_error：found=false/变量未设置/探针缺失只是 false 不分支；add found=false 清记忆、重现重新取基线；已锁存无 on_error 叶不再探针（调用次数不增）并按 judge 到期成功）、`a_latched_container_with_on_error_still_probes_for_a_vanished_container`（:7190，已锁存+on_error 仍每 tick 探针——调用次数 1→2→3；库存降到 0 仍靠锁存撑过 judge 成功；judge 计时中容器消失 → `ReadError` 分支并清 latched/judging/judge_elapsed/elapsed/container[] 且变量保留；add 锁存+on_error：库存 5→6 锁存、7 的 tick 仍探针但不比较不更新记忆（`container[0]` 仍 `{x=5,y=4,count=6,valid=1}`），容器消失 → 分支并清记忆）、`a_container_read_error_takes_priority_over_the_root_and_the_judge`（:7297，`or(container on_error rescue, key B press)` 容器读不到且 B 按下 → `ReadError` 分支而非成功；`not(container on_error rescue)` 读不到 → `ReadError` 而非 true；`and(container, key B)+judge:0.5` 锁存计时中容器消失且本帧到 0.6s 到期 → `ReadError` 抢先、清 judging/latched、不判成功）、`the_first_container_read_error_in_leaf_order_branches`（:7483，`and(stone_count on_error fallback_a, bench_add on_error fallback_b)`：都读不到 → fallback_a 且第二叶未求值（探针调用 1 次）；只第二叶读不到 → fallback_b（2 次）；只第一叶读不到 → fallback_a 且第二叶未求值；都可读 → 正常求值（root false `None`，bench 上升后 `Advanced` 推进到 fallback_a 而非 `ReadError`）；分支后目标下一 tick 才求值）、`a_read_error_branch_keeps_the_variables_the_target_tutorial_uses`（:7612，`prepare` dump `crate_at` → `watch` count 5 on_error `after` → `after` count 4；watch 读取失败分支到 after 后变量 `crate_at` 仍 Position(5,4)，after 下一 tick 用该变量按库存 3 不完成、4 完成）。层 4 个：`a_layer_read_error_branches_to_its_on_error_tutorial`（:7797，起层第一帧变量未设置 → ReadError 分支：返回 1、current=1、id `build_crate`、变量仍 None、latched/judging/elapsed 清零；下一帧返回 0；建 crate (6,5) 1s 后推进 `hold_five`、变量 (6,5)、插值 `crate at (6, 5)`；加 5 石完成）、`a_layer_read_error_fires_when_the_target_cell_has_no_container`（:7850，建无容器 wall (6,5) 后变量 `wall_at` 写入；watch 读取失败 → 返回 1、current=2、id `recover`、状态清零、变量保留 (6,5)；下一帧 0；按 C 完成）、`a_layer_read_error_fires_when_the_target_container_is_gone`（:7894，crate (6,5) 建好、箱中 2 石；把目标变量改到空地 (4,4)（用 `set_variable` 模拟容器消失，不改生产 API）→ tick 返回 1（ReadError）、current=2 `recover`、状态清零、变量保留新值 (4,4)、crate 仍 2 石；按 C 完成）、`a_latched_layer_container_with_on_error_keeps_checking_and_branches`（:7946，`and(container count 5 on_error recover, key press B) judge:0.5`：加 5 石+按 B → judging 起、latched 非 0；锁存后下一帧仍探针并保持 judging；judge 计时中把目标变量改到空地 (4,4) → 返回 1、current `recover`、latched 0/judging false/judge_elapsed 0、变量保留；按 C 完成）。`test_text` 9/521 不变（无新字符串）；`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87、`test_game_save` 22/388、`test_content_runtime` 12/425 不变；全量 **49/49**（debug 与 release，本机实跑 debug 11.01s / release 3.88s）。
    ⑩ **限制与留白**：当前游戏没有拆除/移除方块的动作，“方块消失”在真实游戏流程里要等拆除机制——本轮用核心假探针 `found=false`、层测试与演示 `set_variable` 把目标变量改到无 container 的格来覆盖（不改生产 API；冒烟里真实覆盖的是起层变量未设置触发的 `await_crate` → `build_crate` 分支）。`on_error` 只能指向本块**另一条**教程，不能指向自身做重试；重试/失败分支仍由教程级 `retry`/`on_fail` 负责（二者正交，同一条 container 叶可同时受 `on_error` 与教程 `retry`/`on_fail` 影响，读取错误总是先分支）。读取错误是**立即**分支、优先于根求值与 judge 到期：同一表达式里若带 `on_error` 的 container 叶求值排在 build 叶（`dump_position`）之前且该变量尚未 dump，会先触发读取错误并分支（教程作者需把声明/赋值放前面，或接受“变量未就绪就报读取错误”这一语义）；无 `on_error` 时仍保持 §1.61 的 false，不会分支。读取错误只由“读不到”（target 未解析/探针缺失/found=false）触发；found=true 时物品 id=0、数量 0、低于 `count`、无新增都不是错误。没有 `on_error` 的已锁存叶仍不调探针（旧优化）；写了 `on_error` 的已锁存叶每 tick 仍探针（每帧多一次查找，为发现容器消失）。TUTS 仍版本 2、无新字段；不改 app、本体内容、`ui.ecfg`、`container_tutorial_demo`，不新增事件监听/触发计数。（§1.64 加第五种叶子 `dialog`（非任务、独立成条教程、蓝色 NEXT 点击）；读取错误分支/`on_error` 仍只 container 有，dialog 无 `on_error`、无读取错误、无需求；`TUTS` 仍版本 2、dialog 页不存档。）
    ⑪ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_container_error_en.png`（`container_error_tutorial_demo` 起层第一帧、读取错误已分支到 `build_crate`：`TUTORIAL 2/3`、`BUILD crate` 与描述 `Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`）：
    ![Tutorial panel after the read-error branch: TUTORIAL 2/3, BUILD crate, Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.](images/tutorial_container_error_en.png)
63. **教程 `research` 检测器（要求玩家研究指定内容）**（原话）：
    "很好，现在继续下一个检测器，要求玩家研究指定内容，非常感谢，也夸奖一下writer"
    于是：
    ① **research 检测器（语法、字段与拒绝）**：`op:"research"` 是第四种教程叶子（`TutorialOp::Research = 8`，排在 `Container = 7` 之后），只接受 `op`、`mode`、`content`、`kind` **四个字段**；其它字段（`key`/`trigger`/`time`/`dump_position`/`target`/`track`/`item`/`count`/`on_error`/`detectors` 等）写了拒绝 `field '<字段>' is not allowed in a 'research' detector`。`content` **必写**、非空字符串：**要研究的内容名**（研究节点就是带 `research::` 的 content，节点名即内容名；解析期不查注册表，未知内容运行时不满足、不报错）；缺 `a research detector needs content`、非串 `content must be a string`、空 `content must not be empty`。`kind` 可选字符串、非空：必须是注册表已知的 kind 名（与 build 相同的 `content_kind_from_name` 校验：非串 `kind must be a string`、空 `kind must not be empty`、未知 `unknown kind '<值>'`——`"Drill"` 这种大小写拒绝），存规范小写名（`content_kind_name`）；写了 kind 只匹配该 kind 的研究节点，不写则同名任意 kind 的研究节点都算（研究树节点名全局唯一，因此通常唯一）。`mode` 可选 persistent/temporary，缺省同其它叶 = **persistent**。research 叶占 1 个叶/节点，与 key/build/container 叶共用每条教程 **8** 叶子、**16** 节点、深度 **8** 的预算（`a detector expression may have at most 8 leaves`）；不新增变量、不写变量（不接收 `dump_position`），也不接收 `on_error`（读取错误分支仍是 container 专属）。未知 op 消息的可用列表更新为 `unknown op '<值>'; the ops are key, build, container, research, and, or, xor and not`。编译后 `TutorialLeaf.op = Research`，沿用 `content`/`kind` 字符串（`kind` 为空串表示没写）；`TutorialNode.op = Research`，叶序号/后序编译顺序/子节点不变，`TutorialProgram.variables` 不含 research 叶；`kind` 也用于需求显示名（见 ④）。
    ② **探针与接线**：`include/mine/types/tutorial_input.h` 新增 `struct TutorialResearchProbe { void* context = nullptr; bool (*researched)(void* context, std::string_view content, std::string_view kind) = nullptr; }`，`TutorialInput` 末尾加 `const TutorialResearchProbe* research = nullptr`（本 tick 的研究查询；null 或回调空 = 没研究；只在本次调用期间有效）。app 在 `MineApp::on_update` 的世界界面分支（`screen_ == Screen::World && world_.has_layer()`）里构造一个这次调用有效的局部探针并填进 `TutorialInput.research`：`types::TutorialInput tutorial_input = tutorial_input_from(input()); types::TutorialResearchProbe research_probe{this, &MineApp::tutorial_research_probe}; tutorial_input.research = &research_probe; world_.layer().tick_tutorials(tutorial_input, delta_seconds);`；静态回调 `MineApp::tutorial_research_probe(context, content, kind)`：context 空防御返回 false，否则 `research_researched(app->registry_, app->research_, content, kind)`。`research_researched(const ContentRegistry&, const ResearchState&, std::string_view content, std::string_view kind = {})` 放进 `include/mine/research.h` / `src/research.cpp`：content 空 → false；`kind` 非空：`content_kind_from_name(kind)` 未知（含 `Count`）→ false，`registry.find(parsed, content)` 为 `kNoContent` → false，否则 `state.researched(parsed, id)`；`kind` 空：遍历全部 `ContentKind`（0..`kContentKindCount`-1），任一 kind 的 `registry.find(kind, content)` 非空且 `state.researched(kind, id)` → true，否则 false。**它只读注册表与存档的 `ResearchState`（`RSCH`），不依赖 `ResearchTree` 是否构建/科技树是否打开过**——读档后没开过科技树也能查；非研究内容没有状态行（`set_researched` 拒绝），自然 false。教程只在世界界面 tick（研究界面/内容列表/存档界面暂停）：研究界面里研究完成后按 Esc 回世界，`on_update` 先 `handle_research_input` 把 `screen_` 置 World，随后同一帧的 `tick_tutorials` 就带着新状态的探针运行，research 叶当帧满足即可推进。`MineLayer::tick_tutorials` 不改（`src/world.cpp` 复制 input 时只覆盖 `builds`/`build_count`/`containers`，`input.research` 原样透传——层测试验证；层不自造研究探针）；app 的 `tutorial_input_from` 不填 research，不改 `game_save.cpp`/TUTS（研究状态本来就由 `RSCH` 保存）。
    ③ **tick 语义（状态检查、锁存、无探针）**：`tutorial_tick` 新增 `node.op == TutorialOp::Research` 分支（与 key/build/container 并列）：`latched_already = (persistent && latched 位已置)`；若已锁存 → `computed = true`，**不调用探针**（与 build/container 无 on_error 的锁存一致；研究状态在正常局内不会变回 false，`restore` 会先清 latched 再按 TUTS 恢复）；否则当 `input`/`input->research`/`researched` 回调都在时 `computed = researched(context, leaf->content, leaf->kind)`，否则 `computed = false`（无探针只是 false——**不是读取错误**、不返回 `TutorialTick::ReadError`、不分支、没有 on_error）。随后走统一锁存：persistent 且 computed=true 就置 latched 位（之后不再探针、维持真）；temporary 不锁存、每 tick 重新调用探针。`judge` 延时/到期成功失败、`retry`/`on_fail`、`and`/`or`/`xor`/`not` 嵌套与每帧最多推进一次都按既有规则：temporary research 在 judge 计时中变 false 会在到期时失败（配 `retry:true` 重试），`and(research persistent, key press)` 可先锁存 research 再等按键，`or(research, key)` 任一满足即可。**语义是状态检查不是事件**：教程开始前就已研究、读档后 `RSCH` 已研究都算满足（第一个世界 tick 即真）；想要求“新研究”需靠前置教程/其它条件（如先 build 再 research）。未知 content/kind 不匹配/无探针都是 false 且永不满足，不报错。研究状态由 `RSCH` 保存；`TUTS` 仍**版本 2**、无新字段/新状态（当前教程/锁存/计时照旧保存与按 id 恢复；读档/重载后 research 叶按当前 `RSCH` + 当前注册表在下次世界界面 tick 求值，除非 TUTS 已恢复该叶的锁存位）。
    ④ **需求文案**：新 locale key `tutorial.requirement.research`（`assets/text/ui.ecfg` 三语言各加 1 条：en `RESEARCH {}`、zh-Hans `研究{}`、zh-Hant `研究{}`），参数 = 该叶 `content` 的**内容显示名**，走与 build 相同的 `content_display_name(locale, leaf->kind, leaf->content)` 回退：有 kind 时先 `content.name.<kind>.<content>`，再 `content.name.<content>`，都没有就显示原文。例：`kind:"warehouse" content:"stone"` → en `RESEARCH STONE WAREHOUSE`、简 `研究石头仓库`、繁 `研究石頭倉庫`（本体有 `content.name.warehouse.stone`）；只写 `content:"stone"`（kind 空）→ en `RESEARCH STONE`、简 `研究石头`、繁 `研究石頭`（`content.name.stone`，没有 `content.name.item.stone` 也照样回退）；未知 `bench` → `RESEARCH bench` / `研究bench` / `研究bench`。叶子不加括号，复合/嵌套规则照旧：`RESEARCH STONE WAREHOUSE AND PRESS W`、`RESEARCH STONE OR PRESS B`、`NOT RESEARCH STONE`、`ONLY ONE OF: RESEARCH STONE / PRESS B`；任何语言都不出现 `XOR`/`xor`/`异或`/`異或`；需求不显示 `mode`/探针/额外信息、不插值（无 `{}`/变量名），research 不在需求文案之外新增任何界面文案。
    ⑤ **演示包与真输入冒烟**：新增内容包 `games/mine/tests/data/research_tutorial_demo/`（**不新增内容定义**，只用本体的石头仓库/石头/任务方块；不进本体内容）：`pack.ecfg`（`id:"research_tutorial_demo"`、`name:"Research tutorial demo"`、`version:"0.1"`）；`layers.ecfg` 给 story 追加一层 `research_showcase`（排在本体 `layer:: entrance::` 之后 → index 1，故事共 2 层、HUD LAYER 2/2），16×9、三层瓦片层、地板泥地（层 0）：层 2 (5,4) 本体 `warehouse::stone` + `container:: items:["stone",50]`（本体容量 100；选中它付研究费，研究石头仓库要 20 石，付完仓库 30/100）、层 2 (7,1) 2×1 `structure::task_block`（占 (7,1)-(8,1)，`tutorial::` ui 0.02/0.10），教程链两条：`study_storage`（`id:"study_storage"`，字面描述 `Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.`，`op:"research" content:"stone" kind:"warehouse"`）→ `press_c`（`id:"press_c"`，字面描述 `Press C to centre the view.`，`op:"key" key:"C" trigger:"press"`）。本体石头仓库是研究树 `INTRO` 分类的根节点（`research::`），进入科技树默认已选中，`Enter` 即研究（扣 20 石、解锁、写 `RSCH` 并随存档保存，日志 `sandbox: RESEARCHED STONE WAREHOUSE`）。
        **真输入无头冒烟**（本机实跑，debug 二进制 `--headless --frames 200000 --size 1280x720 --input-server 39611 --content games/mine/tests/data/research_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en --save /tmp/research_smoke_save.t2dsave`，日志 `/tmp/research_smoke.log`，exit 0）：内容加载 `content: 2 base pack(s) with 8 and 7 image(s), 1 pack(s) ... -> 8 registered, 5 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`（:17）；`world: the story describes 2 layer(s)`；`world: layer 1 is 16x9 with 3 tile layer(s): 146 plot(s), 0 ticking, 66 mirrored, 147 cell(s)`；起层面板 `TUTORIAL 1/2`、`RESEARCH STONE WAREHOUSE`、上述描述（初始截图 `/tmp/research_smoke_initial.png`）。双击仓库 (470,365) → 日志 :101 `world: selected warehouse #1 at 5,4`、:102 `world: it holds 50 of 100 (1 slot(s))`；`key press B` 开建造侧栏 → 点顶行 `TECH` 按钮（**实际坐标 (1018,178)**：侧栏顶行关闭/`>`/`TECH` 三个按钮同一行，TECH 矩形约 x 972-1064、y 159-198）→ 科技树界面（`TECHNOLOGY`、`INTRO`分类、根节点石头仓库默认已选中，STONE WAREHOUSE / COST: STONE x20 / ROOT NODE；`/tmp/research_smoke_screen.png`）→ `key press Enter` 研究（:114 `sandbox: RESEARCHED STONE WAREHOUSE`；存档写入 `--save` 指定的 /tmp 文件；`/tmp/research_smoke_researched.png` 显示按钮 `RESEARCHED`、底部状态 `RESEARCHED STONE WAREHOUSE`、仓库 30/100）→ `key press Escape` 回世界：**同一帧** :117 `world: tutorial 'study_storage' completed`；按 B 关侧栏截图 `/tmp/research_smoke_after.png`（`TUTORIAL 2/2`、`PRESS C`、`Press C to centre the view.`、仓库 30/100 STONE x30、底部 `RESEARCHED STONE WAREHOUSE`）→ `key press C`：:122 `world: tutorial 'press_c' completed`、:123 `world: all tutorials completed`（`/tmp/research_smoke_done.png`，面板消失）。研究界面期间教程暂停，Esc 回世界当帧即可见。
    ⑥ **测试**：`test_tutorial` 86/2142（§1.62）→ **97 用例 / 2429 断言**（本轮 +11：核心 8 + 层 3）。核心 8 个：`a_research_detector_parses_with_defaults_kind_and_mode`（:8045）、`the_tutorial_rule_refuses_bad_research_detectors_and_its_field_list`（:8118）、`research_detectors_compile_to_leaves_and_mix_with_other_leaves`（:8203）、`the_requirement_of_a_research_detector_names_the_researched_content_in_every_language`（:8306）、`a_research_probe_value_drives_the_research_leaf`（:8416）、`a_temporary_research_leaf_rechecks_every_tick`（:8535）、`a_persistent_research_leaf_latches_and_stops_asking`（:8660）、`a_research_detector_combines_with_keys_and_nested_operators`（:8767）；层 3 个：`a_layer_research_leaf_reads_the_callers_probe`（:8944）、`the_layer_passes_research_through_and_a_kindless_leaf_asks_for_any_kind`（:8986）、`a_latched_layer_research_leaf_stops_asking_and_a_temporary_one_does_not`（:9020）。覆盖：解析默认值/kind 规范小写/mode 缺省 persistent/嵌套；拒绝表（缺/非串/空 content；非串/空/未知/大写 kind；额外字段 key/trigger/time/dump_position/target/track/item/count/on_error/detectors；8 research 合法、4 research+4 key 合法、9 research 与 4 research+5 key 均 `at most 8 leaves`；未知 op 消息含 `key, build, container, research, and, or, xor and not`）；编译叶（op/content/kind、无变量、research+build+container+key 四叶共用编号/预算）；需求三语言（kind warehouse→STONE WAREHOUSE、无 kind→STONE、未知→bench 原文、and/or/not/xor、无 `{}`/无 XOR 字样）；fake 探针 tick（无 input/空表/回调空 → false；探针 false 不推进；content/kind 原样透传；warehouse 叶只被 warehouse 命中；无 kind 叶收到空 kind；未知 content 原样传入；无探针非读取错误、`not(research)` 变真）；temporary（judge 失败/`retry:true` 重试/保持为真成功/不锁存、每 tick 调用探针）；persistent 锁存后不再探针（judge、and(research,key)、调用次数不增）；与 key 的 and/or/xor/not/嵌套组合。`test_research` 13/141 → **15 用例 / 172 断言**（+2：`research_researched_answers_a_named_kind_from_the_state`（:424）、`research_researched_without_kind_accepts_any_kind_with_that_name`（:456）：kind 指定命中/不匹配/未知/大写/空 content/非研究内容无行/同名不同 kind、kind 省略任意 kind、空注册表与状态 false，全程不建 `ResearchTree`）。`test_text` 9/521 → **9 用例 / 523 断言**（新 key ×3 语言）。`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87、`test_game_save` 22/388、`test_content_runtime` 12/425 均不变；全量 **49/49**（debug 与 release 实跑；debug 9.39s/10.52s、release 3.58s/3.88s 两轮任务各自实跑）。
    ⑦ **限制与留白**：research 检测器是**状态检查**不是事件——教程开始前已研究、读档后已研究都算满足（“新研究”需靠前置教程/条件表达；无法检测“刚好在这帧研究完成”）。未知 content 不报错但运行时不满足；`kind` 省略=同名任意 kind 的研究节点（研究树节点名全局唯一，所以通常唯一；app helper 在无 kind 时遍历全部 `ContentKind`），`kind` 写错/大小写不符 → 解析拒绝；`research_researched` 只查 `RSCH` 与注册表，不检查 `ResearchTree`/`min_layer`/前置节点（正常游戏里只能按科技树规则研究，测试/旧档可直接置位）。研究界面/内容列表/存档界面暂停教程；研究完成后 Esc 回世界当帧即可见。当前本体只有石头仓库（`warehouse::stone`）一个研究节点，`kind` 用于消歧与需求显示名。research 叶**没有** `on_error`/读取错误分支（缺失探针只是 false，不返回 `ReadError`）；提示“去科技树”只能靠描述文字。persistent 锁存后不再调用探针（研究在局内不会倒退；`restore` 先清 latched 再按 TUTS 恢复）；temporary 每帧重查。研究状态存 `RSCH`、**不进 TUTS**（TUTS 仍版本 2，无新字段）；没有取消研究/遗忘研究的动作；不改 `world.cpp`/事件表/触发计数/本体内容/旧 demo。（§1.64 起 `op` 再加第五种叶子 `dialog`（非任务、独立成条教程、蓝色 NEXT 点击推进）；research 面板仍为只读三行文本。）
    ⑧ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_research_en.png`（`research_tutorial_demo` 起层：`TUTORIAL 1/2`、`RESEARCH STONE WAREHOUSE` 与描述 `Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.`）、`tutorial_research_done_en.png`（研究完成 + Esc 回世界并关侧栏：`TUTORIAL 2/2`、`PRESS C` 与描述 `Press C to centre the view.`）：
    ![Tutorial panel before researching: TUTORIAL 1/2, RESEARCH STONE WAREHOUSE, Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.](images/tutorial_research_en.png)
    ![Tutorial panel after researching and returning to the world: TUTORIAL 2/2, PRESS C, Press C to centre the view.](images/tutorial_research_done_en.png)
64. **教程 `dialog` 检测器（非任务：按预设顺序显示提示文本，蓝色 NEXT 点击，显示完进入下一阶段教程）**。
    “非常感谢，现在添加下一个检测器，dialog，这个不是任务，只按照预设的顺序和内容显示提示文本，ui上会有一个蓝色高亮的下一段文字，点击后显示下一段文本，显示完成后进入下一阶段教程。顺便夸奖writer”
    于是：
    ① **语法、字段与非任务边界**：`op:"dialog"` 是第五种教程叶子（`TutorialOp::Dialog = 9`，排在 `Research = 8` 之后），**不是任务**：没有需求文案、没有完成条件，只按预设顺序显示提示文本。只接受 `op`、`texts` **两个字段**；其它（`mode`/`key`/`trigger`/`time`/`content`/`kind`/`dump_position`/`target`/`track`/`item`/`count`/`on_error`/`detectors` 等）写了拒绝 `field '<字段>' is not allowed in a 'dialog' detector`。`texts` **必填**：`EcfgValue` 数组（非数组 `texts must be an array`，缺 `a dialog detector needs texts`）；至少 1 条（`texts needs at least one text`）；最多 `kMaxTutorialDialogTexts = 16` 条（超限 `at most 16 dialog texts are allowed`）；每项必须是非空字符串（非串 `a dialog text must be a string`、空串 `a dialog text must not be empty`）。每条是字面文本或 `ui.ecfg` 的字符串 id（显示时 app 先 `locale.text`，与 description 同规则），可含 `{变量}` 占位（显示时 app 跑 `tutorial.interpolate`，解析期不校验）；按数组顺序保存到 `TutorialDetector.texts` → 编译到 `TutorialLeaf.texts`（`leaf.op = Dialog`，`content`/`kind` 空）。**dialog 必须独立成条教程**：解析完 detector 后，若树里出现 dialog 而整条教程的检测器不是单独这一个 dialog 叶（嵌套在 `and`/`or`/`xor`/`not`、与其它叶混合、两个 dialog、更深嵌套）→ 拒绝 `a dialog detector must be the whole detector of its tutorial`。dialog 教程的 `description` **可选**：不写合法（面板没有描述行）；写了必须是非空字符串（非串 `description must be a string in tutorial '<条目>'`、空 `description must not be empty in tutorial '<条目>'`），并照常显示为 dim 描述；**非 dialog 教程仍必填**（缺 `tutorial '<条目>' needs description`）。dialog 教程只接受 `id`、可选 `description` 与 `detector`：写 `judge`/`retry`/`on_fail` 字段出现即拒（含 `judge:0`/`retry:false`）：`judge is not allowed in a dialog tutorial`、`retry is not allowed in a dialog tutorial`、`on_fail is not allowed in a dialog tutorial`。dialog 叶占 1 叶/1 节点，与 key/build/container/research 共用每条教程 **8** 叶/16 节点/深度 8 预算（`a detector expression may have at most 8 leaves`）；没有 `mode`（不分持久/临时），不占变量、不写 `dump_position`、不用 elapsed/container、无 `on_error`/读取错误。未知 op 消息列表更新为 `unknown op '<值>'; the ops are key, build, container, research, dialog, and, or, xor and not`。需求文案为空：`render_requirement` 对 `Dialog` 返回空串，`tutorial_requirement_text` 对 dialog 教程在三语言下都是空串，不新增 requirement key（面板没有需求行）。
    ② **核心状态、函数表与视图**：`include/mine/runtime/content/components.h` 新增 `kMaxTutorialDialogTexts = 16`；`TutorialData` 末尾加 `u32 dialog[kMaxTutorialLeaves]`（每叶当前页下标，0 起；`== leaf.texts.size()` 表示全部预设文本已显示完；**临时显示状态，不存档**；`static_assert` 仍 trivially copyable，结构 +32 字节）。`TutorialFunctions` 末尾加 `u32 (*dialog_page)(const void* program, void* data, u32 leaf)` 与 `u32 (*dialog_advance)(const void* program, void* data, u32 leaf)`（`kTutorialFunctions` 表追加两表项，`header.struct_size == sizeof(TutorialFunctions)`；ABI 变化按无可避免处理）：`dialog_page` 返回夹到该叶 text 数的页（非 dialog/越界/空指针 → 0）；`dialog_advance` 在 page < text 数时自增写回并返回新页（夹到 text 数），否则返回原页；非 dialog/越界/空指针 → 0 且不改页。`reset_state`（`tutorial_tick` 的推进/retry/失败分支清锁存等状态处）与 `tutorial_restore` 都把 `data->dialog` 全部清 0（连同 latched/judging/judge_elapsed/elapsed/container；变量保留）。`include/mine/types/tutorial.h` 的 `Tutorial` 视图新增：`dialog()`（当前是否独立 dialog 教程：当前 step 根节点 `op == Dialog` 且对应叶 `op == Dialog`）、`dialog_texts()`（段数，非 dialog/无效 0）、`dialog_text(index)`（原始字符串：字面或字符串 id；越界/非 dialog/无效空串）、`dialog_page()`（当前页 0..段数；非 dialog/无效 0）、`dialog_advance()`（page 改变返回 true；最后一页/非 dialog/无效返回 false）。实现里 `dialog_leaf_of(program, data, leaf)` 校验 program/data、current 界内、leaf < 叶数且 < `kMaxTutorialLeaves`、`leaf.op == Dialog`；`dialog_page`/`dialog_advance` 走它，`Tutorial::dialog_advance()` 比较调用前后页并返回是否前进。`Tutorial::description()` 对无 description 的 dialog 返回空串；`tutorial_requirement_text` 对 dialog 步骤返回空串（三语言皆然），后续普通教程的需求文案照旧。
    ③ **tick 语义（显示完才为真；非任务）**：`tutorial_tick` 新增 `node.op == Dialog` 分支：取叶（`node.leaf` 在界内且 `leaf.op == Dialog`）；`computed = data->dialog[node.leaf] >= leaf->texts.size()`——**只有所有预设文本都已显示完才为真**（页由 app 的 NEXT 点击经 `dialog_advance` 推进，tick 自己从不改页）；不足时 root false、每 tick 返回 `None`，不推进。为真后按统一根/推进逻辑：dialog 教程没有 `judge`（解析拒绝）、无 `retry`/`on_fail`，根为真当帧立刻 `advance`（`current+1`、`reset_state` 清锁存与 dialog 页）并写日志 `world: tutorial '<id>' completed`（若全部完成再 `world: all tutorials completed`）；`tick_tutorials` 返回 1。dialog 无读取错误分支、无变量/elapsed/container/latch 语义（没有 mode，节点缺省 persistent 但只在其已完成为真时被推进并随即清状态）；`restore`/重置后页从 0 开始。每帧最多推进一次：同帧只推进到下一教程，下一教程从下一 tick 求值；测试覆盖 dialog→key 链、单段/多段、reset/restore 清页、后接 dialog/page 从 0 起、既有全部测试。
    ④ **app 面板、蓝色 NEXT 与点击**（`include/mine/app.h`、`src/app.cpp`）：调色板新增 `Palette.dialog_next = ore::make_rgba(110, 180, 255)`（**RGB 110,180,255** 的明显蓝色，仅用于 NEXT 文字）。教程面板布局抽成绘制与点击共用的 `MineApp::tutorial_panel_layout(const types::Tutorial&)`（`TutorialPanelLine{text,color,metrics}`、`TutorialPanelLayout{panel,inner_max,lines,has_next,next_hit}`）：非 dialog 面板与以前完全一致——标题（`tutorial.title`，accent）→ 需求（text，空跳过）→ 描述（`locale.text(description)`→`interpolate`，dim，空跳过），同一测量/换行/宽高（`inner_max = max(32, screen_w - x - 2*padding)`；`panel = min(screen, inner+2*padding)`；`padding=6*unit_`、`gap=3*unit_`）/位置分数与夹取/`draw_line`。dialog 面板顺序：**① 标题 `TUTORIAL current+1/count`（accent）；② 可选 description（非空时 `locale.text`→`interpolate`，dim）；③ 当前段文本：`page = dialog_page()`，`page < dialog_texts()` 时取 `dialog_text(page)` → `locale.text` → `interpolate`，正文色 `kPalette.text`；若 `page >= dialog_texts()`（防御，正常同帧已推进）则显示最后一段（段数>0 时 `dialog_text(count-1)`）且不画 NEXT；④ 蓝色 NEXT：`locale.text("tutorial.dialog.next")`（en `NEXT`、zh-Hans `下一段`、zh-Hant `下一段`），颜色 `kPalette.dialog_next`，仅 `page < dialog_texts()` 时显示（每页都有，包括最后一页）**。需求文案为空自然跳过；文本与描述一样本地化后 `{变量}` 插值（变量来自同一任务方块其它教程的 dump_position，如 `{spot}`→`(x, y)`）；无头像/音效/打字机动画/其它文案。点击：`handle_world_input` 的左键按下分支在最前加 `if (input.mouse_pressed(Left) && dialog_next_clicked(mouse)) { /* 已消费 */ } else if (...原条件...) { ...原拖拽/点选/放置/侧栏/地图点击... }`；`dialog_next_clicked` 按 `plots()` 逆序（后画的面板在上）遍历运行中的 dialog 面板，`has_next` 且指针落在 `next_hit`（NEXT 文本测量矩形 + `4*unit_` 边距）内时调用该面板 `tutorial.dialog_advance()` 并返回 true 消费这次左键点击（不进入拖拽、不选中/双击、不放建筑、不触发侧栏与地图点击；同帧其余部分——按键、世界 `refresh/tick`、指针更新——照常；不要求指针在地图区域内）；点 dialog 面板其它位置或非 dialog 面板不消费，原逻辑照旧。时序：`on_update` 先 `handle_world_input`（点击改页），同帧末尾 `tick_tutorials`：非最后一页 → root false 不推进，同帧 draw 已显示下一段；最后一页 → page==count → 根为真 → **同帧**推进下一教程并清页，面板立即变成下一教程（`world: tutorial '<id>' completed` 当帧日志）；不点击则 dialog 永不自动推进。研究/内容列表/存档界面照旧暂停教程。
    ⑤ **TUTS 仍版本 2（页进度不存档）**：`TUTS` chunk 仍**版本 2**、无新字段/新状态；dialog 页是临时显示状态，写入读档恢复走 `tutorial_restore` 时 `dialog[]` 清 0，所以读档/重挂/restore 后当前 dialog 教程**从第一段重新显示**（当前教程 id、锁存、计时、elapsed、变量仍按 TUTS 照旧保存/恢复）；完成 dialog 进入下一教程后，保存的 current/id 是下一教程，页从 0 起（下一教程重复 dialog 时同样从第一段开始）。dialog 不经过事件表、不新增触发器/监听、不改 `trigger_count`；无新变量、无新需求 key；不改 `world.cpp`/EventTable/研究/容器/旧 demo/本体内容。
    ⑥ **演示包 `dialog_tutorial_demo` 与真输入冒烟**：新增内容包 `games/mine/tests/data/dialog_tutorial_demo/`（**不新增内容定义**，只用本体任务方块与地板）：`pack.ecfg`（`id:"dialog_tutorial_demo"`、`name:"Dialog tutorial demo"`、`version:"0.1"`）；`layers.ecfg` 给 story 追加一层 `dialog_showcase`（排在本体 `entrance::` 之后 → index 1，故事共 2 层、HUD LAYER 2/2；16×9×3 泥地 floor layer 0 `dirt`）：层 2 (7,1) 2×1 `structure::task_block`（占 (7,1)-(8,1)）tutorial ui 0.02/0.10，教程链两条：`welcome`（id welcome，**不写 description**；`op:"dialog"` texts `["Welcome to the mine.", "Drag drops onto a warehouse to store them.", "Click NEXT to continue."]`）→ `press_c`（id press_c，description `Press C to centre the view.`；`op:"key" key:"C" trigger:"press"`）。**真输入无头冒烟**（debug 二进制 `--headless --frames 200000 --size 1280x720 --content games/mine/tests/data/dialog_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en --input-server 39613 --save /tmp/dialog_smoke_save.t2dsave`，脚本 `/tmp/dialog_smoke.py`，日志 `/tmp/dialog_smoke.log`，exit 0）：加载 :17 `content: 2 base pack(s) with 8 and 7 image(s), 1 pack(s) with 0 and 0 image(s), 0 mod(s) ... -> 8 registered, 5 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`；:39 `world: the story describes 2 layer(s)`；:40 `world: layer 1 is 16x9 with 3 tile layer(s): 145 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`。起层面板 `TUTORIAL 1/2`、`Welcome to the mine.`、蓝色 NEXT（`/tmp/dialog_smoke_1.png`）。按调色板蓝色 RGB (110,180,255) 的像素检测 NEXT：命中框约 x 39-61、y 144-151（纯蓝核心 3 像素 + 抗锯齿），取中心 **点击坐标 (50,147)**（`mouse move 50 147` + `mouse click left`）：第 1 次 → 同帧显示第二段 `Drag drops onto a warehouse to store them.`（`/tmp/dialog_smoke_2.png`，面板随文本变宽）；第 2 次 → 第三段 `Click NEXT to continue.`（`/tmp/dialog_smoke_3.png`）；第 3 次（最后一页）→ 页到 3==段数，同帧 `tick_tutorials` 推进，日志 :102 `world: tutorial 'welcome' completed`，面板立即 `TUTORIAL 2/2`、`PRESS C`、`Press C to centre the view.`、无 NEXT（`/tmp/dialog_smoke_done.png`）；按 C → :106 `world: tutorial 'press_c' completed`、:107 `world: all tutorials completed`（`/tmp/dialog_smoke_complete.png`，面板消失）。日志无 selected/drag/drop 行；底部 HUD 为 `POINTER OFF THE MAP`（点击 (50,147) 在地图左侧 void 区且被消费，不点选/不拖动/不放置）。另用本体 `tutorial_demo` 起层核对非 dialog 面板（`TUTORIAL 1/3`、`PRESS B`、`Press B to warm up.`）与之前一致。
    ⑦ **测试**：`test_tutorial` 97/2429（§1.63）→ **106 用例 / 2864 断言**（本轮 +9：核心 6 + 层 3）。核心 6 个：`a_dialog_detector_parses_with_optional_description_and_texts`（:9141）、`the_tutorial_rule_refuses_bad_dialog_detectors_and_fields`（:9212）、`dialog_detectors_compile_to_one_leaf_and_have_no_requirement`（:9363）、`a_dialog_leaf_page_is_read_and_advanced_through_the_view`（:9458）、`a_dialog_tutorial_advances_only_once_every_text_was_shown`（:9645）、`a_dialog_page_is_not_saved_and_a_load_shows_the_first_text_again`（:9738）；层 3 个：`a_layer_dialog_advances_on_clicks_and_then_moves_on`（:9845）、`a_single_text_dialog_finishes_on_its_one_click`（:9913）、`restore_clears_a_dialog_back_to_its_first_text`（:9963）。覆盖：解析（1/3/16 段、可选/省略 description、字面/字符串 id/`{var}`、`Dialog=9`、缺省 persistent、未知 op 新列表）；拒绝表（缺 texts/非数组（含 table）/空/17 段/非串项/空项；mode/key/trigger/time/content/kind/dump_position/target/track/item/count/on_error/detectors 额外字段 `field '<字段>' is not allowed in a 'dialog' detector`；and/not/or(双 dialog)/深层嵌套 → `a dialog detector must be the whole detector of its tutorial`；judge:0/1/"x"、retry:false/true、on_fail → 各自 not allowed in a dialog tutorial；description 非串/空仍拒；非 dialog 缺 description 仍拒）；编译（1 叶 1 节点、leaf.op Dialog、texts 顺序、content/kind 空、无 dump/target/on_error、不占变量、后续 key 叶正常）；需求三语言空（有/无 description），后续 key 教程仍 `PRESS C`；视图/函数表（初始页 0、dialog_text 越界空、未完成 tick 不推进、advance 逐页→count 后 false 不再增、tick 在 page==count 当帧 Advanced 仅推进一格、单段一次 advance 即完成、非 dialog/invalid/空 program/空 functions/complete 安全、直接调函数表：非 dialog→0 不改页、越界 0、99 夹到 count、null 参数安全、`header.struct_size==sizeof(TutorialFunctions)`、`dialog_text` 保原文且 `interpolate` 与描述同规则）；链（两个 dialog：页各自从 0 起、期间按 C 不推进、完成只推进一格、之后 key C→key D 正常）；TUTS（页=2 存档：TUTS 仍 v2、原始字段 current=0/id=talk/latched=0/judging=0/elapsed_count=1/variables=0、无尾随字节；读档后 page 回 0 显示 First，再点 3 次同帧推进到 after、按 C 完成）；层（welcome 3 段逐次 advance + tick 保持 current0、第 3 次后 tick 返回 1 进 press_c、按 C 完成；单段 dialog；restore 清页与两个 dialog 链接力）。`test_text` 9/523（§1.63）→ **9 用例 / 525 断言**（`tutorial.dialog.next` ×3 语言）；`test_content_runtime` **12/425 不变**（`TutorialData` + `dialog[8]` 与 `TutorialFunctions` +2 表项后 static_assert 与表大小仍通过）；`test_research` 15/172、`test_game_save` 22/388、`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 均不变；全量 **49/49**（debug 7.16s / release 3.17s 实跑）。
    ⑧ **限制与留白**：dialog **不是任务**——没有需求文案/需求行、没有变量、没有 `judge`/`retry`/`on_fail`/失败分支，只按预设顺序显示提示文本；必须**独立成条教程**（不能嵌套/组合；与其它叶共用 8 叶预算）；`texts` 1..16 条非空字符串；`description` 可选（写了照常 dim 显示）；必须把每段都显示完、并在最后一页**再点一次** NEXT 才满足（不自动推进）；页进度是临时显示状态**不入 TUTS**，读档/`restore`/重置从第一段重显；点击只消费落在 NEXT 命中矩形的那一次左键（面板其它位置、非 dialog 面板、其它点击照旧作用于原目标）；多个面板重叠取绘制顺序最上层；**只能点击 NEXT 推进**，没有键盘/其它推进键；没有头像/音效/打字机动画/额外提示文案（除 `tutorial.dialog.next`）；dialog 不经过事件表/不新增触发器/触发计数不变；不改研究/内容列表/存档界面暂停教程的规则；不改 `world.cpp`/EventTable/本体内容/旧 demo/演示包；无新增变量/需求 key。
    ⑨ **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_dialog_en.png`（`dialog_tutorial_demo` 起层：`TUTORIAL 1/2`、第一段 `Welcome to the mine.`、蓝色 `NEXT`）、`tutorial_dialog_second_en.png`（第 1 次点击 NEXT 后：`TUTORIAL 1/2`、第二段 `Drag drops onto a warehouse to store them.`、蓝色 `NEXT`）、`tutorial_dialog_done_en.png`（点完所有段进入下一教程：`TUTORIAL 2/2`、`PRESS C`、描述 `Press C to centre the view.`，无蓝色 NEXT）：
    ![A dialog tutorial on its first text: TUTORIAL 1/2, Welcome to the mine., and a blue NEXT.](images/tutorial_dialog_en.png)
    ![The dialog tutorial after one NEXT click: TUTORIAL 1/2, Drag drops onto a warehouse to store them., and a blue NEXT.](images/tutorial_dialog_second_en.png)
    ![The tutorial after the last dialog text was clicked: TUTORIAL 2/2, PRESS C, Press C to centre the view.](images/tutorial_dialog_done_en.png)
以上六十四条是当前唯一的内容性输入。除此之外的一切内容均由设计者后续提供（见 §7）。

---

## 2. 由已确认需求推导出的工程约束

这些是**技术结论**，不涉及具体内容：

* **"层"是一等概念**：层要有独立的地图实例、独立的资源/结构/需求集合，以及"层间推进"的
  状态机（当前层 → 需求全部完成 → 解锁下一层）。
* **"需求"是一等概念**：需求 = 目标（原料或产物）+ 数量 + 提交方式；完成判定必须在服务端权威
  执行，并且状态可被客户端观测（HUD / 终端面板）。
* **内容必须数据驱动**：既然内容由设计者定义，代码里**不能**出现资源枚举、结构枚举、配方表或
  建筑清单。层、资源、结构、需求、配方、建筑都以数据描述，代码只提供加载与执行。
* **内容（定义与逻辑）要能从外部加载**：本体只做核心逻辑，内容以**模组包**形式提供——一个目录、一份
  清单、若干内容文件，外加可选的 **C++ 模块**（共享库 + 版本化的 C ABI）。一个模组坏了只影响它自己：
  报告、跳过、游戏继续跑。见 `docs/MODS.md`。
* **内容必须可观察**：内容由设计者写、且会反复修改，"改一个文件立刻看到结果"必须是工具的一部分，
  而不是每次重启游戏。为此提供**单层沙盒**调试模式（`docs/SANDBOX.md`）：只渲染一层、没有需求与
  推进，面板列出数据注册出的内容与 id，改完文件按 F5 重载，已放置的格子按**名字**重新定位。
* **程序生成**：无尽模式的层内容必须由 `(seed, 层号)` 唯一决定，同种子完全可复现
  （可复现是联机与问题复现的前提）。
* **多边形是美术风格，资源仍是图片**（§1.10）：贴图是"多边形风格"的**图片**（低多边形、平色块、
  硬边），引擎**照常使用图片资源**——位图文件随内容包提供，引擎加载成纹理后按格子绘制。
  引擎**不做矢量多边形渲染**：多边形感来自美术，不来自几何；现有的 `SpriteBatch`（带贴图的四边形）
  就是画它的方式。
  由此定下的工程约束：内容包要能带**图片文件**，内容条目用相对路径引用（`image:"art/wall.png"`），
  引擎负责解析路径、校验文件存在、加载纹理（Ore 已有 PNG 解码：`ore::Image::load_png`）。
  `[已实现]` 加载时解析并校验 `image` 字段（存在性 + PNG），沙盒已经用**真实贴图**画格子与面板色块
  （截图见 `docs/MODS.md`）。**一份内容一张纹理、不进图集**（§1.18）：每份带图的内容单独一张纹理，
  按原样上传，绘制时按内容分组（一个批次绑定一张纹理）。世界渲染在 M2 里走同一条路。
* **没有玩家角色**（§1.11）：不存在"角色"这个实体——没有角色贴图、没有角色碰撞体、没有角色移动。
  输入是**相机与指针**：平移/缩放视角、指向格子、选择并下达动作。多人时每个玩家各有一份视角，
  作用在**同一张图**上（是否协作/竞争仍未定，见下条）。这也意味着"出生点"这类字段不属于握手与地图数据，
  而"玩家位置"不需要进快照——**要同步的是世界状态与各自的视角**。
* **地图是“上百格见方”的量级，相机与指针是唯一输入**（§1.11）：玩法要在几百×几百格的图上跑，
  所以存储、查询与绘制都**不能随地图面积线性变慢**：
  * 存储：框架的 `TileMap` 分块（32×32）惰性分配；游戏自己的地图格 `mine::ContentGrid` **每格 4 字节**
    （内容 id + kind + “内容已消失”标志打包进 32 位），**按层惰性分配**，已放置计数是计数器而不是遍历——
    512×512 一层 1 MiB，1024×1024×8 层全写满 32 MiB。`[已实现]`
  * 查询/绘制：`t2d::Camera2D::visible_cells()` 给出视口覆盖的格子范围，渲染只走这一段；
    缩放很小时按“每 N 格一个四边形”采样绘制（见 `docs/SANDBOX.md` §7）。`[已实现]`
  * 相机：平移、以指针为锚点缩放、复位、边界限制（`clamp_to`：视图停在图边，图小于视口时居中）。`[已实现]`
  * 指针坐标：**平台层就把指针换算成帧缓冲像素**（`ore::PixelScale`：帧缓冲尺寸 / 窗口内容尺寸，
    逐轴），命中测试、绘制与相机锚点因此是同一套坐标；缩放显示器（1.6667 倍的 GNOME/Wayland 会话）
    上不做这一步，指针会整体偏向左上、永远到不了界面右下角。`[已实现]`
  * 每帧动态数据（顶点）从 upload ring 的一段里分配，**段满则整批丢弃**，所以一屏四边形多的界面
    必须把 `AppConfig::upload_segment_size` 调大（mine 用 4 MiB）。`[已实现]`
* **世界是地块的集合，格子是它的索引**（§1.12、§1.13）：一层矿场 = 一张地图格 + 一堆地块 + 一副骰子，
  三者都由 `mine/world.h` 的 `MineLayer` 持有，`MineWorld` 持有"哪一层正在被玩"。**地块与地图格都要有，
  因为它们回答的问题不同**：地图格（`ContentGrid`，每格 4 字节）回答"这一格是哪条内容"——存档、路由查询、
  剔除都走它；地块回答"这是什么东西"——占地（3×3 是一个地块而不是九个格）、节奏、朝向。**只有被进入的那一层在
  内存里**（层数可以很多），而生成器只看得到 `(seed, 层号)`，所以再进来一次拿回的是同一个矿场。
  * **查询与绘制不随地图面积变慢**：地块按 32×32 的块建索引（与框架 `TileMap` 同一套分块），
    一个 3×3 会登记进它碰到的每个块，**一次查询里每个地块只被访问一次**（戳记去重）；绘制、放置检查、
    指针命中的成本因此是"屏幕上有什么"。
  * **代价写在明处**：地块是 C++ 对象（约 56 字节），地图格是 4 字节。**一层里每一格都是一个地块的图，
    存储是打包格子的十倍以上**——设计者的层规则（§7.3、§7.4）决定一层有多少地块，这条数字是给那时候用的。
  * **两条推进路径**（§1.13）：`refresh()` 走过全部地块、只为脏的付钱；`tick(dt)` 只走"会跑的"那些
    （层在创建地块时就分好了列表，不在运行时判类型）。两条路径每帧各一次，做了什么由世界视图的 HUD 报出来。
  * **世界还有第二半：实体**（§1.24）：地块是"占着格子的固定物"，**实体**是"不在格子上、会动的东西"。
    它有一个**位置**（浮点，**不与瓦片地图对齐**——3.5、2.25 就是一个位置，没有任何东西会把它对齐到格子上），
    能**移动**、能**交互**，并且**默认每 tick 被更新**：声明一个更新间隔就按间隔跑，声明"不自动更新"就一次
    也不跑（那就由别的东西驱动它）。两者回答的问题不同，所以**实体不继承地块**：地块回答"哪一格是什么"
    （格子 + 占地 + 朝向），实体回答"什么东西在哪一点"（位置 + 移动）。一层里**所有实体编入一张四叉树**
    （`mine/quadtree.h`），所以"这个位置一定范围内有哪些实体"是**答案的代价**，不是"这一层有多少东西"的
    代价——实测（release，10000 个实体铺在 1000×1000 的层里）一次半径 20 的查询走 21 个节点、只测
    **31 个条目**，而线性遍历要测 10000 个。
  * **生成器接口固定为 `(seed, 层号) -> LayerSpec`**：`LayerSpec` = 地图形状 + 要放的内容（kind、名字、
    瓦片层、锚点、占地）。故事模式回设计者的数据，无尽模式由种子推出来，**两者产出同一种结构**，
    下游（渲染、需求、推进）不需要区分模式。**故事模式的层规则已经是数据**（`layer::` 的
  `size::` 与 `floor::`，见 §4 与 `docs/MODS.md` §0），所以故事模式放的正是设计者写的东西；
  **还没有规则的地方**（无尽模式、以及故事里"每层有哪些资源/结构"）生成器什么都不放：
  空层也是层——能进、能走、能查、能画。`[已实现]`
* **内容逻辑有它自己的命名空间**（§1.12、§1.13）：定义是数据（`.ecfg` 表 + 注册表），**逻辑是 C++**，
  住在 `mine::types`（`docs/TYPES.md`）。这个命名空间是两半之间的契约：数据说"有什么"，类型说
  "它怎么运转"。**里面不出现任何内容名字**——没有资源、结构、机器、配方被写进代码。
  由此定下的工程约束：
  * **地块（`types/tile.h`）是"占据格子的固定物体"的基类**：地板、矿物、机器都是它。它带
    **kind + id**（与地图格、存档同一套身份：名字永远来自注册表，地块不存名字），
    **占地矩形**（左上角为锚点；`covers`/`cell_count`/`within`/`overlaps`），以及"内容是否还在"
    （内容消失时保留 id 与位置，回来时按名字修好）。**2×2、3×3、2×3 不是特例，而是同一个矩形**，
    所以"一个结构跨格怎么办"在类型层不是分支。
  * **地块分两类，而且是一棵继承树**（§1.14）：`Tile` → `SceneTile` → `EntityTile`。场景地块
    **没有每帧路径**（脏标记 + `refresh()`，调用方只为"改过的东西"付钱）；**实体地块是场景地块**
    （世界变化时同样按需刷新）**再加自己的节奏**（`period_seconds()`：0 = 每 tick；`advance(dt)` 到点才运行）。
    因为实体地块**是**场景地块，"要不要 tick"不能靠运行时判类型：**层在创建时就把要 tick 的地块放进
    自己的列表**，刷新那一遍走过全部地块、只为脏的付钱，tick 那一遍只走机器。这就是省下来的东西。
  * **渲染朝向是地块的属性**（§1.14）：基类带 `random_reverse`（内容数据说"这块内容可以掉头"）与
    `mirrored()`（结果）。**只在地图初始化时掷一次**，用**层自己的 `t2d::Rng`**（种子来自世界 seed）
    决定 50% 左右翻转，之后渲染每帧只读结果；**开关为假的地块不消耗随机数**（改一块内容不会把后面
    地块的骰子整体挪位）；**它只关于渲染**——地块做什么从不被镜像。手工指定用 `set_mirrored()`。
  * **节奏按时间而不是按 tick 计数**：`advance()` 拿到的是这一帧的秒数，余数留下（一秒的周期不漂移）；
    **一帧长于一个周期时只运行一次**，并把**整段时间**交给 `on_update(elapsed)`——地块不能补跑错过的
    tick，否则"矿场产出多少"会取决于帧是怎么掉的；这段时间怎么记账是内容的事。
* **地板是一类内容，也是一个标记**（§1.16）：`ContentKind::Floor`（**追加在类别表末尾**——类别值
  被打进每个地图格与每份存档，插在中间等于给后面的内容重新编号）与 `mine::types::Floor`
  （`SceneTile` 的子类，只多一个 `is_floor()` 标记）。**"是不是地板"是东西的种类，不是数据里的开关**：
  机器放下之前问脚下的格子、寻路迈步之前问前面的格子，都不需要知道任何一块地板的名字。
  沙盒把 `floor` 与 `ore` 也算作"占格子"的类别，所以设计者能直接把泥地与石头铺出来看。
* **矿物是一类内容，也是一个标记**（§1.19）：`ContentKind::Ore`（同样**追加在类别表末尾**）与
  `mine::types::SingleOre`（`SceneTile` 的子类，只多一个 `is_ore()` 标记：一格一块、可以挖出来的
  东西——`ore::` 表声明）。**散点生成器**是层创建器的一种（`layer::` 的 `scatter::`）：在指定瓦片层上
  按**平均密度**撒指定的内容，**最小/最大生成数量**夹住结果，**地板限制**决定哪些格子可用；
  **数量由规则定、位置由这一层的骰子定**（同一个种子同一张图，不同种子同一个矿场的不同布局）。
* **美术资源一块内容一张图**（§1.18）：引擎**不为内容建图集**——每份带图的内容单独一张纹理，按原样上传
  （尺寸随意，一格通常 128/256 像素；不缩放也不拒绝）。代价写在明处：**一次绘制绑定一张纹理**，所以
  屏幕上出现几种图就是几个批次（沙盒一屏是个位数；M2 的世界渲染按内容分组绘制，瓶颈出现时再谈纹理数组）。
  命名不限，**官方内容用蛇形命名**。
* **引擎会读的字段是两个**（§1.15）：`image`（贴图，路径相对**声明它的那个文件**）与
  `random_reverse`（是否允许地图初始化时左右翻转渲染）。**读不懂就报告**：`random_reverse:1` 是数据错误，
  不是"悄悄当成假"。其余字段全部是设计者的，引擎不看。本体内容（`games/mine/content/`）与内容包、
  模组的内容文件走同一套规则。
* **一张地图要有多个瓦片层**：地面、矿脉、结构、物流这些东西要能**分开描述、分开查询、分开渲染**——
  一层放一样，绘制自下而上叠起来；碰撞查询按"层掩码"（`LayerMask`）走，**哪一层挡路由游戏数据决定**，
  引擎不预设"第 0 层是地面"这种含义。层数上限 32，每层各自分块存储，没写过的层只占块头。
* **俯视语义**：游戏要的是平面俯视、格子对齐、**无重力**，与横版平台跳跃无关；框架里曾经用于验证的
  横版演示（平台跳跃世界、它的快照/预测与美术）已按设计者的判断**删除**——它不是本项目内容，
  留着还会把尚未确定的联机与模拟设计往那个形状上带。游戏自己的俯视模拟层在 M2 里建，
  复用框架的 tilemap、渲染、传输层（`ILink`/共享内存/KCP）与协议框架。
* **联机形态未定**：框架已具备半分离通路（单机=共享内存、联机=KCP、专用服务器无图形），
  游戏层预留接入点，但**是否支持联机、几人、协作还是竞争，由设计者决定**。已确定的部分：既然没有
  玩家角色、所有人都是上帝视角（§1.11），那么"玩家"在数据上是一份**视角 + 选择**，不是地图上的实体。

---

## 3. 视角与操作（工程约束）

* `[M2]` 平面 2D 俯视、格子对齐、正交投影、**无重力**。
* `[M2]` **没有玩家角色**（§1.11）：输入不驱动任何化身，而是驱动**相机与指针**——
  * 相机：平移（方向键 / 拖拽）、缩放（滚轮）、复位；视角是每个玩家自己的一份；
  * 指针：指向格子（悬停即选中）、框选、对选中目标下达动作；
  * 动作表（挖掘、放置、取放、使用设施…）属于内容，由设计者给出清单后实现（§7.14），
    实现上必须支持键位重绑定与动作表可配置。
* `[M2]` 因此**不存在"角色与格子碰撞"这一层**：碰撞只服务于结构、物流与需求判定
  （哪一层挡路由层掩码决定）。`[已实现]` 相机的边界限制：`t2d::Camera2D::clamp_to()`（视图停在图边，
  图小于视口时居中），以及 `fit()` 一帧把整张图框进视口。`[已实现]` **缩放的上下限是设计者给的**
  （§1.30）：世界视图只能把一格画成 **40–100 像素**（`mine/view_limits.h`），于是 `fit()` 也只能到
  范围允许的地方——100×100 的层在 1280×720 的窗口里"整图入框"要约 12 像素/格，取景因此停在 40。
* 键位分工（工程建议，非内容）：相机一组键；指针/选择一组键；界面一组键；快捷键栏。
* `[已实现]` **世界视图**（会话界面按 Enter，或 `--world-view 1`）：进入矿场的一层，按游戏的方式画它
  （所有瓦片层自下而上、每个地块画满自己的占地、按 `mirrored` 左右翻转、没有网格线与标签），
  输入只有相机与指针，底部两行 HUD 说出这一层是什么、指针指着哪个地块、以及两条推进路径这一帧做了什么。
  指针现在能做两件事：**按住左键拖动掉落物**（§1.25），以及**双击选中带容器的地块**——它的内容显示在
  界面最上方居中（§1.31）。
  `[ ]` 走进上一层/下一层（只有被进入的那层在内存里，同一 `(seed, 层号)` 再进来是同一个矿场），
  `C` 复位视角，`F5` 重载内容并重建这一层，`F6` 内容列表，`Esc` 回会话界面。
  `--layer-fill bands|scatter` 是**调试填充**：它不点名任何内容，只把注册表里的东西铺出来——
  是"注册表长什么样"的视图，不是矿场的规则（与沙盒的 `--fill` 同一条约定）。
  `--layer-drops 1` 是**掉落物的调试填充**：把注册表里 `drop::` 的每一条铺一个在层里（同样不点名内容），
  好在"按数据放掉落物"的规则出现之前先看见它们、拖动它们。
  指针能"做"什么仍然等动作表（§7.14）——**第一个动作已经给了**（§1.25）：**按住左键拖动掉落物**；
  其余动作（选择、框选、放置、取放、下达、取消……）仍在等。
  `[已实现]` **左上角的层数**（§1.20）：`层1/2`——**从 1 开始数**（玩家数的第一层就是第 1 层），
  斜杠后面是故事描述的层数；故事没有描述这一层（走到故事之外）或是无尽模式时只写当前层
  （没有总数可说，不编一个）。**模式说了算**（`layer_depth_for(模式, 规则, 层号)`，
  `mine/layer_rules.h`）：只有故事有总数可数，所以无尽模式不会因为本体内容描述了第 1 层就把自己说成
  "1/1 层矿场"。它画在**图层之上**（与底部状态栏同一条规则：地图不能把玩家自己的状态画掉）。
  底部那行仍然是**引擎的**编号（从 0 开始，与 `--mine-layer` 一致）——两个读者，两套编号。
* 沙盒（`docs/SANDBOX.md`）现在就是这套操作的样子：光标 + 相机 + 指针动作，没有角色；
  它的**试玩**（按 `P`，§9 of `docs/SANDBOX.md`）把这套操作单独拿出来跑一遍——同一层、按游戏的画法画、
  输入只有相机与指针，是 M2 世界视图的第一个使用者。

---

## 4. 分层世界（工程约束）

* `[M2]` 层由**数据描述**，字段至少包含：层号、层名、该层资源集合、该层结构集合、该层需求集合。
  具体字段与含义待设计者确认（§7）。
* `[M2]` 每层一张独立地图实例；进入某层时才生成/加载（层数可以很多）。
* `[M1]` 层里的东西是**地块**（§1.12）：占据格子的固定物体，可以只占一格，也可以占 2×2、3×3、2×3。
  地块属于**某一层**（`Tile::layer()`），重叠判断因此只在同层之间成立——地板与站在它上面的机器
  是两层上的两个地块，不是冲突。类型见 `mine/types/tile.h`，说明见 `docs/TYPES.md`。
* `[M2]` 层间通道：由数据描述（通道类型与解锁条件），当前唯一确认的解锁条件是"本层需求全部完成"。
* `[已实现]` 生成器接口固定为 `generate_layer(seed, index) -> LayerSpec`（`mine/world.h` 的 `LayerGenerator`）：
  * 故事模式：返回设计者提供的数据（预设流程）。
  * 无尽模式：由 `(seed, index)` 确定性生成。
  两者产出同一种数据结构，因此下游代码（渲染、需求、推进）不需要区分模式。
* `[已实现]` **故事模式的层规则就是数据**（`mine/layer_rules.h`）：`layer::` 下每个条目是一层，
  **写的顺序就是矿场的顺序**——第一个是第 0 层，第二个是第 1 层……与注册表发号同序，所以第 n 层的内容
  id 是 n+1，存档按名字永远对得上。一层的**创建器按固定顺序跑**（地板先铺、散点后撒），引擎读三张表
  （`docs/MODS.md` §0）：
  * `size::`：`width` / `height`（1..4096 格）、`tile_layers`（1..32）；不写的字段用会话/命令行的尺寸。
  * `floor::`：**地板创建器**——`layer` 选瓦片层（默认 0），规则 `full_flash:"<地板名>"` 把这一层的
    **每个格子**都设成那个地板（一格一个地块：每格因此都能单独换，`random_reverse` 也才有意义——
    一张覆盖全图的地块只有一个翻转决定）。
  * `scatter::`：**散点生成器**，一个条目一个——在指定瓦片层上撒指定的东西（`kind` + `content`），
    四个属性是**最小/最大生成数量、平均密度、地板限制**（外加它撒在哪一层）。可用格子 = 在图内 +
    这一层还没有东西 + 满足地板限制；数量在 `density × 可用格子数` 附近波动再被 min/max 夹住，
    **可用格子不够时地图赢**（限制是规则、最小值是愿望），差多少会**说出来**（`LayerSpec::problems`
    → 建层报告 → 画面）。落点来自这一层的骰子（`layer_seed(种子, 层号)`）：数量由规则定、位置由骰子定。
  条目下**其它字段是设计者的**（`name`、`resources`、以后的 `structures` / `demands`），引擎不解释；
  `size::` / `floor::` / `scatter::` 里的字段**是引擎的**，写错名字**指名报告**而不是忽略。名字注册表里
  没有时，层照建、每个格子被拒一次，但**只报一条原因**，画面中央写明原因。
  实测（解析 → 规则 → 生成器 → 建层）：48×32 的 `full_flash` = 1536 个地块 / 769 个翻转 / 0.7 ms；
  200×200 = 40000 个地块 / 23.6 ms；512×512 = 262144 个地块 / 154.6 ms。
* `[待设计者]` 层规则里**还没有的**：§7.3 的"每层生成哪些资源/结构"、§7.8 的故事流程（层数、每层目标、
  剧情文本）、§7.10 的数值。（§1.21 给了第一份：1 层、100×100、石头 20–35；其余仍在等。）无尽模式仍由 `(seed, 层号)` 推（§7.9 未定），所以它进的是空层；两个
  **调试生成器**（`debug_band_generator` / `debug_scatter_generator`：把注册表里的内容铺出来，
  不点名任何内容）仍在，用于"内容还没进层规则时先看看它长什么样"。
* `[已实现]` **物品类与 `item::` 定义器**（§1.22）：`mine::types::Item`（`types/item.h`）是"不在图上的
  内容"——机器产出、配方进出、需求点名、玩家携带的都是它；身份与地块同一套（**类别 + 注册表发出去的
  id**，名字永远在注册表里），引擎为它读的字段只有 `image`（`random_reverse` 是**地块**的字段）。
  数据侧 `item::` 表 → `read_item_definition()` / `item_definitions()` / `make_item()`
  （`types/item_definition.h`），加载时读一遍并**留下来**（`ContentDefinitions::find_item()`）。
  **本体内容里的第一件物品就是石头**（§1.23）：`content/items.ecfg` 的 `item:: stone::` 与贴图
  `content/art/item_stone.png`——它与矿物 `stone` 同名而不冲突（名字按种类发号），加载时被注册、定义被
  留下、贴图被解码成它自己的一张纹理；**其余物品仍然是设计者的**（§7.2），代码与数据都不编。
* `[已实现]` **实体类与它的四叉树**（§1.24）：`mine::types::Entity`（`types/entity.h`）是**不在格子上**
  的东西——它有一个**位置**（浮点，不与瓦片地图对齐）、能移动、能被要求交互，并且**默认每 tick 被更新**：
  声明更新间隔就按间隔跑，声明"不自动更新"就一次也不跑（由别的东西驱动它）。节奏与地块**共用一条规则**
  （`types/update_cadence.h`）：一帧比一个周期长时**只跑一次**，把整段时间交给它，不重放错过的 tick——
  否则一次卡顿就会改变矿场产出什么。实体**不继承地块**（地块是格子，实体是一个点），两者共享的是身份
  （类别 + id + 注册表给的名字）。一层里的实体由 `MineLayer` 持有并**编入一张四叉树**（`mine/quadtree.h`），
  `entities_within(点, 半径)` 回答"这附近有什么"，结果按**出生顺序**给出（同一个问题两次得到同一个答案）；
  移动与销毁都经过层，所以索引不会因为谁忘了说而失效（移动是实体自己告诉层的：它知道自己属于哪一层）。
  **还没有内容生成实体**（§7.7 等设计者）：现在能造出实体的只有 C++——本体或代码表模组。
* `[已实现]` **掉落物**（§1.25）：`mine::types::Drop`（`types/drop.h`）是**实体的一种**，它把两件事定下来——
  **层不更新它**（躺在那儿不会自己变化），并且**指针可以拖它**（`draggable()` 为真，`PointerDrag` 负责拖）。
  数据侧 `drop::` 表 → `read_drop_definition()` / `drop_definitions()` / `make_drop()`
  （`types/drop_definition.h`），引擎为它读的字段只有 `image`（它躺在地上长什么样）。
  它和地块一样有身份（类别 + 注册表发出去的 id + 名字），和实体一样有自由位置与四叉树——世界里它画成
  **一格大、以位置为中心**的图，所以躺在四格之间时就是压在四格上（这正是"位置不是格子"的样子）。
  `--layer-drops 1` 是它的调试填充（一层里每个 `drop::` 条目铺一个）；**还没有数据说"哪里该有掉落物"**，
  所以游戏本体内容里一个掉落物都没有——等的正是 §7.2/§7.7。
* `[已实现]` **钻头**（§1.26）：`mine::types::Drill`（`types/drill.h`）是**实体地块**（`EntityTile`），
  它站在矿**上面**——矿在它下面的瓦片层，因为一个格子每层只放一个地块（§1.12）。数据侧：
  `drill::` 表给 `dig_power`（挖掘能力），`ore::` 表给 `hardness`（硬度）与 `drop`（挖出来是哪条掉落物）。
  **周期 = hardness / dig_power**；到点就往四个方向轮流丢一个掉落物实体，一格远（§1.25 的掉落物，所以能拖）。
  这两件事都在**建层时**定下来：层手里同时有注册表（名字 → id）与定义（设计者的数字），于是"脚下没矿"
  "矿没说自己多硬""矿没说自己掉什么""钻头没说自己多能挖"都是**建层时就说出来的拒绝**，而不是一台永远
  默默不动的机器。一帧比一个周期长时，它按这一帧覆盖的时间**丢出相应个数**（§1.13 的节奏规则：
  一次卡顿不改变矿场产出什么）。
  实测（夹具层 24×16、3 个瓦片层、一条 hardness 2.0 的矿脉、一台 dig_power 1.0 的钻头）：
  `world: the drill 'rig' at 18,3 mines ore 'vein' (hardness 2.00 / power 1.00 = 2.00s per drop of 'chunk')`，
  跑起来之后钻头四周躺着它丢出来的掉落物（截图见交付状态（十））。
  **矿物不会被挖完**：一条矿脉有多少、挖完之后怎么办是设计者的（§7.3/§7.10）——引擎现在只按时间出料。
  `--layer-drills 1` 是它的调试填充：把 `drill::` 的每一条放在一个**有矿**的格子上。
* `[已实现]` **仓库**（§1.27）：`mine::types::Warehouse`（`types/warehouse.h`）是**场景地块**（`SceneTile`：
  不跑、不自动更新——它不是"会跑的功能地块"，而是**有人对它做什么的时候才发生什么**）。它由三个**子对象**组成，
  每个都是一件能单独用的东西：
  * `container`（`types/container.h`）：容量、里面有什么、按到达顺序列出；`add` / `take` **返回实际收下/给出
    多少**（满了就是 0，快满了就给能放下的那些），所以别的代码——机器、需求、存档、模组——可以直接跟它打交道；
  * `draginto`（`types/drag_into.h`）：接收拖过来的掉落物，**要么整件收下、要么什么都不变**（半件进一个满箱子
    是在撒谎）；
  * `click`（`types/click.h`）：接收点击——**点在它身上**就展开/收起面板，**点在别处**就收起（只有一个指针，
    所以只有一件东西是选中的）。
  数据侧 `warehouse::` 表读一个字段：`capacity`（本体自己的那一个是 §1.28 的 `warehouse:: stone::`，
  容量 100）。拖动松手时，掉落物**落在哪一格**就找那一格上的仓库
  （从最高瓦片层往下找，与画面上看到的一致）：进得去就进容器、地上那个随即消失（`PointerDrag::end()` 返回
  `Stored` / `Refused` / `Left`，HUD 把结果说出来——满了要在**错误色**里说）；点击则在地块**右下角**画出
  里面的东西，每一行是 **[贴图][本地化名称][数量]**（§1.28），标题是仓库自己的本地化名称
  （`STONE WAREHOUSE   1 / 100`、`石头仓库   1 / 100`），没写名字的内容就显示它的 id。实测（夹具层 20×12）：
  把掉落物从 (642,372) 拖到仓库 (375,482) → HUD `STORED drop #1 chunk`、地上那件的像素**全部消失**、容器里 1 件；
  再点一下仓库 → 面板出现在它的右下角（截图见交付状态（十一））。
* `[已实现]` **只有被进入的那一层在内存里**：`MineWorld::enter(层号)` 现建现用，换层就把上一层放掉；
  生成器只看得到 `(seed, 层号)`，所以**再进来一次拿回的是同一个矿场**（单测里两次生成的文本逐字节相同）。
  层与层之间的通道、解锁条件仍然等设计者（§7）。

---

## 5. 需求与提交（工程约束）

* `[M1]` 需求的数据结构：目标（物品/产物 id）+ 数量 + 提交方式 + 可选修饰（字段待定）。
  id 一律是**数据里的字符串/整数标识**，代码不解释其含义。
* `[M1]` **提交方式由设计者定义**。实现提供"可配置提交渠道"抽象：每种渠道声明
  * 接受哪些物品（过滤器）、
  * 如何接收（手动放入 / 由物流送入 / 由设施产出直接计入）、
  * 计数与扣除规则（累计、是否允许混入其它物品、是否要求连续供给）。
  具体有哪几种渠道、各自的规则，等设计者给出后再落地。
* `[M3]` 完成判定：渠道缓冲区内目标物品数量达到需求数量 → 扣除 → 需求标记完成；
  同一层的需求全部完成 → 解锁下一层。
* `[M3]` 需求状态（未开始 / 进行中 / 已完成 / 失败）必须出现在 HUD 与终端面板上。

---

## 6. 内容注册与存档 id 策略（工程约束）

内容由设计者以数据形式提供，且会随版本变化（增删、换序）。因此：

* **内容按名字注册**，运行时使用**数字 id**：每种 `ContentKind`（item / structure / machine /
  recipe / layer / channel / floor / ore）独立编号，从 1 开始，按注册顺序分配，保持紧凑（可存 varint）。
  kind 列表是工程定义而非内容；设计者引入新类别时**追加**它（§1.16 的地板、§1.19 的矿物都是这样来的），
  旧的存档表里没有这一类，读出来就是"这一类一条内容都没有"，不是读不懂。
* **存档只存数字 id**，并且**每份存档自带一张 name→id 表**（`ContentTable`，含 magic 与版本号）。
  只存数字是错的：版本一变，旧档里的 id 7 会被静默解释成另一个东西。
* **读档时按名字翻译**：`ContentRemap::build(存档表, 当前注册表)` 生成"存档 id → 当前 id"的
  双向映射。当前版本已不存在的内容进入 `missing()` 被**报告**，对应的 id 翻译成 0，
  由调用方决定这份存档还能不能继续（而不是悄悄复用数字）。
* **编码确定性**：同样的注册顺序 ⇒ 逐字节相同的表；不同顺序 ⇒ 不同的表（这正是表必须随存档走
  的原因）。同一份内容数据在客户端与服务端注册出的 id 完全一致，联机才可能对得上。
* **表编码**：magic + version + 逐 kind 的条目（id varint + name 字符串）。解码拒绝错误 magic、
  版本不符、截断、重复 id、重复名字、零 id、空名字、超长名字、尾随字节——读不懂就拒绝，
  绝不猜测。
* `[已实现]` `mine_core/registry.h`：`ContentRegistry`、`ContentTable`、`ContentRemap`；
  单测 `test_registry`（10 用例 / 128 断言，纯 CPU）。
* `[已实现]` **内容数据用 `.ecfg` 文件**（格式见仓库根的 `example.ecfg`，读取器 `t2d/core/ecfg.h`）。
  文件里以 kind 名（item / structure / …）开表，表内每个键就是一个内容名，键下面的字段由设计者
  定义、引擎不解释：
  ```
  item::
      <名称>::
          <设计者的字段>
  ```
  `mine_core/content_loader.h` 负责把名字灌进注册表；非 kind 的表会被**报告**而不是忽略（防拼写
  错误）。单测 `test_content_loader` 走通"配置文件 → 注册表 → 存档表 → 用变化后的注册表重新加载"。

### 内容的交付方式：纯 ecfg 内容包与模组包

内容不必编译进本体，有两种外部形式（`docs/MODS.md`），加载顺序固定为**本体内容 → 内容包 → 模组包**，
三者进同一个注册表，id 按注册顺序分配：

* **纯 ecfg 内容包**：**一个包就是一个目录**——若干 `.ecfg` 内容文件 + 它们的资源，可选一个
  `pack.ecfg`（顶层键 id / name / version / requires，与模组的 `mod.ecfg` 同一套）。没有清单、没有
  文件列表、没有代码。`--packs <dir>` 给一个目录：它本身是包就用它，否则它里面的每个包目录都是包；
  包内部按路径排序，包之间按目录名再按 `requires` 调整。**散落的 `.ecfg` 文件会被报告**（包是目录）。
* **不写参数时游戏自己找**（§1 之外的一条已确认需求）：`packs/` 目录**在可执行文件旁边**，
  把内容包与模组包丢进去就能跑，与启动时的工作目录无关；工作目录下的 `packs/` 是第二顺位（开发工作区）。
  同一个目录里 `*.ecfg` 是内容包、带 `mod.ecfg` 的子目录是模组包，**模组包目录不会被当成内容包扫描**
  （否则同一个名字会被注册两次）。两条都是缺省：目录不存在不报错，显式写出来的路径不存在会报错。
  细节见 `docs/MODS.md` §0。
* **模组包**：目录 + 清单 + 可选共享库，用于需要"跑点什么"的内容。

* 包 = 目录 + `mod.ecfg` 清单 + 若干内容文件 + 可选的共享库。清单里出现未知的键、缺 id、依赖缺失或
  成环、内容文件语法错、原生库缺失/ABI 不符/`on_load` 拒绝——一律**报告并跳过该包**。
* 三者进入**同一个注册表**，**本体内容先注册**：本体的 id 因此保持稳定，内容包与模组只能往后追加。
  同名内容**报冲突而不合并**（谁先注册谁保留，冲突记进报告）；内容包重定义本体内容时，本体赢。
* 原生模组编译时只需要 `mine/mod_api.h`（及其引用的类型头），**不链接本体的任何库**；跨过 ABI 的只有
  纯数据与函数指针，接口按"只追加 + `struct_size` + 版本号"的方式演进。
* `[已实现]` 单测 `test_module`（5 用例 / 33 断言）、`test_mod_package`（9 用例 / 104 断言）与
  `test_content_pack`（13 用例 / 198 断言，覆盖包头错误、重复 id、依赖缺失与成环、语法错、重定义本体内容、
  三来源顺序与重载一致性、本体内容自带贴图、引擎字段写错被报告），示例在 `games/mine/tests/{packs,mods}/`。

## 7. 需要设计者提供的内容清单（本清单就是"内容接口"）

按建议顺序给出，我按收到一项落地一项：

| # | 内容 | 我需要什么 | 影响的模块 |
|---|---|---|---|
| 1 | **游戏标题与命名** | 标题、模块/可执行文件最终名 | 全局、开始界面 |
| 2 | **资源与物品表** | 有哪些资源/产物、id 与**显示名**（界面上的名字写在字符串表里：`content.name.<种类>.<名字>` / `content.name.<名字>`，见 `docs/TEXT.md` 与 §1.28）、哪些属于"原料"哪些属于"产物"。**格式已落地**：`item::` 表 + 物品类（`mine::types::Item`）与它的定义器，引擎读 `image`（§1.22）。**第一件已经给了**（§1.23）：`item:: stone::`，贴图 `art/item_stone.png`。**掉落物的机制也落地了**（§1.25）：`drop::` 表 + 能被指针拖动的掉落物类——等的只是其余物品、哪些是原料哪些是产物、以及**什么东西会掉出什么** | 数据层、背包、需求 |
| 3 | **分层规则** | 每层生成哪些资源（按深度？按层号表？随机？）、储量规则；以及**一张图分几个瓦片层、每层放什么**（引擎支持 1..32 个瓦片层，含义完全由数据决定：哪层是地面、哪层放结构、哪层挡路）。**格式已落地**：`layer::` 的 `size::`（多大、几个瓦片层）、`floor::`（地板创建器）与 `scatter::`（散点生成器：最小/最大数量、平均密度、地板限制）——等的只是规则本身。**第一层已经给了**（§1.21）：100×100、2 个瓦片层、地板泥地、石头 20–35；等的只是其余层 | 生成器、地图 |
| 4 | **结构表** | 有哪些结构、每层生成什么、是否阻挡/危险。**矿物已经是自己的一类**（`ore::`，一格一块，散点生成器撒的就是它）——等的只是有哪些矿、在哪几层、多密。**第一块已经给了**（§1.21）：`ore:: stone::`，贴图 `art/ore_stone.png`。**矿也能说自己多硬、挖出来掉什么**（§1.26 的 `hardness` / `drop`）——等的只是这些数字 | 生成器、碰撞、渲染 |
| 5 | **需求的具体形式** | 提交方式有哪几种及各自规则；是否有数量曲线/修饰（限时、纯度…） | 需求系统 |
| 6 | **加工/配方链** | 配方（输入→输出）、耗时、是否需要设施 | 物流与加工 |
| 7 | **自动化要素清单** | 有哪些建筑/设备、物流形式（传送带？管道？机械臂？）、是否需要能源。**会动的东西的机制已落地**（§1.24）：实体类、四叉树、节奏都在——等的只是有哪些东西在动、动起来做什么。**第一台机器也落地了**（§1.26）：钻头会按"矿的硬度 ÷ 自己的能力"出料，丢出那条矿对应的掉落物。**第一个"存放"的东西也落地了**（§1.27）：仓库是场景地块，容器 + 拖入 + 点击看内容三件都在——等的只是还有哪些设备、物流怎么走 | 物流系统 |
| 8 | **故事模式流程** | 层数、每层的目标与顺序、是否有剧情文本。**层的存在与顺序已落地**：`layer::` 的书写顺序就是矿场顺序——等的只是层数与每层的目标。**第 1 层已经给了**（§1.21），所以故事现在有 1 层 | 数据（故事表） |
| 9 | **无尽模式生成规则** | 难度曲线、每层需求数量与数量级、随深度变化的东西 | 生成器 |
| 10 | **数值范围** | 层地图尺寸、数量级、期望的完成时长。**尺寸字段已落地**（`size:: width/height/tile_layers`，1..4096 / 1..32）——等的只是具体数字。**第一组已经给了**（§1.21）：100×100、石头 20–35 | 全局调参 |
| 11 | **联机形态** | 是否支持、人数、协作/竞争、断线处理 | 会话层 |
| 12 | **界面语言** | 是否需要中文界面（当前内置位图字体只有 ASCII 大写，中文需要换字体/字形表） | 界面 |
| 13 | ~~**多边形风格的图片规则**~~ **已确认**（§1.18）：一块内容一张图、不进大图集、尺寸随意（一格 128/256 像素）、官方内容蛇形命名 | **仍待补**：配色表、是否描边/渐变/半透明、动画帧、一个结构跨格怎么办、每个瓦片层用哪些图片 | 渲染、数据 |
| 14 | **指针动作清单** | 没有角色之后，玩家用指针能做哪些动作（选择、框选、放置、取放、下达、取消…），各自的鼠标键/键位，是否需要快捷键栏与"当前工具"概念。**前两个动作已经给了**：按住拖动物体（§1.25）、双击选中带容器的地块（§1.31） | 交互、输入 |

在收到 2/3/4/5 之前，任何层/资源/结构/需求的具体内容都不会被写进代码或数据文件——**设计者给一项，落地一项**
（§1.21 就是给的第一项：故事的第一层与石头）。

---

## 8. 里程碑（工程交付，与内容解耦）

| 里程碑 | 工程内容 | 验收（可执行） |
|---|---|---|
| **M1（本次）** | 本文档 + **开始界面** + 会话壳 | 菜单可键控操作并进入会话界面；菜单逻辑单测全绿；两个界面各有离屏截图 |
| **M2 前置（本次）** | **单层沙盒**（内容调试工具）+ 布局往返 | 空注册表时网格为空且明说；id 整体位移后旧布局仍按名字对上；内容消失被报告而非重映射；纯 CPU 单测 |
| M2 | 俯视模拟层（移动/碰撞）+ 层数据加载 + 单层渲染（内容未定时能加载"空层"跑通） | 俯视移动与碰撞单测；同一 `(seed, 层号)` 两次生成结果一致；能进入某层并渲染出来 |
| M3 | 需求系统 + 提交渠道抽象 + 层推进 + 物流骨架（按设计者给出的清单实现具体要素） | 需求完成判定单测；"提交→完成→解锁下一层"端到端；确定性物流哈希测试 |
| M4 | 接入设计者内容数据（故事表 + 无尽规则）+ 存档 + 联机回归 | 故事流程可通关脚本；存档往返测试；双客户端 KCP 同层同需求状态 |

### M1 交付状态（已落地）

* 本文档：`tile2d/docs/GAME_DESIGN.md`。
* 开始界面：`mine_game`（`tile2d/games/mine`），世界类型 / 种子 / 单机·主持·加入 / 退出，
  键控 + 会话界面回退。
* 纯逻辑：`mine_core`（会话配置 + 菜单模型 + 内容注册表 / 每存档 id 表），无 Ore 依赖。
* 测试：`test_mine_menu`（11 用例 / 168 断言）、`test_registry`（10 用例 / 129 断言），
  毫秒级，已进入 Tile2D 的 ctest 套件。
* 截图（真机 GPU，Intel Arc Pro 130T/140T；离屏渲染，尺寸取窗口标称的 2133×1200）：

  ![开始界面](../games/mine/docs/images/start_screen.png)

  ![会话界面](../games/mine/docs/images/session_screen.png)

* 代码中**没有**任何预设内容：无资源枚举、无结构枚举、无配方、无建筑清单。

### M2 前置交付状态（已落地）：单层沙盒

内容还没到位，但"看不见数据的效果"会拖慢设计者。所以先做**单层沙盒**：只渲染一层、没有需求与推进，
面板列出数据注册出的内容与 id，改完文件按 F5 重载，已放置的格子按名字重新定位。**它不是第三种玩法
模式**，是开发工具（完整说明见 `docs/SANDBOX.md`）。

* 纯逻辑：`mine_core/sandbox.h`（网格 / 内容面板 / 光标 / 相机 / 按名字重载 / 布局序列化 / 文字导出），
  无 Ore 依赖；单测 `test_sandbox`（28 用例 / 716 断言，毫秒级）。
* 界面：`mine_app` 的第三个界面（网格 + 内容面板 + 状态栏），键鼠操作，`--world sandbox`。
* 命令行：`--content`（可重复）、`--grid WxH`、`--fill none|bands|scatter`、`--layout`、
  `--save-layout`、`--dump-layer`。
* 真机验证（同一份布局，数据文件换版本；命令见下，数字都是当前构建跑出来的）：

  | 运行 | 数据文件 | 结果 |
  |---|---|---|
  | A | v1（6 项） | `--fill scatter --seed 1`：散布 **241 格**并存盘 |
  | B | v2（在 structure 表最前面插一项，id 全部 +1） | 读入 A 的布局：**241 格 / 0 缺失**，坐标、kind、名字与 A 完全一致（**105 个格子的 id 变了**） |
  | C | v3（删掉 `placeholder_ore`） | 读入同一布局：**207 格 / 34 缺失**，缺失格子保留名字、id 为 0，没有一格拿到新数字 |
  | D | 三个瓦片层，v1 散布 **687 格** | 读入 v2 的布局：**687 格 / 0 缺失**（**285 个格子的 id 变了**）；读入 v3 的布局：**592 格 / 95 缺失** |

  改文件再按 F5 的那条路（`SandboxReloadReport`）同样量过：v1 画完之后把文件换成 v2，一层时
  **105 格 id 移动**、三层时 **285 格**，`0 丢失`——"按名字重定位"不是说法，是数字。

  复现（在 `tile2d/` 下）：
  ```
  # A：散布并存盘
  mine_game --world sandbox --start --content games/mine/tests/data/placeholder_content \
      --fill scatter --seed 1 --save-layout /tmp/a.bin
  # B / C：用变化后的内容包读回同一份布局
  mine_game --world sandbox --start --content games/mine/tests/data/placeholder_content_v2 --layout /tmp/a.bin
  mine_game --world sandbox --start --content games/mine/tests/data/placeholder_content_v3 --layout /tmp/a.bin
  # D：三个瓦片层
  mine_game --world sandbox --start --content games/mine/tests/data/placeholder_content \
      --tile-layers 3 --layer 1 --fill-layer all --fill scatter --seed 1 --save-layout /tmp/layers.bin
  ```

* 顺带修掉一个框架 bug：`SpriteBatch::draw_rect` 用一个 0.001 宽的 uv 区间采样**单个**白色像素，
  线性过滤下四角会采到它的透明邻居，于是每个矩形都是渐变（面板、高亮行、沙盒格子全都受影响；内置位图
  字体图集有整格白色，所以一直没暴露）。现在采样退化为一个点，并新增离屏回归测试。

* 截图（真机）：

  空网格（本体内容照样加载，面板里是游戏自己带的泥地与石头；不填充就什么都不画）：

  ![空网格](../games/mine/docs/images/sandbox_empty.png)

  ![内容面板与 bands](../games/mine/docs/images/sandbox_en.png)

  ![散布 + 简体界面](../games/mine/docs/images/sandbox_zh_hans.png)

  ![繁體界面](../games/mine/docs/images/sandbox_zh_hant.png)

  ![内容被删掉：34 格标为缺失](../games/mine/docs/images/sandbox_missing.png)

### M2 前置交付状态（二）：大图与相机（已落地）

玩法要在几百格见方的图上跑，而沙盒当时每格存一个名字（一个 `std::string` 加一次堆分配），一屏还要把可见格子
全部按格子画一遍。这一轮把两件事都换成能撑住大图的做法，并且都用真机数字验证：

* **相机进框架**：`t2d/core/camera2d.h`——视口、世界中心、缩放（像素/世界单位，格子游戏即像素/格）、
  `screen_of`/`world_of`（互为精确逆）、`zoom_at`（指针下的世界点不动）、`fit`（带边距框住一张图）、
  `clamp_to`（有界视角）、`visible_cells`（视口覆盖的半开格子范围，即剔除范围）。纯数学，无 GPU、无窗口。
  沙盒的相机整体换成它，行为不变（原有相机测试一条不改地通过），单测 `test_camera2d`（7 用例 / 1986 断言）。
* **地图格打包**：`mine::ContentGrid`——每格 32 位（20 位 id + 4 位 kind + 1 位“内容已消失”），
  按层惰性分配（没写过的层零占用），已放置计数 O(1)。格子不再存名字：名字来自注册表与每份存档自带的
  name→id 表（§6），所以重载仍然是“按名字重定位”，而且**消失的内容保留它的 id 并标记为缺失**，
  内容回来时能被名字修好。单测 `test_content_grid`（5 用例 / 105 断言）。
* **绘制与预算**：沙盒只走 `visible_cells()`；当可见格子数 × 层数超过四边形预算时，按“每 N 格一个四边形”
  采样绘制（`draw_step_for()`，N 由预算开方得出），低缩放下网格线与标签自动关闭。
* **框架修的两处**：退出顺序改为“先 `wait_idle()` 再 `on_shutdown()`”（此前无 `--screenshot` 的无头运行
  100% 触发 `VK_ERROR_DEVICE_LOST`）；`AppConfig::upload_segment_size` 让应用能给每帧动态数据留够空间
  （ring 段给不出空间时 sprite batch 会整批丢弃，屏幕全空）。

真机数字（Intel Arc Pro 130T/140T，debug 构建，离屏 1280×720，`--fill scatter --fill-layer all`）：

| 地图 | 格子数 | 存储 | 每帧 | 峰值 RSS |
|---|---|---|---|---|
| 40×24 × 1 层 | 960 | 3 KiB | ~10 ms | 108.9 MB |
| 512×512 × 4 层 | 1.05M | 4096 KiB | ~11 ms | 108.9 MB |
| 1024×1024 × 8 层 | 8.4M | 32768 KiB | ~12 ms | 125.0 MB |

同一组运行在改造前是：512×512×4 用 134.5 MB / 2.25 s（20 帧），1024×1024×8 用 414.6 MB / 5.30 s——
存储从每格一个名字降到每格 4 字节，帧成本从“随地图面积”变成“随屏幕”。

截图（512×512 × 4 层，同一份散布数据）：整图入框（0.99 像素/格，按块采样）与放大到 20 像素/格：

  ![整张 512x512 地图](../games/mine/docs/images/sandbox_bigmap_en.png)

  ![放大到 20 像素/格](../games/mine/docs/images/sandbox_bigmap_zoom_en.png)

### M2 交付状态（一）：世界（已落地）

里程碑 M2 要的是"进入某层并渲染出来"。这一轮交付的是**世界**：层、地块、两条推进路径、查询，
以及游戏自己的世界视图。**内容仍然由设计者给**——层里放什么（§7.3、§7.4）当时还没有，
所以生成器什么都不放，而"空层"是可用的：能进、能走、能查、能画。
（故事模式读设计者数据的层规则在**下面（二）**落地：`layer::` 的 `size::` 与 `floor::`。）

* **纯逻辑**：`mine/world.h`（`MineLayer` / `MineWorld` / `LayerSpec` / `LayerGenerator` /
  两个调试生成器），无 Ore 依赖，专用服务器将来直接用同一份。单测 `test_world`（**12 用例 / 130 断言**，
  毫秒级）：占地的每一格、同层重叠被拒、注册表里没有的内容被拒并说明、内容没有定义时仍然是一个地块、
  **同一 `(seed, 层号)` 两次生成逐字节相同**（`dump_text` 对比）、另一层是另一张图、
  只有"会跑的"进 tick 列表、刷新只为脏的付钱、块索引里跨块的 3×3 只被访问一次、
  掩码碰撞（含图外算挡路）、空层照常工作。
* **引擎会读的字段仍然只有两个**（§1.15）：`image` 与 `random_reverse`。管线本来就会读一遍好把
  写错的字段当场报出来，现在**把读到的定义留下来**（`ContentDefinitions`），建层时直接用——
  于是"这块内容能不能掉头"是从数据来的，不是代码里的开关。
* **界面**：世界视图（会话界面按 **Enter**，或 `--world-view 1`）——进入矿场的一层，按游戏的方式画：
  所有瓦片层自下而上、**每个地块画满自己的占地**（3×3 是一个图元）、`mirrored` 左右翻转、
  没有网格线与标签；输入只有相机与指针；底部两行 HUD 说出这一层、指针指着哪个地块（含占地与是否翻转）、
  以及两条推进路径这一帧做了什么。`[ ]` 换层、`C` 复位、`F5` 重载内容并重建这一层、
  `F6` 内容列表、`Esc` 回会话界面。
* **调试填充**：`--layer-fill bands|scatter` 不点名任何内容，只把注册表里的东西铺出来——
  与沙盒的 `--fill` 同一条约定（"注册表长什么样"的视图，不是矿场的规则）。
  没有它时进的是**空层**，而空层在屏幕上明说自己是空的。

真机数字（Intel Arc Pro 130T/140T，debug 构建，离屏 1280×720）：

| 运行 | 层 | 结果 |
|---|---|---|
| `--world endless --world-view 1 --grid 40x24` | 空层 | 0 地块，0 格，屏幕中央写明"这一层没有放置任何内容"（无尽模式还没有规则，§7.9） |
| `--layer-fill scatter --grid 64x40 --packs games/mine/tests/packs` | 一层 | **661 地块 / 131 运行中 / 69 翻转**，7 个绘制批次 |
| 同上，只有本体内容（泥地与石头），`--view 20,12,48` | 一层 | **661 地块 / 178 翻转**（27%），放大后能直接看出左右翻转的成对地板块与单格的石头 |

截图（真机）：

  ![空层：世界视图说自己没有内容](../games/mine/docs/images/world_empty_en.png)

  ![从注册表铺出来的一层：地块、贴图与 HUD](../games/mine/docs/images/world_scatter_en.png)

  ![放大：泥地地块一半左右翻转，石头是单格的](../games/mine/docs/images/world_mirror_en.png)

  ![走上一层（[ ]），同一个种子、不同的图](../games/mine/docs/images/world_layer1_en.png)

  ![世界视图，简体界面](../games/mine/docs/images/world_zh_hans.png)

* 顺带修掉一个**真机才能发现的 bug**：F5 重载内容时，`load_content_images()` 会销毁上一批贴图纹理，
  而上一帧可能还在 GPU 上读它——**在用的纹理被销毁 = 设备丢失**。复现（两版都会崩）：
  跑起沙盒 → 换掉磁盘上的内容文件 → 按 F5 → 退出，得到
  `sync.cpp:72: result failed: VK_ERROR_DEVICE_LOST`（退出码 134）。修法是重载前先把 GPU 停下来
  （`renderer().wait_idle()`，只在真的有纹理要换时调用）：同一串命令现在是
  `RELOAD: 10 CONTENT   105 CELLS REMAPPED   0 LOST`，干净退出。重载是少见而刻意的动作（F5），
  一帧的延迟换设备不被打坏，值。

### M2 交付状态（二）：故事模式的层规则（已落地）

设计者的要求（原话）："添加一个故事模式层 ecfg 创建器，初次进入某个层时按照 ecfg 内的生成规则生成层，
首先需要添加大小设定和地板创建器，先添加一个 full_flash 字段，意为将所有地板设置为给定的地板类型。"

* **数据**：`layer::` 下一个条目一层，**书写顺序 = 矿场顺序**（与注册表发号同序：第 n 层的内容 id 是
  n+1）。`size::`（`width` / `height` 1..4096、`tile_layers` 1..32）与 `floor::`（`layer` +
  `full_flash:"<地板名>"`）是引擎读的两张表；条目下其余字段是设计者的（`name`、`resources`、
  以后的 `structures` / `demands`），引擎不解释——和别的内容条目同一条界线。见 `docs/MODS.md` §0。
* **引擎**：`mine/layer_rules.h`——`read_layer_rule()` / `layer_rules()` / `LayerRules`
  （同名先声明者保留，与注册表同一条规则）与 `story_layer_generator(rules, 世界形状)`。
  层规则由内容管线从**本体、内容包、模组包**三处一起读（与 `image` / `random_reverse` 同一条路），
  所以模组加一层和本体加一层没有区别。故事模式的生成器**不看种子**（预设就是每个世界都一样），
  进层时现建现用（§4）。
* **拒绝而不是猜**：`size:[40,24]`（数组）、`widht:40`（拼错）、`width:0`、`tile_layers:33`、
  `full_flash:3`（不是字符串）、`full_flash:""`、`floor:: layer:1` 而这一层只有 1 个瓦片层——
  全部**带文件名报告**，该层不进故事，同一个包的其它内容照常加载（列表上显示 PARTIAL）。
  地板名注册表里没有时**层照建**：每个格子被拒一次，但报告**只留一条原因**并计数
  （实测 16×12：`192 placement(s) refused in all, 1 reason(s) listed above`），画面中央写明原因。
* **画面**：一层是空的时，中间说明**为什么**——先是构建拒绝的原因（数据点了不存在的内容），
  再是"故事数据没有描述第 N 层"，最后才是调试填充的提示。
* **验证**：`test_layer_rules` **14 用例 / 330 断言**（读取器的每一条拒绝、故事顺序、尺寸覆盖世界形状、
  铺满每个格子、指定瓦片层、地板名缺失、后一条规则覆盖前一条、以及包 → 管线 → 世界端到端）。
  Tile2D 套件 25 → **26 个测试**（debug / release / asan / tsan 26/26、no-renderer 11/11、
  server-only 26/26）。真机（无头，1280×720）实测：
  `content: ... 2 story layer(s), 0 error(s)`、
  `world: layer 0 is 48x32 with 2 tile layer(s): 1536 plot(s), 0 ticking, 769 mirrored, 1536 cell(s)`。
  `--world story` 在没有层数据时仍然是空层 + 一句说明，所以**这次没有往本体内容里加任何东西**：
  层是设计者的数据（§7.3、§7.8、§7.10 还在等）。（**后来设计者给了内容**：第一层 100×100、石头 20–35，
  见 §1.21 与「M2 交付状态（五）」。）

![故事模式的第一层：100×100 的泥地，散点撒上去的 20 块石头](../games/mine/docs/images/world_story_en.png)
![故事数据没有描述这一层](../games/mine/docs/images/world_story_none_en.png)
![地板名没注册：层照建，原因写在画面上](../games/mine/docs/images/world_story_bad_floor_en.png)

### M2 交付状态（三）：矿物与散点生成器（已落地）

设计者的要求（§1.19 的原话）："添加一个 single_ore（单矿物）类继承场景地块，层创建器添加散点生成器，
以散点形式在指定 tile 层放置指定物体，包含最小生成数量，最大生成数量，平均密度，地板限制等属性。"

* **`SingleOre`**（`mine/types/single_ore.h`）：继承 `SceneTile`，只多一个 `is_ore()` 标记——和地板
  同一个形状的问题（"这里有没有东西可以挖"），所以调用方不用知道任何一块矿物的名字。**一格一块**：
  散点一格放一个，于是"哪一格有矿"和"哪块地块是那个矿"是同一个问题。它的类别是**新追加的
  `ContentKind::Ore`**（`ore::` 表）：追加不动旧值，而旧的存档表里没有这一段——
  `ContentTable::deserialize` 现在接受**更少的类别段**（那几类读出来就是空），多于本版本知道的类别仍然拒绝。
* **散点生成器**（`layer::` 的 `scatter::`，`mine/layer_rules.h`）：一个条目一个生成器，属性就是你要的
  那四个——`min` / `max`（最小/最大生成数量）、`density`（平均密度）、`floor`（地板限制），
  外加 `kind` / `content`（撒什么）与 `layer`（撒在哪个瓦片层）。
  * **可用格子** = 在图内 + 这一层还没有东西 + 满足地板限制；创建器**地板先铺、散点后撒**，所以
    "这一层已经有东西"包括地板，两个散点撒在同一层也不会互相压（后撒的避开先撒的）。
  * **数量**：每个可用格子以 `density` 为概率被选中（期望 `density × 可用格子数`），再夹到
    `[min, max]`，最后夹到可用格子数——**可用格子不够时地图赢**（限制是规则、最小值是愿望），
    差多少**说出来**：`LayerSpec::problems` 是这一轮新加的一条报告通道，生成器说得出它做不到什么，
    建层报告带着它，画面与日志都看得见。
  * **位置**：来自这一层的骰子（`layer_seed(种子, 层号)`）——数量由规则定、位置由骰子定。
  * 读不懂的字段**在读文件时就拒绝**：`kind` 不是类别、`kind:"item"`（不占格子）、没有 `density`、
    `density:5`、`min` > `max`、`floor` 写在没有地板创建器的层上、`layer` 超出这一层的瓦片层数。
* **顺手修掉一个只有真机截图才看得见的 bug**：世界视图原来把"没有贴图的内容"画在所有贴图**之前**，
  于是上一层没有图的矿被下一层地板的贴图盖住——撒了 13 块矿，画面上一块也看不见。现在**一层一层画**：
  每一层先画没有图的地块（名字派生的调试颜色）、再画这一层的贴图。同一趟还修掉另一件：HUD 与指针原来
  画在图层**之前**，放大到 48 像素/格时贴图会盖住状态栏（旧截图里就有）。现在是"底 → 层 → 界面"三趟
  （`draw_world_screen` / `draw_world_layer` / `draw_world_overlay`）。
* **验证**：`test_mine_types` 13 → **14 用例 / 187 断言**（`SingleOre` 是场景地块、两个标记互不冒充、
  `make_tile` 按类别造类、`item:: ore::` 是物品不是矿物）；`test_layer_rules` 14 → **22 用例 /
  712 断言**（散点的每一条拒绝、数量公式的三种情形、地板限制、两层不互相压、同种子同布局、超出瓦片层数
  说出来）。Tile2D 套件仍是 **26 个测试**（debug / release / asan / tsan / server-only 26/26、
  no-renderer 11/11）。真机（无头 1280×720，故事测试替身）：
  `world: layer 0 is 48x32 with 2 tile layer(s): 1549 plot(s)` = 1536 个地板 + **13 块矿**
  （`density:0.01`，min 6 / max 40）；放大到 48 像素/格时地板与矿各画各的、状态栏在最上面。
* **没有往本体内容里加任何东西**：仓库里唯一的矿物与散点数据仍是测试替身
  `games/mine/tests/data/story_content/`（本体 0 条层规则、0 条矿物，`test_content_pack` 钉住）。
  （**后来变了**：本体现在有 1 条层规则与 1 块矿物，`test_content_pack` 钉的正是它们，见（五）。）

### M2 交付状态（四）：左上角的层数（已落地）

设计者的要求（§1.20 的原话）："正式游戏中需要在左上角显示当前层数，格式为层1/层2"。

* **显示的就是这个格式**：`world.depth:"层{}/{}"`（英文 `LAYER {}/{}`、繁体 `層{}/{}`），
  **从 1 开始数**——玩家数的第一层是第 1 层，而引擎与 `--mine-layer` 数的是第 0 层，两套编号各自服务
  一个读者：左上角给玩家，底部那行给看日志的人。
* **斜杠后面是什么**：故事描述的层数（`LayerRules::size()`）。**没有总数的时候不编一个**：
  走到故事之外，或者无尽模式（层规则未定，§7.9），只写当前层（`world.depth.endless:"层{}"`）——
  一条"HUD 说 6/3"的规则比不显示总数更难解释。这条判断是纯逻辑，`layer_depth(规则, 层号)` 一个函数
  （`mine/layer_rules.h`），所以它测得到。
* **画在图层之上**：与底部状态栏同一条规则（M2.6 修的那条）——地图不能把玩家自己的状态画掉；
  它有自己的小面板，压在贴图上也能读。
* **验证**：`test_layer_rules` 22 → **23 用例 / 725 断言**（从 1 开始、故事内给总数、故事外不给、
  无尽不给、负数层号读成第一层）；`test_text` 9 用例 / 339 → **343 断言**（三语言字符串表，新增的两条
  在两种中文里都在）。真机无头 1280×720：第一层是 `层1/2` / `LAYER 1/2`，按 `]` 走到第二层是
  `层2/2` / `LAYER 2/2`。世界视图的截图全部重出（左上角现在有这一行）。

![世界视图：左上角的层数（层1/1），底部是引擎的编号](../games/mine/docs/images/world_story_zh_hans.png)

### M2 交付状态（五）：故事模式的第一层与石头（已落地）

设计者的要求（§1.21 的原话）："设置故事模式第一层地图100*100,生成矿物石头，20-35个，贴图为给出图片"。

* **内容第一次进了本体包**：`content/layers.ecfg` 描述第一层，`content/ores.ecfg` 声明矿物，
  `content/art/ore_stone.png` 是设计者给的图（128×128；一格一张图、不进图集，§1.18）。层名 `entrance`，
  而 `layer::` 的**书写顺序就是挖下去的顺序**，所以它正是玩家看到的第 1 层。
* **写下来的数字**：`size::` 100×100 / 2 个瓦片层；`floor::` 用 `full_flash:"dirt"` 把每个格子铺成
  **本体自己的**泥地（layer 0）；`scatter:: stone::` 是散点生成器（`kind:"ore"`、`content:"stone"`、
  `layer:1`、`density:0.003`、`min:20`、`max:35`、`floor:"dirt"`）。
* **实测**（无头 1280×720）：`content: ... 3 registered, 2 plot definition(s), 0 item definition(s), 1 story layer(s), 0 error(s)`、
  `images: 2 loaded`、`world: layer 0 is 100x100 with 2 tile layer(s): 10020 plot(s), 0 ticking,
  4993 mirrored, 10020 cell(s)` = 10000 个地板 + **20 块石头**。密度 0.003 的期望是 30 块，这个种子
  （`layer_seed(1, 0)`）掷出 19，**min 把它抬到 20**——数量由规则定、位置由骰子定，20..35 是规则保证的。
  20 块的坐标实测：`71,20 25,36 72,71 59,33 2,17 32,75 73,12 60,7 69,79 11,4 61,61 54,35 22,67 83,1
  69,64 52,43 6,5 42,73 59,1 84,16`。
* **石头用的是设计者给的图，不是名字派生的调试色**：24 像素/格放大后，指针那一格的 HUD 写着
  `CELL 52,43   ore #1 stone   1x1 AT 52,43`（M2.16 起这一行显示本地化名称 `STONE`），格子里就是那张图；
  把 `image:` 注释掉再跑一次，同一格
  变成名字派生的绿色（实测两次渲染在那 20 格上像素不同）——贴图真的在画。
* **会话界面不再说"层内容尚未提供"**：故事描述了层就写 `STORY DATA: 1 LAYER(S)`（三语言），
  只有一层都没有时才保留那句话——一块屏幕不能对刚加载的数据说谎。下面两行（资源、结构、需求来自
  设计者的数据）两种情况都成立，留着。
* **测试替身让位**：仓库里那份故事夹具的层名改成 `fixture_shallow` / `fixture_deep`。本体现在有自己的
  第一层，而一个包加的是**层**，不是内容——夹具跟在它后面，成为第 2、3 层（`--packs
  games/mine/tests/data/story_content` 仍然是"一个包往故事里加层"的活例子）。
* **石头也是沙盒能画的内容**：`is_placeable_kind` 现在把 `ore` 也算作“占格子”的类别（此前只有
  structure / machine / floor）——`SingleOre` 就是占一格的场景地块，所以布局里存得下它、面板里选得中它、
  散点撒出来的石头也能直接铺出来看。这一条改动了**所有把它量进去的数字**：M2 前置那节的 A/B/C 表在
  本构建上重跑（207 格 / 34 缺失，一层 105、三层 285 个格子的 id 移动），世界视图的调试填充
  661 地块 / 131 运行中 / 69 翻转（原 661/160/88，绘制批次 5 → 7），沙盒、世界与会话界面的截图全部重出。
* **验证**：`test_layer_rules` 23 用例 / 725 → **797 断言**（本体第一层 100×100、石头在 20..35 之间、
  每一块都落在泥地上、id 是注册表里的 `stone`；夹具那两层照旧）；`test_content_pack` 13 用例 /
  198 → **215 断言**（本体包两张图、1 个地板、1 个矿物、1 层，字段逐个钉住）；`test_text` 9 用例 /
  343 → **345 断言**（新增 `session.story` 三语言）。套件仍是 **26 个测试**（release / debug / asan /
  tsan / server-only 26/26、no-renderer 11/11、Ore 13/13）。
* **截图重出**（真机无头 1280×720）：`world_story_en.png`（整层 100×100，石头就是那些灰点）、
  `world_story_zoom_en.png`（滚轮放大到 **60.83 像素/格**，石头贴图就在指针那一格，HUD 写着
  `CELL 52,43   ore #1 STONE   1x1 AT 52,43`——M2.16 起这个名字来自字符串表）、`world_story_zh_hans.png`（`层1/1`）、
  `world_story_none_en.png`（走到第 2 层：故事没描述它，左上角因此只写 `LAYER 2`，不给总数）。
### M2 交付状态（六）：物品类与 `item::` 定义器（已落地）

设计者的要求（§1.22 的原话）："添加物品类和物品ecfg注册器"。

* **物品类**（`mine::types::Item`，`types/item.h`）：**不在图上**的内容——机器产出、配方进出、需求点名、
  玩家携带的都是它。它没有地块、没有占地、没有层（"这个物品在哪一格"是**容器**的问题，而容器是设计者的
  数据，§7.10），所以它**不继承 `Tile`**：共用一个基类等于说两者是同一种东西，而地块有层与占地、物品两样
  都没有，一格能放地块、永远放不下物品。身份与地块同一套：**类别 + 注册表发出去的 id**，名字永远在注册表
  里（`Item::name(registry)`，内容没了就是 `#<id>`，与地块同一段文字）；`Item::valid(registry)` 答"它背后
  的内容还在不在"——重载把内容拿走后，物品保留自己的 id 并**说出来**，而不是悄悄变成占了这个数字的另一条
  内容。默认构造的是**空槽**：没有内容、没有贴图。
* **`item::` 定义器**（`types/item_definition.h`）：`read_item_definition()` 读一条、`item_definitions()`
  走一份 `.ecfg`、`make_item()` 把定义变成物品——与地块定义器（`types/tile_definition.h`）同一形状。
  引擎为物品读的字段只有一个：**`image`**（背包槽、配方、需求画的就是这张图）；`random_reverse` 是**地块**
  的字段（"这份内容画在地图上能不能掉头"），物品不在图上，所以写在那里的只是设计者字段，引擎不读也不报
  ——`docs/MODS.md` §0 的字段表据此改准了适用范围。表里写错 `image`（不是带引号的路径）**拒绝并说明**，
  与地块同一条规则；拿别的表（比如 `ore::`）的条目来读物品同样拒绝：条目写在哪个表里就是什么。
* **加载时读一遍并留下来**：`ContentDefinitions::find_item()` / `item_count()`，包与模组两条路都读
  （`content_pack.cpp` / `mod_package.cpp`），所以字段写错在**文件那里**就报，而不是等到有人要画它；
  启动那行现在报 `N plot definition(s), M item definition(s), ...`。查找刻意分成 `find_tile()` /
  `find_item()`：物品不是地块，按地块查它必须查不到，哪怕两者同名。
* **本体内容里一个物品都没有**：设计者还没说有哪些物品（§7.2），代码与数据都不编。这一条交付的是**机制**：
  `item::` 表从此有人读，读到的东西留得住、拿得到（`Item` 就是拿它的那一半）。
* **验证**：`test_mine_types` 14 用例 / 187 → **15 / 211 断言**（同一份文档里叫 `stone` 的地板与叫 `stone`
  的物品互不干扰；`image:7` 被拒；拿矿物的表读物品被拒；定义 → `Item` 的 id、名字、贴图、空槽、内容消失；
  物品不是地块）。`test_content_pack` 13 用例 / 198 → **14 / 231 断言**（一个包里的物品被注册、定义被留下、
  按地块查不到；坏 `image` 被报出来而名字照常注册）。套件仍是 **26 个测试**（release / debug / asan / tsan /
  server-only 26/26、no-renderer 11/11、Ore 13/13）。
* **表与公开面**：本体表 686 → **702 节 / 2190 → 2236 符号 / 8678 → 8735 重定位**（release，1.07 → 1.09 MiB；
  debug 5320 / 18154 / 23754 / 3.35 MiB），指纹不变（`bdcb9b070ab30e78`，头文件只增不改），启动仍然只有那一条
  `__EXCEPTIONS` 警告；`codetab build --api engine.api` 构建期查过，**越界 0 个**（向宿主索取的符号 161 → 160）。

### M2 交付状态（七）：第一件物品——石头（已落地）

设计者的要求（§1.23 的原话）："创建物品石头 id=stone"。

* **本体内容里第一次有了物品**：`content/items.ecfg` 声明 `item:: stone::`，`content/art/item_stone.png`
  是设计者给的图（64×64，**逐字节**拷进本体包，与 `ore_stone.png` 同一个做法）。本体包的文件按路径排序
  加载（floors → items → layers → ores），所以它注册成 **`item #1 stone`**。
* **同名不是冲突**：矿物 `stone` 与物品 `stone` 同时存在——注册表**按种类发号**（`find(kind, name)`），
  所以地图上那一格（`ore #1 stone`）与能被搬走的那个（`item #1 stone`）是两条互不干扰的内容。这正是
  `ContentDefinitions` 把查找拆成 `find_tile()` / `find_item()` 的原因：按地块查物品必须查不到。
* **实测**（真机无头 1280×720）：`content: 1 base pack(s) with 4 and 3 image(s), 0 pack(s) with 0 and 0
  image(s), 0 mod(s) with 0 -> 4 registered, 2 plot definition(s), 1 item definition(s), 1 story layer(s),
  0 error(s)`、`images: 3 loaded, one texture per content entry (largest 256 px)`——**物品的贴图与地块走同一
  条路**（`load_content_images()` 遍历每一个解析成功的图片，没有按类别分支），所以它有自己的那张纹理。
* **列表与会话界面跟着说了实话**：展开本体包那一行是 `floor #1 dirt` / `item #1 stone` /
  `layer #1 entrance` / `ore #1 stone`（标题行 `7 SOURCES  21 CONTENT  0 FAILED`）；会话界面
  `CONTENT 9 REGISTERED`、`PACKS 3 (5 CONTENT)`。**M2.16 重出这一屏**（名字改走本地化查找，加载的
  内容也只剩本体那一个来源）：标题行 `2 SOURCES  5 CONTENT  0 FAILED`，五行是 `floor #1 DIRT`、
  `item #1 STONE`、`layer #1 ENTRANCE`、`ore #1 STONE`、`warehouse #1 STONE WAREHOUSE`——
  注册表里的名字仍是小写的 id，界面上显示的是设计者写在字符串表里的名字（§1.29）。
* **物品进不了地图，但画得出来**：沙盒面板只列**占格子**的内容（`is_placeable_kind`），物品不占格子、
  没有格子可以铺，所以它不在面板里——"能不能画"与"能不能放"是两件事：前者已经成立（纹理在），
  后者永远不成立（一格放得下地块、放不下物品）。
* **还没有的东西**：现在没有任何界面**画**物品——背包、配方、需求都还没写（§7.2 的其余项、§7.5、§7.6）。
  这一件物品现在的状态是"注册好了、定义留住了、贴图备好了、等着被用"。
* **验证**：`test_content_pack` 14 用例 / 231 → **239 断言**（本体包三张图、1 个地板、1 个物品、1 个矿物、
  1 层；物品的定义逐字段钉住：`image == "art/item_stone.png"`、按地块查它查不到、它不计进地块定义数）。
  套件仍全绿（release / debug / asan / tsan / server-only 26/26、no-renderer 11/11、Ore 13/13）。
* **顺带修掉三处对不上的地方**（把整个截图集重测一遍时发现的，都不是这一条要求的）：
  ① **§1.22 的条目补上了**：上一轮的交付说明引用了它，§1 清单里却漏了它——§1 因此从 21 条变成 23 条。
  ② **无尽模式的左上角不再编总数**：本体有了自己的第 1 层之后，无尽模式进第 0 层读成 `LAYER 1/1`——
  故事的总数漏进了没有尽头的模式（§1.20 说的是"无尽模式只写当前层"）。现在**模式说了算**
  （`layer_depth_for(模式, 规则, 层号)`，`mine/layer_rules.h`：只有故事有总数可数，沙盒与无尽一律只写当前层），
  `test_layer_rules` 23 用例 / 797 → **807 断言**。
  ③ **两张世界截图过期了**：`world_empty_en.png` 与 `world_story_bad_floor_en.png` 拍的是本体有第 1 层之前
  的状态（"故事没有描述第 0 层"、16×12 的坏地板层当第 1 层），现在拍不出来了——前者重拍成**无尽模式的空层**
  （还没有规则，所以是空层，画面照样说明自己是空的），后者重拍成**一个包加的第 2 层地板名没注册**
  （`LAYER 2/2`，原因照写在画面上）。
* **截图重出**（真机无头 1280×720）：内容列表四张（`content_list_en` / `content_list_fold_en` /
  `content_list_zh_hans` / `content_list_broken_en`）、会话界面两张（`session_screen` / `session_packs_en`）、
  状态栏写着内容总数的沙盒那十二张（`RELOAD: 3 → 4 CONTENT`；其中四张因为数字从一位变两位，整行都在动）、
  以及无尽模式世界视图的三张（`world_scatter_en` / `world_mirror_en` / `world_zh_hans`，只有角上的徽标变）。
  **逐字节不变**：所有故事模式世界截图、`world_layer1_en`、沙盒试玩两张，以及任何不数内容的地方——
  重渲染后 md5 与提交里那份相同。
* **表与公开面**：本体表 702 → **706 节 / 2236 → 2247 符号 / 8735 → 8756 重定位**（release，1 144 445 →
  1 146 806 B = 1.09 MiB；debug 5323 / 18160 / 23772 / 3.35 MiB），指纹不变（`bdcb9b070ab30e78`，
  77 个头文件），align 分布 `{1:120, 2:55, 4:6, 8:73, 16:392, 32:32, 64:28}`，
  向宿主索取的符号仍是 **160** 个（t2d 57 / ore 25 / 平台 78）。
* **物品本身没有改一行代码**：`item::` 表与物品类上一轮就在（§1.22），这一轮只是设计者给了第一件东西；
  引擎里动的只有上面那处无尽模式的层数。

### M2 交付状态（八）：实体与它的四叉树（已落地）

设计者的要求（§1.24 的原话）："添加实体类，位置不与瓦片地图对齐，可以移动，交互，默认每tick更新除非特别
声明更新间隔或不自动更新。为了保证性能，一个层运行时所有实体编入一个四叉树表便于快速检索一个位置一定范围
内的实体"。（这一条先写成"位置不固定与瓦片地图对齐"，随即更正为"位置**不**与瓦片地图对齐"——按更正后的
为准。）

* **实体不是地块**（`mine::types::Entity`，`types/entity.h`）：地块是**格子**（占着格、固定、有朝向），
  实体是**一个点**（不在格子上、会动），所以它**不继承 `Tile`**——继承等于说两者是同一种东西。
  两者共享的是身份：类别 + 注册表发出去的 id + 名字（内容没了就是 `#<id>`，与地块同一段文字）。
  位置是浮点的，**不与瓦片地图对齐**：3.5、2.25 就是一个位置，没有任何东西会把它对齐到格子上。
* **移动**：`set_position()` / `move()`。移动会**告诉它所在的那一层**（实体知道自己属于哪一层），
  层因此跟着更新索引——"一层里所有实体都在索引里"是**不变量**，不是一条要靠调用者记住的规矩。
* **交互**：`on_interact(Entity&)`（默认什么都不做，并且说出来），层提供 `interact(a, b)`——**两边都问**，
  有一边有反应就是"发生了一次交互"，而且两边都不必知道对方是什么类型。**交互具体是什么**仍然是设计者的
  （§7.14 指针动作）。
* **更新节奏**：默认**每 tick**；`set_period_seconds(s)` 声明间隔；`set_auto_update(false)` 声明
  "不要自动更新我"（它照旧在那里、照旧能移动与交互，只是由别的东西驱动）。节奏规则与地块**共用一份**
  （`types/update_cadence.h`，`EntityTile` 改成用它）：**一帧比一个周期长时只跑一次**，把整段时间交给它，
  不重放错过的 tick——一次卡顿不能改变矿场产出什么。
* **四叉树**（`mine/quadtree.h`）：一层里的实体编入一张四叉树，根是这一层的矩形，一个节点超过 **16** 个
  条目就分裂（最多 8 层）。`entities_within(点, 半径)` 返回**按出生顺序**排好的结果（同一个问题两次得到
  同一个答案），另有一个 visitor 版本不建列表。落在地图外的实体**留在根节点**：查询覆盖到它在哪里就找得到
  它，地图要不要拦住它是设计者的规则（§2），不是索引的事。索引只知道"位置 + 一个 payload"：它不认识实体，
  也不认识内容。
* **实测**（release，`test_entities` 自己打出来的数字；10000 个实体铺在 1000×1000 的层里）：
  一次**半径 20 的查询**走 **21 个节点**、只测 **31 个条目**——线性遍历要测 10000 个；
  **10000 个实体生成 0.79 ms**（边造边进索引）、**一次 tick 走过全部 10000 个 0.058 ms**、
  **1000 次半径 10 的查询 0.388 ms**（每次 **0.4 µs**，每次测 25.2 个条目、走 8 个节点，找到 3.1 个）。
* **层怎么改的**：`MineLayer` 持有实体（`adopt` / `spawn` / `destroy`）、它们的索引，以及
  `entities_within` / `for_each_entity_within` / `interact`。`tick()` 现在同时走**地块的节奏列表**与
  **实体**：地块多，所以继续用"创建时就分好的列表"；实体少，所以由层走过、每个自己决定——节奏是它自己的，
  而一张要跟着它改主意的列表是自找的麻烦。销毁是**立即出索引、帧末出存储**：正在遍历实体的回调手里的
  指针仍然有效。`MineWorld` 改成用 `unique_ptr` 持有那一层——**层里的东西指回层**，层一旦被搬走，
  那些指针就会指向一个不在那儿的层。
* **验证**：新增 `test_entities` **8 用例 / 129 断言**（自由位置不被对齐、默认每 tick / 间隔 / 不自动更新、
  余数不漂移、长帧只跑一次、两边都被问的交互、四叉树的插入 / 删除 / 移动 / 边界 / 同一位置的重复条目 /
  地图外的条目、半径查询的代价、层的索引跟着移动走、销毁立即出索引而帧末出存储、实体在自己的回合里能
  够到层（造一个、毁一个、问附近有什么并交互）、tick 顺序 = 出生顺序）。套件 **27 个测试**全绿
  （release / debug / asan / tsan / server-only 27/27、no-renderer 11/11、Ore 13/13）。
* **屏幕上一个像素都没动**：没有内容生成实体，也没有任何界面画实体——三张有代表性的文档截图
  （`world_story_en` / `sandbox_en` / `session_screen`）重渲染后**逐字节相同**（`compare -metric AE` = 0）。
* **顺带修掉一处会让人读到错数字的构建缺陷**：代码表的依赖里只有 `.cpp`——**改头文件不会重建表**，
  而表才是真正在跑的那个东西。这一次它当场咬人：`quadtree.h` 改了一个函数体之后表还是旧的
  （734 节 / 2329 符号 / 8981 重定位），强制重建才是 734 / 2330 / 8974。现在表的依赖里加上本体与引擎的
  头文件、生成的 `config.h`，以及它据以校验的 `engine.api`（`CONFIGURE_DEPENDS`，新加的头文件也会被带上）。
* **表与公开面**：本体表 706 → **734 节 / 2247 → 2330 符号 / 8756 → 8974 重定位**（release，
  1 146 806 → 1 178 601 B = 1.13 MiB；debug 5592 / 19023 / 24758 / 3.50 MiB），指纹不变
  （`bdcb9b070ab30e78`，头文件 77 → 80），align 分布
  `{1:121, 2:59, 4:6, 8:75, 16:406, 32:37, 64:30}`，向宿主索取的符号仍是 **160** 个（t2d 57 / ore 25 / 平台 78）。
* **还没有的东西**：① **没有 `entity::` 定义器**——设计者要的是"实体类"，不是"实体 ecfg 注册器"
  （§1.22 那次两样都要）；现在能造出实体的只有 C++：本体，或代码表模组。② **没有任何界面画实体**：
  世界里不画它，所以"实体长什么样"还没有答案。③ **交互是什么**仍然等 §7.14——机制在位，内容是设计者的。

### M2 交付状态（九）：掉落物与指针拖动（已落地）

设计者的要求（§1.25 的原话）："添加掉落物类和定义器，不自动更新，可以被鼠标拖动移动"。

* **掉落物是实体的一种**（`mine::types::Drop`，`types/drop.h`）：位置自由（不与瓦片地图对齐）、进四叉树、
  能被查到——实体那一半照旧（§1.24）——它把两件事定下来：**层不更新它**（`auto_update()` 天生为假：
  这是"它是什么"，不是条目里的字段），并且**指针可以拖它**（`draggable()` 为真；普通实体为假，
  与"我是不是地板"同一种问法）。
* **定义器**（`types/drop_definition.h`）：`drop::` 表 → `read_drop_definition()` / `drop_definitions()` /
  `make_drop()`，引擎为掉落物读的字段只有 `image`。为此**追加了 `ContentKind::Drop`**（追加在类别表末尾，
  旧存档表照旧读得出来：类别少一段就是"这一类一条内容都没有"），`content_kind_name` 给它 `"drop"`。
* **指针拖动**（`mine/pointer_drag.h`）：按下左键 → 取**最近的一个可拖的东西**（`kGrabRadius` = 0.75 格；
  并列时取小的 serial，所以同一次按下两次都拖同一个）→ 记住**抓取偏移**（拖起来不会跳到指针中心）→
  移动时跟着指针走、**夹在层的矩形内**（指针可以出图，被拖的东西不会）→ 松手放下。
  它只认世界坐标，不认像素与按键，所以整件事能在毫秒级的单测里跑完。
* **屏幕这一侧**：世界里掉落物画成**一格大、以位置为中心**的图（躺在四格之间时就是压在四格上——这正是
  "位置不是格子"的样子），画在所有地块之后；按住左键拖，HUD 第二行从格子描述变成
  `CELL 33,50   DRAGGING drop #1 scrap`（三语言）。`--layer-drops 1` 是调试填充：把 `drop::` 的每一条
  在层里铺一个（与 `--layer-fill` 同一条约定，不点名任何内容）。
* **实测（端到端：真机无头 1280×720，脚本隔着调试输入服务器移动鼠标与按键）**：把 32 像素/格的一屏里那颗
  掉落物从屏幕 `(635, 352)` 按住、移动 `+288, +96` 像素、松手——它自己的像素重心从 `(635.1, 352.1)` 走到
  `(923.2, 448.8)`，即**移动了 288.1 / 96.7 像素 = 9.00 / 3.02 格**（抓取偏移被完整保留：指针走多少，
  它就走多少）。按住时 HUD 是 `CELL 33,50   DRAGGING drop #1 scrap`，松手后是
  `CELL 42,53   floor #1 dirt   1x1 AT 42,53`，而它停在放下它的地方（单测钉住了"新位置找得到、旧位置找不到"）。
  **M2.16 重出这一屏**：32 像素/格已经在新范围之外（§1.30），所以改成 `--view 33,50,48`——同一段拖动之后
  HUD 是 `CELL 39,52   floor #1 DIRT   1x1 AT 39,52 MIRRORED`、`48.00 PX/CELL   27x15`，
  掉落物停在放下它的地方（名字来自字符串表，M2.16 起）。
* **验证**：新增 `test_drops` **4 用例 / 72 断言**（掉落物不是地块、天生不自动更新、普通实体不可拖；
  定义器只读 `drop::`、`image` 写错被拒且不牵连别的条目、拿别的表读它被拒；拖动取最近的、保留抓取偏移、
  夹在地图内、松手不动、并列取小 serial、被销毁时松手；调试填充每个 `drop::` 条目铺一个、没注册就不铺）。
  `test_text` 345 → **347 断言**（三语言的 `world.dragging`）。套件 **28 个测试**全绿
  （release / debug / asan / tsan / server-only 28/28、no-renderer 11/11、Ore 13/13）。
* **截图**：`world_drops_en.png`（两颗掉落物躺在矿场里）、`world_drop_drag_en.png`（按住左键：HUD 写着
  `DRAGGING drop #1 scrap`，指针那一格有高亮）、`world_drop_dropped_en.png`（松手之后：它停在放下它的地方）。
  图里的内容仍然是**测试替身**（`games/mine/tests/data/drop_content`：两条 `drop::` + 两张 16×16 夹具贴图）——
  **本体内容里一个掉落物都没有**：哪些东西会掉、掉出来是什么，是设计者的（§7.2/§7.7）。
* **表与公开面**：本体表 734 → **760 节 / 2330 → 2413 符号 / 8974 → 9203 重定位**（release，
  1 178 601 → 1 217 687 B = 1.16 MiB；debug 5731 / 19517 / 25552 / 3.60 MiB），指纹不变
  （`bdcb9b070ab30e78`，头文件 80 → 83），align 分布
  `{1:125, 2:60, 4:6, 8:78, 16:422, 32:38, 64:31}`，向宿主索取的符号 160 → **161** 个
  （多出来的那个是 `ore::InputState::mouse_pressed`：世界视图第一次问"左键是不是刚按下"——它当时在公开面之外，
  M2.16 按设计者的决定进了 `engine.api`）。
* **还没有的东西**：① **没有数据说"哪里该有掉落物"**——`drop::` 只说得清"有这么一种掉落物"，
  说不清"在这一层放一个"；现在能放下它的只有调试填充，或 C++（本体 / 代码表模组）。
  ② **掉落物不说它是谁的**："这是哪条物品掉出来的、有几个"是设计者的数据模型（§7.2/§7.6/§7.10），
  引擎现在只读它的 `image`。③ **除了拖动没有别的交互**：没有拾取、没有背包、没有需求点名——都等设计者。

![两颗掉落物躺在矿场里（夹具内容，不是本体内容）](../games/mine/docs/images/world_drops_en.png)

![按住左键拖动：HUD 第二行写着 DRAGGING drop #1 scrap](../games/mine/docs/images/world_drop_drag_en.png)

![松手之后：它停在放下它的地方（指针那一格是泥地）](../games/mine/docs/images/world_drop_dropped_en.png)

### M2 交付状态（十）：钻头——实体地块，按"硬度 ÷ 能力"出料（已落地）

设计者的要求（§1.26 的原话）："添加一个钻头类，类型为实体地块，可以被放置在矿物上，按照定义器设定的挖掘能力/
矿物硬度计算时间，每段时间向外丢出一个矿物对应的掉落"。

* **钻头是实体地块**（`mine::types::Drill`，`types/drill.h`）：它继承 `EntityTile`（§1.13 的"会跑的功能地块"），
  占着一格、按节奏跑；跑起来做的事是**挖它脚下的矿**。矿在它**下面的瓦片层**——一个格子每层只放一个地块
  （§1.12），所以"钻头放在矿上"就是"钻头站在矿上面那一层"，落位检查本来就不拦这种叠法。
* **周期 = 矿物硬度 ÷ 挖掘能力**，两个数都是设计者的：`drill::` 表给 `dig_power`，`ore::` 表给 `hardness`
  与 `drop`（挖出来是哪条掉落物，§1.25 的 `drop::`）。为此**追加了 `ContentKind::Drill`**（追加在类别表末尾，
  旧存档表照旧读得出来），并给地块定义器加了三个按类别读的字段。
* **两件事都在建层时定下来**（`MineLayer::configure_drill`）：那是注册表（名字 → id）与定义（设计者的数字）
  同时在手的唯一时刻，所以"脚下没矿""矿没说自己多硬""矿没说自己掉什么""钻头没说自己多能挖"都是
  **建层报告里的拒绝**，而不是一台永远默默不动的机器——四种都在单测里钉住了。
* **到点往外丢一个**：四个方向轮流、一格远（所以钻头不会把自己埋在一个点上；出图时贴边），丢出来的是
  **掉落物实体**——上一轮那个能被指针拖走的东西。为此**地块第一次够得到世界**：`Tile::owner()` 是它所在的层，
  钻头用 `owner()->adopt(...)` 把掉落物放进层里。
* **一帧比一个周期长时按时间出料**：`on_update` 拿到的是这一帧覆盖的整段时间（§1.13 的节奏规则），
  所以一次卡顿丢掉三个周期就是三个掉落物——"一次卡顿不改变矿场产出什么"。
* **实测（真机无头 1280×720，夹具层：24×16、3 个瓦片层、一条 hardness 2.0 的矿脉、一台 dig_power 1.0 的钻头）**：
  `world: layer 1 is 24x16 with 3 tile layer(s): 394 plot(s), **0 ticking** ...` 之后放下钻头 →
  `world: the drill 'rig' at 18,3 mines ore 'vein' (hardness 2.00 / power 1.00 = **2.00s per drop of 'chunk'**)`，
  层里变成 `395 plot(s), **1 ticking**`。让它真跑起来（调试输入服务器按真实时间截图）：钻头四周依次出现
  四个掉落物（右、下、左、上各一个）——两张截图就是"刚放下"与"跑了几秒之后"。
* **验证**：新增 `test_drills` **4 用例 / 58 断言**（它是实体地块、层把它算进 tick 列表、owner 是它所在的层；
  周期 = hardness/power；一次回合丢出一个、落在钻头旁边一格、四叉树在新位置找得到；方向轮流；一帧六秒
  丢三个；四种数据缺失各自被拒且机器保持 idle；定义器读三个字段并拒绝非数字/非正数/空名字；调试填充只放在
  有矿的格子上、一层只有一个瓦片层时放不下）。套件 **29 个测试**全绿
  （release / debug / asan / tsan / server-only 29/29、no-renderer 11/11、Ore 13/13）。
* **顺带把掉落物的定义器接进加载**：上一轮 `drop::` 的读取器只有测试在用，加载路径并没有读它——现在包与模组
  两条路都会读、会留下（`ContentDefinitions::find_drop()` / `drop_count()`），调试填充也改走 `make_drop()`，
  与地块走 `make_tile()` 是同一条路。
* **表与公开面**：本体表 760 → **789 节 / 2413 → 2499 符号 / 9203 → 9620 重定位**（release，
  1 217 687 → 1 288 432 B = 1.23 MiB；debug 5857 / 19966 / 26360 / 3.70 MiB），指纹不变
  （`bdcb9b070ab30e78`，头文件 83 → 84），align 分布
  `{1:130, 2:64, 4:7, 8:82, 16:436, 32:39, 64:31}`，向宿主索取的符号仍是 **161** 个。
  文档里的三张旧截图（世界、沙盒、会话）重渲染后**逐字节相同**——钻头没有动到别人的画面。
* **还没有的东西**：① **没有数据说"哪里该有钻头"**——`drill::` 说得清"有这么一台机器"，说不清"在这一层放一台"；
  现在能放下它的只有 `--layer-drills 1`（调试填充：每个 `drill::` 放在一个有矿的格子上）或 C++。
  ② **矿不会被挖完**：一条矿脉有多少、挖完怎么办是设计者的（§7.3/§7.10），引擎只按时间出料。
  ③ **掉落物还没有人捡**：没有拾取、没有背包、没有需求点名（§7.2/§7.6/§7.10）；"这条掉落物是哪条物品"
  同样还没建模。

![夹具层：矿脉与站在其中一条上的钻头（本体内容里没有钻头）](../games/mine/docs/images/world_drill_start_en.png)

![跑了几秒之后：钻头四周是它丢出来的四个掉落物（右、下、左、上）](../games/mine/docs/images/world_drill_en.png)

### M2 交付状态（十一）：仓库——容器、拖入、点击（已落地）

设计者的要求（§1.27 的原话）："添加仓库，类型为场景地块，通过定义器设定容量等参数，鼠标拖动掉落物到仓库上方即可
把掉落物加入到仓库中，点击在地块右下角显示包含内部物品信息的ui，仓库对象中包含子对象container用于存储物品信息
和处理存储功能并便于和其他代码交互，包含draginto子对象用于接收掉落物，包含click子对象接收点击信息"。

* **仓库是场景地块**（`mine::types::Warehouse`，`types/warehouse.h`）：`SceneTile` 的子类，**不跑、
  不自动更新**——它不是"会跑的功能地块"（那是 §1.13 的 `EntityTile`，钻头那种），而是**有人对它做什么的时候
  才发生什么**：一件被拖过来，或者被点一下。层的 tick 列表里因此没有它（单测钉住了 `ticking_count() == 0`、
  跑一百秒也返回 0）。
* **三个子对象，各管一件事，而且都能单独用**：
  * **`container`**（`types/container.h`）：容量、里面有什么、按**到达顺序**列出；`add` / `take`
    **返回实际收下/给出多少**——满了就是 0，快满了就给能放下的那些。它不认识仓库、也不认识掉落物：装的是
    "类别 + id + 数量"，与存档写的是同一对东西，所以机器、需求、存档、模组都能直接跟它打交道。
  * **`draginto`**（`types/drag_into.h`）：接收拖过来的掉落物。**要么整件收下、要么什么都不变**——
    半件进一个满箱子是在撒谎。这条规则当场抓出一个 bug：第一版先 `add` 再比较数量，于是"拒绝"的时候
    箱子已经被塞进了能塞的部分；现在先看空间再动手，单测钉住了"拒绝之后总数不变"。
  * **`click`**（`types/click.h`）：接收点击。**点在它身上**就展开/收起面板，**点在别处**就收起——
    只有一个指针，所以只有一件东西是选中的；它只记"开着没有"和"被点了几下"，面板画什么不归它管。
* **定义器给容量**：`warehouse::` 表读一个字段 `capacity`（必须是大于零的整数，`capacity:2.5`、`capacity:0`
  都被**拒绝**并说明；别的类别写这个字段不读也不报错）。没写就是**装不下任何东西**的仓库，而不是一个被塞了
  一个谁也没写的尺寸的仓库。
* **拖动入库**：松手时看掉落物**落在哪一格**（位置是点，格子由它取整得到），从**最高瓦片层往下**找那一格上的
  仓库——与画面上看到的一致。进得去就进容器、地上那件**随即从索引里消失**（帧末从存储里消失，正在遍历的回调
  手里的指针仍然有效）；进不去（满了）就留在放开的地方，并且**在错误色里说出来**；落在空地上就是普通放下。
  `PointerDrag::end()` 因此返回 `Stored` / `Refused` / `Left` / `Nothing`，并留下最后一件的类别与 id
  （它已经从层里消失，消息只能靠这里记住的身份）。
* **点击看内容**：点击**不落在可拖的东西上**时就是一次点击——所有仓库都被问一遍（落在它身上的那个打开或收起，
  其余的把面板收起来），面板画在**地块的右下角**：标题行 `WAREHOUSE   1 / 4`，然后一件一行
  `drop #1 chunk   x1`（空的就是 `EMPTY`）。三语言都有。
* **实测（真机无头 1280×720，夹具层 20×12、2 个瓦片层、3 个仓库、1 个掉落物）**：把掉落物从屏幕
  `(642,372)` 拖到仓库 `(375,482)` 松手 → HUD 变成 `STORED drop #1 chunk`，按颜色数**地上的掉落物像素
  从 198 个变成 0 个**（它进了容器），容器里 1 件；再点一下那个仓库 → 面板出现在它右下角，写着
  `WAREHOUSE   1 / 4` 与 `drop #1 chunk   x1`。两张截图就是这两步。
* **验证**：新增 `test_warehouses` **6 用例 / 106 断言**（容器：容量/剩余/满、只收下放得下的、按到达顺序列出、
  取走返回实际数量且空槽消失、没有内容的 id 与 0 件都不收、容量调小不丢东西；draginto：整件收下或什么都不变、
  收一个掉落物实体；click：点它开、再点关、点别处关、只数落在它身上的；仓库：是场景地块不是实体地块、
  不 tick、容量来自条目、2×2 覆盖四格、点击按格判定；拖动：拖到仓库上入库且地上消失、满了拒绝且留在原地、
  落在空地上就是放下；定义器：读容量、拒绝非整数/零/负数、别的类别写了不读）；`test_text` 347 → **357 断言**
  （三语言的五条新文案）。套件 **30 个测试**全绿（release / debug / asan / tsan / server-only 30/30、
  no-renderer 11/11、Ore 13/13）。
* **表与公开面**：本体表 789 → **806 节 / 2499 → 2553 符号 / 9620 → 9773 重定位**（release，
  1 288 432 → 1 306 545 B = 1.25 MiB；debug 5982 / 20384 / 26831 / 3.77 MiB），指纹不变
  （`bdcb9b070ab30e78`，头文件 84 → 88），
  align 分布 `{1:132, 2:64, 4:7, 8:83, 16:446, 32:42, 64:32}`，向宿主索取的符号仍是 **161** 个。
* **还没有的东西**：① **没有数据说"哪里该有仓库"**——`warehouse::` 说得清"有这么一种仓库"，说不清"在这一层
  放一个"；夹具里是用散点生成器放的，本体内容里一个仓库都没有（§7.7）。② **容器里装的是掉落物**，不是物品：
  掉落物仍然不说自己是哪条物品（§1.25 的遗留，等 §7.2/§7.6/§7.10）。③ **只有放进去，没有取出来**：`take`
  这一半在容器上，但还没有任何界面或规则调用它（物流、机器取料都还没有）。

![拖动入库之后：HUD 写着 STORED drop #1 chunk，地上那件已经不在](../games/mine/docs/images/world_warehouse_store_en.png)

![点一下仓库：面板出现在它右下角，写着里面有什么](../games/mine/docs/images/world_warehouse_panel_en.png)

### M2 交付状态（十二）：石头仓库，与"[贴图][名称][数量]"（已落地）

设计者的要求（§1.28 的原话）："我已经放置了贴图，添加一个石头仓库方块，容量100.以及我希望显示物品信息时包含物品
的贴图，即[物品贴图][物品的本地化名称][数量]"。

* **本体内容多了一个仓库**：`content/warehouses.ecfg` 里 `warehouse:: stone::`——贴图就是设计者自己放进
  本体包的那张 `content/art/capacity_stone_warehouse.png`（128×128 的木箱），**容量 100**。这是本体内容的
  第四个文件（地板、物品、矿物、层、仓库）。设计者的 `.kra` 源文件也在那个目录里：引擎只读 `.ecfg` 与它
  点名的图，别的文件是设计者的（`docs/MODS.md` §0 允许），所以它既不影响加载也不影响打包。
* **面板每一行变成 [贴图][本地化名称][数量]**（§1.28）：贴图是这条内容自己那张（`image_key` → 自己的纹理），
  名称走新的查找 `mine/content_name.h` 的 `content_label()`——**`content.name.<种类>.<名字>`**，其次
  **`content.name.<名字>`**，都没有就用注册表里的 id（内容没了就是 `#<id>`）。字符串表"没有就回它被问的
  那个 id"这条规则（`t2d::Locale::text`）正好让"没写名字"和"名字是空字符串"分得开。
  面板的**标题**也是仓库自己的本地化名称（`STONE WAREHOUSE   1 / 100`、`石头仓库   1 / 100`），
  没写名字时才退回种类自己的词（`WAREHOUSE` / `仓库` / `倉庫`）。
* **两趟画同一个面板**：字在 overlay 里（和 HUD 一起，用字形图集），图在自己的图片趟里（一张内容一张纹理），
  两趟都问同一个 `warehouse_panel_layout()`——否则图和字会各画各的（沙盒的 `PaletteLayout` 是同一个道理）。
* **实测（真机无头 1280×720，夹具层 20×12）**：夹具层现在放的是**本体自己的**那个仓库（`warehouse:: stone::`），
  把夹具的掉落物拖进它：英文 `STONE WAREHOUSE   1 / 100` + 一行 `[chunk 的贴图] chunk   x1`；
  换成 `--lang zh-Hans` 同一屏是 `石头仓库   1 / 100` + 同一行（夹具的 `chunk` 没有写名字，所以显示它的 id——
  这正是"没写就显示 id"那条回退规则）。HUD 同时写着 `STORED drop #1 chunk`。
* **验证**：`test_warehouses` 6 → **7 用例 / 106 → 114 断言**（新增一条：名称查找的三种情况——种类专属的名字
  赢过通用名字、通用名字赢过 id、表里没有就回 id，以及"表里到底有没有"这个回答；同一个 id 在两种类别下可以有
  两个名字）；`test_content_pack` 239 → **245 断言**（本体包现在四张图、三个地块定义，仓库的 `capacity` 是 100）；
  `test_text` 357 → **363 断言**（三语言的两条新文案 + 标题改成带名字的形状）。套件 **30 个测试**全绿
  （release / debug / asan / tsan / server-only 30/30、no-renderer 11/11、Ore 13/13）。
* **表与公开面**：本体表 806 → **818 节 / 2553 → 2585 符号 / 9773 → 9891 重定位**（release，
  1 306 545 → 1 323 495 B = 1.26 MiB；debug 6011 / 20457 / 27140 / 3.80 MiB），指纹不变
  （`bdcb9b070ab30e78`，头文件 88 → 89），align 分布 `{1:135, 2:65, 4:7, 8:85, 16:450, 32:44, 64:32}`，
  向宿主索取的符号 161 → **162** 个（`content_label` 里的 `std::function` 带进来一个平台符号）。
* **没有改的地方**：底部 HUD 的格子那一行、内容列表里仍然是引擎的 `种类 #id 名字`（它们没有贴图，而且文档里的
  截图一直引着这个格式）。想让它们也走本地化名字是一行的事——设计者说一声就改。
* **还没有的东西**：① **没有数据说"哪里该有仓库"**：夹具层是用散点生成器放的（放的是本体自己的那个仓库），
  本体内容里还没有"这一层放一个仓库"的规则（§7.7）。② **容器里装的是掉落物**，不是物品：掉落物仍然不说自己
  是哪条物品（§1.25 的遗留，等 §7.2/§7.6/§7.10）。③ **只有放进去，没有取出来**：`take` 还没有人调用。

![拖动入库之后：HUD 写着 STORED drop #1 chunk，木箱就是设计者给的贴图](../games/mine/docs/images/world_warehouse_store_en.png)

![点一下仓库（英文）：标题是 STONE WAREHOUSE   1 / 100，每一行是 [贴图][名称][数量]](../games/mine/docs/images/world_warehouse_panel_en.png)

![同一屏换简体：标题跟着语言走，名字没写的内容显示它的 id](../games/mine/docs/images/world_warehouse_panel_zh_hans.png)

### M2 交付状态（十三）：本地化名称，与 40–100 像素/格的相机（已落地）

设计者的要求（§1.29、§1.30 的原话）："添加本地化名称功能，以及限制摄像头缩放为40px-100px"。

* **一个查找，界面各处**：`content_label()`（`mine/content_name.h`，M2.15 引入）现在被界面上**每一处**显示
  内容名字的地方点名使用——游戏里唯一的入口是 `MineApp::content_name(种类, id)`（`games/mine/include/mine/app.h`）：
  ① 世界视图 HUD 的格子那一行（被指的地块与拖动中都算），② 仓库面板的标题与每一行（M2.15 已经是），
  ③ 内容列表的每一行，④ 沙盒调色板的每一行（名字在左，`种类 #id` 在右，id 仍在——存档与日志用它），
  ⑤ 入库那条 HUD 消息（`已入库 drop #1 chunk`），⑥ 沙盒自己的格子读数与格子标签（状态栏 `L0 floor #1 DIRT`，
  以及格子上放得下时画的那个标签——放不下时仍然退回 `#id`，那是存档与日志用的数字）。
  **"界面上显示内容名字"因此只有一条实现**，改一次这些地方一起改；找不到的那一处（沙盒状态栏与格子标签）
  正是**重出截图时看出来的**：图先拍，字随后对不上，就把代码改了。
* **没写名字的内容显示它的 id**：这条回退规则没有变（`t2d::Locale::text` 对没有的字符串回它被问的 id），
  所以夹具的 `chunk`、`scrap` 仍然显示它们自己的 id——**用夹具的那些截图因此没变**（本体内容都有名字，
  夹具没有），只有本体内容出现的地方变了。
* **种类自己的词不跟语言走**（`content_kind_name`：`ore`、`warehouse`…）：它们是引擎的词汇，写在文档、
  日志与 `engine.api` 里，界面上的 `warehouse #1 石头仓库` 正是"引擎的词 + 设计者的名字"。**设计者说不需要
  它们跟语言走**（M2.16 的答复），所以种类词永远是引擎的英文词汇，界面上一眼分得清哪一半是谁的。
* **相机的缩放范围**：`mine/view_limits.h`（`kMinViewZoom = 40.0f` / `kMaxViewZoom = 100.0f`）在
  `MineApp` 构造时交给世界相机（`set_zoom_limits`），所以**每一条**改缩放的路都落在同一对数字里——
  启动参数 `--view`、进层的自动取景、`+`/`-`、滚轮；相机自己仍然是"缩放没有变化就不移动视野"
  （`Camera2D::zoom_at` 在范围顶端照样成立）。40 是还能看清并点中一格的下限，100 是一格占满屏幕的上限。
  **这两个数是常量，不是内容数据**：设计者说不需要每层的范围（M2.16 的答复），`view_limits.h` 因此是
  唯一一处写着它们的代码。
* **实测（真机无头 1280×720，夹具层 20×12，64 像素/格起步）**：连按 12 次 `-`（不设限会是
  64 × 0.8¹² = 4.4 像素/格）→ HUD 写着 **`40.00 PX/CELL   32x18`**（1280 ÷ 40 = 32 格），木箱上那个灰叉
  实测 **31 → 19 像素**（19 ÷ 0.484 = 40）；连按 12 次 `+`（不设限会是 64 × 1.25¹² = 931 像素/格）→
  **`100.00 PX/CELL   14x8`**，同一个灰叉 **48 像素**（48 ÷ 0.48 = 100）——两头都停住，48 ÷ 19 = 2.5
  正是 100 ÷ 40。`--view 10,6,5`（要 5）开机就是 `40.00 PX/CELL`。
* **装不下的图：限制赢**：故事的 100×100 层按 40 像素/格是 4000×4000 像素，1280×720 的窗口要"看到整张图"
  得约 12 像素/格——进层取景只能到 **40**，实测 `LAYER 0 100x100 … 40.00 PX/CELL   32x18`。这是设计者给的
  范围的直接结果（§1.30），不是缺陷：范围是设计者定的，取景只能到它允许的地方。
* **名字的证据**：英文 HUD `CELL 1,9   floor #1 DIRT   1x1 AT 1,9 MIRRORED`——**DIRT 是大写的**，而注册表里
  的名字是数据里写的小写 `dirt`，所以这一行证明它来自字符串表而不是回退；简体同一处是
  `格子 4,8   warehouse #1 石头仓库   1x1 位于 4,8`。内容列表（简体，展开本体包）五行：
  `floor #1 泥地`、`item #1 石头`、`layer #1 入口`、`ore #1 石头`、`warehouse #1 石头仓库`；
  沙盒调色板英文 `DIRT` / `STONE`、简体 `泥地` / `石头`（右边仍是 `floor #1` / `ore #1`）。
* **沙盒的相机不动**：它是调试工具，仍是 0.05–512 像素/格——同一屏上它写着自己的 `VIEW 20.00 PX/CELL`
  （20 比游戏的 40 还小，正是"没被夹"的证据；`docs/SANDBOX.md` §7）。
* **验证**：`test_world` 12 → **13 用例 / 130 → 146 断言**（新增一条：两个常量的值、`clamp_view_zoom` 在
  0/12/40/64/100/1000 上的回答、相机的 `set_zoom` 在两头被夹住、以及"缩放没变就不移动视野"在范围顶端
  仍然成立、范围内锚点不动）；`test_text` 363 → **367 断言**（三语言多了 `content.name.dirt` 与
  `content.name.entrance`）。套件 **30 个测试**全绿（release / debug / asan / tsan / server-only 30/30、
  no-renderer 11/11、Ore 13/13）。
* **表与公开面**：本体表 818 → **822 节 / 2585 → 2602 符号 / 9891 → 9928 重定位**（release，
  1 323 495 → 1 326 770 B = 1.27 MiB），指纹不变（`bdcb9b070ab30e78`，头文件 89 → **90**——新的
  `mine/view_limits.h`），align 分布 `{1:135, 2:65, 4:7, 8:86, 16:452, 32:45, 64:32}`，
  向宿主索取的符号仍是 **162** 个（这一轮没有新的平台符号）；其中 `ore::InputState::mouse_pressed` 按设计者
  的决定进了公开面（M2.16）——引擎那 83 个符号从此**全部**在 `engine.api` 里，启动器报告 0 个越界。
* **还没有的东西**：① 夹具与模组里的名字（`chunk`、`scrap`、`wall`…）没有本地化名称——它们是测试替身，
  设计者没给名字，所以它们照旧显示 id；② 种类词不跟语言走、③ 40/100 是代码里的常量——**这两条是设计者的
  决定**（M2.16），不是还没做的事。

![连按 12 次 `-`：HUD 停在 40.00 PX/CELL，木箱只有 19 像素宽的那个灰叉](../games/mine/docs/images/world_zoom_floor_en.png)

![连按 12 次 `+`：停在 100.00 PX/CELL，同一个灰叉 48 像素](../games/mine/docs/images/world_zoom_ceiling_en.png)

![同一处换简体：格子 4,8 那一行写着 warehouse #1 石头仓库](../games/mine/docs/images/world_names_zh_hans.png)

![内容列表展开本体包：floor #1 泥地、item #1 石头、layer #1 入口、ore #1 石头、warehouse #1 石头仓库](../games/mine/docs/images/content_names_zh_hans.png)

### M2 交付状态（十四）：双击选中带容器的地块，内容显示在界面最上方居中（已落地）

设计者的要求（§1.31 的原话）："使得包含container子对象的地块可以被鼠标双击选中，选中后会在游戏界面最上方居中
显示物品信息"。

* **"带容器的地块"是一个问法，不是一个类型**：`SceneTile` 多了 `container()`（默认 `nullptr`，仓库覆盖它
  返回自己的容器，`types/scene_tile.h`）——双击不认"仓库"这个名字，它问地块"你有没有容器"。将来的机器
  输入侧、需求提交箱只要有容器就自动能被选中，这里一行都不用改。
* **双击是游戏自己的判断**（`mine/double_click.h`）：**同一个格子、两次按下、0.4 秒之内**。指针在两次之间
  晃一点不算（手抖不该把一次双击变成两次），按到别的格子就重新计数。窗口是代码常量、不是内容数据，由帧
  时间推进——第一下按下的"忘了"是时间到了，不是被下一次按下顶掉的。单测 `test_double_click` **8 用例 /
  28 断言**钉住这几条（同格与异格、刚好在窗口内、超出窗口、一秒之后、第三次按下、reset、空转的时间不改变
  任何东西）。
* **一次手势只显示一处**（沿用 `types/click.h` 那条"一个指针、一个被选中的东西"）：双击的第一次按下仍然是
  单击（打开/关闭地块右下角的面板，§1.27），第二次按下**选中**、并把右下角的面板关掉；此后任何一次单击
  都把显示让回给右下角面板。选中的东西消失（换层、重载、地块没了）就自动清掉——选中记住的是**格子**，不是
  地块指针，因为重载会重建整层。
* **同一份内容，两处画**：`container_panel()` 一次算出标题、每行的本地化名字与面板大小；
  `place_panel_at()` 把它放在地块右下角（§1.27），`place_panel_top_centre()` 把它放在**界面最上方居中**
  （§1.31）。字在 overlay 趟、贴图在自己的图片趟，两趟问同一个排版（与 M2.15 同一个道理）。
* **实测（真机无头 1280×720，夹具层 20×12，48 像素/格）**：先把夹具的掉落物拖进一个仓库，再在同一格双击——
  日志 `world: selected warehouse #1 at 4,8`，界面上方居中出现 `STONE WAREHOUSE   1 / 100` + 一行
  `[chunk 的贴图] chunk   x1`。**量出来的位置**：面板上沿 y=16，横向 x 525..754（宽 230），**中心 639.5**，
  屏幕中心是 640；换 `--lang zh-Hans` 同一屏宽 142、中心仍是 639.5——面板宽度是文字算出来的，中心不偏。
* **验证**：新增 `test_double_click` **8 用例 / 28 断言**；`test_warehouses` 7 → **8 用例 / 114 → 119 断言**
  （新增一条：仓库被当作普通地块问 `container()` 时给出的就是它自己那个容器，而地板没有容器——双击要问的
  正是这个）、`test_sandbox` 718 → **719 断言**（仓库成了可放置内容：不然试玩里没有仓库可选）；套件
  **31 个测试**全绿（release / debug / asan / tsan / server-only 31/31、no-renderer 11/11、Ore 13/13）。
* **设计者的三条补充**（M2.17）：① **沙盒的试玩**也要这个功能（编辑状态不要）——试玩里双击选中的地块是
  按那一格的内容**现建**出来的（沙盒存的是内容引用、不是地块对象，`types/tile_definition.h` 的 `make_tile`），
  所以面板说的是"这个容器现在是空的"；沙盒里没有存储，它说的是实话。为此**仓库成了可放置内容**
  （`is_placeable_kind` 多一行：它和地板、矿一样占一格），否则试玩里根本没有仓库可选。② 面板只说**装了什么**，
  不说来源（§7.10 的数据还没给）。③ **地图上的方框高亮**：选中的地块在它自己的位置上画一个占地大小的方框
  （3 像素强调色）加一层 27% 的强调色（`kPalette.highlight`），世界视图与试玩都画。
* **顺带修掉试玩里的一处遮挡**：试玩画格子是**满格、没有内缩**的，而内容贴图在**字之后**的另一趟里画——
  所以指针框、选中框与面板要是还和字一起画在贴图之前，就会被贴图盖住（重出截图时看得见：面板的字上压着
  石头）。它们现在都在贴图之后画（`draw_playtest_over_art`）。
* **表与公开面**：本体表 822 → **857 节 / 2602 → 2673 符号 / 9928 → 10132 重定位**（release，
  1 326 770 → 1 351 045 B = 1.29 MiB），指纹不变（`bdcb9b070ab30e78`，头文件 90 → **91**——新的
  `mine/double_click.h`），align 分布 `{1:139, 2:66, 4:7, 8:90, 16:477, 32:46, 64:32}`，向宿主索取的符号
  仍是 **162** 个（这一轮没有新的平台符号）。
* **还没有的东西**：① 双击**只在世界视图里**——沙盒是调试工具，而且它存的是内容引用而不是地块对象，
  那里没有容器可问；② 面板说的是容器**装了什么**，不是"这条物品从哪来"——那仍是 §7.10 的数据；
  ③ 选中没有在地图上画高亮（标题里写着是哪个地块）。

![双击之后：内容显示在界面最上方居中，右下角的面板让位](../games/mine/docs/images/world_selected_panel_en.png)

![同一屏换简体：标题跟着语言走，夹具的 chunk 没有名字所以显示它的 id](../games/mine/docs/images/world_selected_panel_zh_hans.png)

![沙盒的试玩里同样能选：方框落在那一格上，面板在正上方居中；沙盒没有存储，所以它写着 EMPTY](../games/mine/docs/images/sandbox_playtest_selected_en.png)

### M2 交付状态（十五）：`.ecfg` 的 `__include`（已落地）

设计者的要求（§1.32 的原话）："为ecfg添加__include: #file 功能，加载时可以加载其他ecfg文件的内容放入
include所在的位置解析"。

* **它是"位置"，不是"字符串"**：展开在**解析之前**做——一行 `__include: #<路径>` 被那个文件的行**替换**掉，
  再交给原来的解析器。所以 include 出来的内容与直接写在那儿**完全一样**：同样的键唯一、同样的缩进规则、
  同样的报错。内容包里的每个内容文件、`ui.ecfg`、`mod.ecfg`、沙盒读的那几份，走的都是这条路
  （`EcfgDocument::load` 现在会解析 include）。
* **缩进就是位置**：被包含的文件**顶格**写，落进来时缩进到 `__include` 那一行的缩进。于是同一份片段既能放
  在顶层、也能放进 `item::` 表里——这正是"把一个文件拆成几份"的用法（`docs/MODS.md` §0 有例子）。
  `<< ... >>` 文本块的内容**原样**搬过去：那是值，缩进它会把值改掉。
* **每一处失败都指得出来**：读不到（`__include 'x.ecfg' cannot be read (from …)`）、成环（a 引 b、b 引 a
  → `is already being read … (a loop)`）、嵌套超过 **16** 层、`#` 后面没写路径——四种都报**文件 + 行号**；
  被包含文件里的**语法错误**也指回它自己（解析器数的是展开后的行，报告时换回原来的文件与行）。
* **纯文本的 `parse(text)` 会拒绝 include**，并说清原因（那段文本没有可以相对的文件）：内存里的文本没有
  目录，替它猜一个是不对的。知道自己在读文件的调用方用 `load`（相对文件自己）或新的重载
  `parse(text, base_directory, error)`。
* **被包含的文件自己也能 include**（递归展开，链上查环），所以"包 → 章节 → 条目"这种三层拆分是自然的。
* **片段可以自己声明**（设计者 M2.18 的第三条，值三选一）：`__not_main` 是 `"skip"` 时 `load` **跳过**这个
  文件——没有文档、**也没有错误**（`ecfg_skipped(error)` 就是问这个；重载照样跳过）；是 `"true"` 时**拒绝**，
  错误直说"include 它，不要单独加载它"；是 `"false"`（或不写）时是普通文件。两个布尔字面量 `true`/`false`
  等价。**别的值一律报错**，不会被猜成 `false`。include 这条路不经过 `load`（展开器自己读文本），所以片段
  照常能被 include。它是文件自己的属性——**不跟着内容走**：被 include 的文件即使写着 `"skip"`，包住它的
  主文件仍然是一个可以加载的主文件（有单测钉住，否则每个带片段的包都会拒绝加载）。
  引擎自带的三条加载路径（内容包扫描、模组宿主、沙盒重载）都按这个字段跳过文件；`EcfgDocument::main()`
  让别的调用方也能问出文件自己说了什么。与 `_` 前缀分工：名字让**包扫描**不去读它，字段让**直接加载**失败
  或跳过，两道保险。
* **片段的名字以 `_` 开头**（`_parts.ecfg`、`_ores/stone.ecfg`）：内容包扫描时这样的文件或目录**不是内容
  文件**，因为它们既会被自己读一遍、又会被 include 一遍，同一份内容就会注册两次（实测过：不跳过时那条
  内容会被报成"不是一个内容类别"）。片段照样能被 include——扫描看名字，展开看 `__include`，两件事分开。
* **验证**：`test_ecfg` 12 → **22 用例 / 128 → 154 断言**（十个新用例：顶层与表内、文本块原样、递归、相对
  文件、读不到、成环、写法不对、纯文本拒绝、被包含文件里的语法错误指回它自己）；`test_content_pack`
  **16 用例 / 253 断言**（两个新用例：一个包里的内容文件 include 另一个、include 不到时报出文件名）；
  套件 **31 个测试**全绿（release / debug / asan / tsan / server-only 31/31、no-renderer 11/11、Ore 13/13）。
* **表与公开面**：本体表 **857 节 / 2674 符号**里 t2d 部分 57 → **58** 个（多的是新的 `parse` 重载），
  引擎公开面 83 → **84** 个（A 层 38 → **39**，`engine.api` 里加了那一行），启动器仍然报 0 个越界符号；
  向宿主索取的符号总数 162 → **163**。
* **验证跑得更快了**（设计者 M2.18 的第四条）：`tools/verify.sh` 把七个目标（六个预设 + Ore）**并行**跑
  （每个构建树彼此独立），每个目标内部再用 `ctest -j` 并行，作业数按核数在目标间平分（`VERIFY_JOBS` 可覆盖）。
  实测同一台机器上：原来串行 **约 190 秒**，现在 **27 秒**（都建好时）到 **53 秒**（含增量构建）——约 3.5–7 倍。
  并行也暴露了两个**真的会打架**的地方并修掉了：工具的 ABI 探针目录原来按"在构建什么"命名（两个预设同时跑同一个
  测试就是同一个目录，一个把另一个正在链接的目录删掉），`/tmp/codetab-names.txt` 是固定名（两个进程互相截断）。
  现在两者的名字都带**本次运行的令牌**。日志在 `build/verify/`。
* **还没有的东西**：① include 不做"只包含一次"——同一个文件被两处 include 就是两份，和 C 的 `#include` 一样；
  ② 没有通配（`#parts/*.ecfg` 不行），要哪份写哪份；③ 路径可以写 `..`、也可以写绝对路径——内容文件是给
  设计者的工具，不是一个沙箱；④ 分层更多的是编辑器的事：展开后的行号只出现在错误信息里。

### M2 交付状态（十六）：层定义器的 `place_block`（已落地）

设计者的要求（§1.33 的原话）："在层定义器中添加place_block字段，可以在指定位置放置具有指定属性的方块，格式为
place_block:: / placement1:: / x:111... subobject:: / container:: / items:["aaa",100,"bbb",100]"。

* **一条放置就是一行数据，落在它说的那一格**：`kind` + `content`（与 `scatter` 同一对字段）、`layer`（默认 0）、`x` 与 `y`
  （**两个都要写**——一格有两个坐标，原话里的 `x:111...` 后面的省略号我读作"还有别的字段"）、`subobject:: container::
  items:[名字,数量,…]`。位置是**固定**的（这正是它与 `scatter` 的分工：一个说"哪里"，一个说"多少"）。
* **它是第三个创建器**：地板 → **放置** → 散点。放在散点之前，占住的那一格散点就不会再落上去（与"一个格子一个
  瓦片层只放一个东西"同一条规则）；地板在它之前，所以放置的东西站在已经铺好的地板上。
* **`subobject::` 是引擎的词**：今天只有 `container::`（将来机器输入侧、需求提交箱是同一层里的别的子对象），
  别的名字**直接报错**，不会被忽略——与 `size::`、`floor::` 一样，引擎定义的表里不认识的键是错误。`items` 是"名字、
  数量"成对的扁平数组：奇数个、名字不是字符串、数量不是正整数，都在读文件时报错。
* **物品名字在这里不解析**：放在层里的数据只说名字，**世界建这一层时**才拿注册表去查（模组能改名、能加物品，
  一个内容文件不该假定另一个文件里有什么）。查不到、容器装不下、那一格在地图外、瓦片层不存在——四种都在
  **构建报告**里成句地说出来，而不是让地图悄悄少一块或者少装几件。
* **实测**（真机无头 1280×720，48 像素/格）：写一个内容包，层 `demo` 是 20×12、两层瓦片层，地板铺 `dirt`，
  再 `place_block` 一块 `warehouse:"stone"` 在 `x:4 y:8 layer:1`，装着 `items:["stone",100]`——日志
  `world: layer 1 is 20x12 with 2 tile layer(s): 241 plot(s)`（240 块地板 + **1 块放上去的仓库**），0 个错误；
  进世界视图双击那一格，上方居中的面板写着 **`STONE WAREHOUSE   100 / 100`** 与一行 **`[石头贴图] STONE   x100`**——
  装进去的东西是真的在那儿（同一屏也是 §1.31 的选中方框）。
* **验证**：`test_layer_rules` 23 → **25 用例 / 807 → 828 断言**（一条完整放置读成什么、五种写法错误各自的措辞）；
  `test_world` 13 → **15 用例 / 146 → 153 断言**（放上去的方块在那、容器里是数据说的那 7 件；装着没有的物品时
  方块照旧在、报告里点名）。套件 **31 个测试**全绿。

![place_block 放下的仓库，装着一百块石头：面板上是真的 100 / 100](../games/mine/docs/images/world_place_block_en.png)

* **设计者随后给了第一层的内容**："设置故事模式第一层在地图中间放置包含10石头的石头仓库"——`games/mine/content/layers.ecfg`
  的 `entrance` 里因此多了一段 `place_block`：`kind:"warehouse" content:"stone" layer:2 x:50 y:50`，
  `subobject:: container:: items:["stone",10]`。**中间**取的是 100×100 的第 50 列第 50 行（0..99 的中点在 49 与 50
  之间，取右边那一格），放在**瓦片层 2**——设计者随后纠正："仓库作为一个建筑应该在地板层之上"，所以这一层从
  也不会落在它身上。实测：日志 `world: layer 0 is 100x100 with 2 tile layer(s): 10021 plot(s)`（10000 块地板 +
  20 块矿石 + **1 座仓库**，`3 TILE LAYER(S)`），HUD 同步；双击地图正中那一格，面板写着 `STONE WAREHOUSE   10 / 100` 与
  `[石头贴图] STONE   x10`。

![故事模式第一层：地图正中一座装着 10 块石头的石头仓库](../games/mine/docs/images/world_story_first_layer_en.png)

### M2 交付状态（十七）：`building` 子对象、放置前的判断、定义属性与存档属性（已落地）

设计者的两段要求（§1.34、§1.35 的原话）："创建building子对象，包含对应地块的所需材料，建造时间，建筑分类（存储，
加工，开采等，后续需要），提供建造相关的接口，包含can_place等方法在放置前判断对应的位置是否符合放着的条件，例如
钻头必须放置在矿物上等"；"我们需要让地块和子对象的属性分为定义属性(例如1个仓库容量是100这一类固定属性)和存档属性
（例如一个仓库里面有什么）并让他们区分起来，其中定义属性不可以在层设置中覆盖，地图上的所有同种地块读取同一份定义
属性，参考享元设计"。

* **`building` 是一个子对象，和容器并列**：内容条目下 `building:: materials:[…] time:5 category:"extraction"`；
  地块用 `SceneTile::building()` 回答。分类是引擎的词（storage / processing / extraction），不认识的名字在读文件时
  报错——与 `subobject::` 的其它名字同一条规矩。
* **`can_place` 是放置前的询问**，在 `MineLayer` 上（它才知道地图）：格子在不在图上、瓦片层有没有、那一格是不是空的、
  以及内容自己的条件。今天唯一的内容条件是设计者给的例子：**钻头必须站在矿上**（同一格更低瓦片层里有矿），层构建时
  对钻头强制，不合就进构建报告并跳过这一块。
* **定义属性 / 存档属性按享元分开**：`TileDefinition` 是**一份共享记录**（容量、掉头、图片、挖掘力、硬度、掉落、
  `building`），活过所有层；地块实例只存自己的状态。地块通过新的 `SceneTile::definition()` 拿到那一份——固定属性
  从它读，不拷贝。**层设置写不进定义属性**：`place_block` 的 `container::` 只认 `items`，写 `capacity:` 报错。
* **设计者的四条答复**（M2.20 收尾）：① "一次完善"——**容量改成定义属性**：`Warehouse::capacity()` 现在读它那一份
  定义（`definition()->capacity`），**没有 setter 了**，容器只是按定义建出来，运行时改不动；② "等后续加入"——
  `can_place` 的更多规则等设计者给；③ "等后续开发"——建造本身（扣材料、走时间、完工）等后续；④ "完善"——
  **单测补上了**（见下）。
* **验证**：`test_mine_types` 15 → **17 用例 / 191 → 224 断言**（`building` 从数据读出来是什么；同一内容的两块地块
  `definition()` 与 `building()` 是**同一个指针**——享元；不是建筑的内容 `building()` 是空）；`test_world` 15 →
  **16 用例 / 153 → 168 断言**（`can_place` 的四类回答各自的措辞：空位、已占、出图、瓦片层不存在；**钻头要矿**
  的两条分支；层构建时对钻头强制、报告里点名）；套件 **31 个测试**全绿（release / debug / asan / tsan / server-only
  31/31、no-renderer 11/11、Ore 13/13）。

### M2 交付状态（二十八）：掉落物按物品生成（已落地，含单测与端到端实测）

设计者的两句话："drop定义里应该直接对应相关的item"、"不对，我们应该让程序直接按照item生成对应的drop"。

* **模型改了**：不再有 `drop::` 表。**掉落物是按物品生成出来的**——矿物的 `drop:` 现在写的是**物品**的名字
  （`ore:: stone::` 的 `drop:"stone"` 指的是 `item:: stone::`），钻头丢出去的那件东西**就是那个物品**：同名、同图、
  同一个 id（`types/drill.cpp` 里 `Drop` 的 kind 传的是 `ContentKind::Item`）。`content/drops.ecfg` 删掉了。
* **这正好把上一轮那个 bug 从根上解决**：拖进仓库的是**物品**（不是另一种内容），所以价格数得到它——上一轮我在
  `can_afford()` 里"同名物品与掉落物都算"的补丁**撤掉了**，价格只数物品（`mine/build_cost.cpp` 的注释写了为什么）。
* **顺带修的一处**：双击**空地**（没有容器的地方）不再清掉当前选中——设计者要的是"点别处不要取消选中"，把选中的东西
  放下的方式是**双击它自己**。清掉会让玩家在建造途中因为一次误双击丢掉正在用的仓库。
* **端到端实测**（真机无头，一条链跑通）：

```
world: selected warehouse #1 at 4,4          ← 选中装着 10 个石头物品的仓库
world: it holds 10 of 100 (1 slot(s))
world: built stone at 1,2                    ← 第一台石头钻头，用那 10 个物品付账
world: STORED item #1 STONE                  ← 它挖出来的石头被拖进仓库，×18 条，全部是 item
world: built stone at 2,5                    ← 第二台钻头，用拖进来的那些石头付账
```
* **单测**：`test_drills` 的夹具改成注册**物品**（`add_item`）并断言"丢出去的那件东西 kind 是 Item"；
  `test_content_pack` 6 张图 / 4 个地块定义（`drops.ecfg` 没了），并钉住"矿石的 drop 名字能在**物品**表里找到"；
  `test_world` 删掉那条已经过时的"掉落物也算钱"用例（它的前提没有了）。套件 **32 个测试全绿**。
* **还没做的**：`ContentKind::Drop` 这个种类与它的定义器（`read_drop_definition` / `drop_definitions` / `make_drop`）
  现在**没有内容在用了**，成了死代码——删它要动内容加载器、调试填充与若干测试，留给下一轮（先记在这里，不装作没有）。

![拖进来的石头现在是物品，第二台钻头就是用它们建的](../games/mine/docs/images/world_drop_paid_built_en.png)

### M2 交付状态（二十九）：地块的完整渲染预览，与从它取图的建筑侧边栏（已落地，含单测）

设计者原话："为地块基类添加get_preview接口，可以通过该接口获取地块的完整渲染预览，然后修改建筑侧边栏显示的建筑图标从该接口获取"
（§1.39）。

* **接口切在基类，答案留在各种地块里**：`Tile::get_preview(秒)` 返回 `TilePreview`——按绘制顺序的图片清单
  （`types/tile.h`：`PreviewImage{part, mirrored, radians, pivot}`），基类默认返回空；`SceneTile` 答自己的 `image`（并按
  `mirrored()` 决定翻转），`Drill` 在底座之上追加绕 `spin_origin` 转 `spin_angle(秒)` 的 `"top"`。**没有底座时不单独出顶部**
  ——世界视图此刻画的是回退色，预览跟着它，不发明第二种画法。
* **侧边栏只消费**：`BuildEntry` 多一个 `preview` 字段（`mine/build_sidebar.h`），`rebuild()` 用
  `make_tile(*definition, id, 0, {0,0})` 造出该条目会放置的地块再问它（`src/build_sidebar.cpp`），存 0 秒静帧；`app.cpp` 的
  图片绘制循环遍历 `entry.preview.images`，用 `image_key(kind, name, part)` 查纹理、
  `draw_quad_rotated(格子, uv, pivot, radians, 颜色)` 逐张画。**侧边栏里不再有第二个"这个建筑长什么样"的答案**：
  以后一种新的绘制方式（多张图、会转的部件）只要地块自己会答，侧边栏就画得对。
* **顺带修的页码 bug**：图标与名字两个绘制循环原先用布局槽位下标直接索引 `sidebar_.entries()`，第 2 页画的是第 1 页的条目；
  现在按 `page() * kPageSize + slot` 取并做上界判断，与模型自己的 `entry_at()` 一致。
* **单测**：`test_mine_types` 20 → 21 用例 / 244 → 256 断言（无定义、无图皆为空；有 `image` 时一张、`part` 空、`pivot` 正中、
  `set_mirrored` 后镜像、经 `const Tile&` 调用一致）；`test_drills` 7 → 8 用例 / 98 → 113 断言（底座+顶部两张、
  `part` `""`/`"top"`、`radians == spin_angle(秒)`、`pivot == spin_origin`、镜像对两张同时生效、无 `top_image` 一张、
  有 `top_image` 无 `image` 为空、无定义为空）；`test_build_sidebar` 2 → 3 用例 / 43 → 52 断言（`rebuild` 后带 `image` 的条目
  一张、无图条目为空、钻头条目两张且第二张 `part == "top"`——证明预览真的来自 `get_preview()`）。`mine_app` 在 `-Werror` 下
  零警告编译，三个测试套件全绿。
* **没做**：世界视图的地图绘制路径（`draw_world_layer`）仍按纹理分组批处理（一张纹理一次 draw call），没有改走
  `get_preview()`——改成逐地块问预览会把批处理拆散，是**下一轮**的事，先记在这里不装作没看见。

### M2 交付状态（三十）：建造中的建筑不更新、不接受交互；钻头预览带顶部（已落地，含单测）

设计者原话："钻头的预览图要带上top，以及建筑在建造过程中不应该更新/接受点击等，必须等到建造完成"（§1.40）。

* **状态放在地块实例上，不放定义**：`SceneTile::under_construction()`（`types/scene_tile.h`）是一块地自己的事——同一种建筑
  的两块地可以一块在建、一块已完成，而 `TileDefinition` 是**享元**、是所有同种地块共享的那一份记录（§1.35）。
  `BuildAnimation::start()` 真正开始扫线时置 true，`advance()` 走到 `progress() >= 1` 或 `clear()`（离开这一层）置回 false；
  `time:0` 与被忽略的 start 保持完成态。
* **建造中一律不做事**：`EntityTile::advance()` 直接返回 false（**cadence 不推进**，所以建成后的第一回合是完整周期之后，
  建造花掉的时间不算欠它的）；`SceneTile::refresh()` 跳过但**不消费 dirty**；仓库 `on_click()` 当成"点在别处"（不打开、
  已经打开的关掉）；`PointerDrag` 的仓库查找跳过建造中的仓库（拖入判定当没人接，`ReleaseResult::Left`，drop 留在原地）；
  app 的 `selected_plot()` / `select_at()` 不选中它、也不拿它当付款仓库（§1.36 的"钱从选中的仓库里出"因此不会用一栋没建完的
  仓库付账）。点击循环与拖入路径本身不用改：拦截在模型里。
* **建造中的贴图 = 完整预览按线截断**：世界层不再整块画建造中的地块（`draw_world_layer` 跳过它），扫描线那一趟
  （`draw_builds`）用 `get_preview(0 秒)` 逐张图截断绘制——钻头因此是**底座 + 顶部**的下半截而不是只有底座，镜像与旋转
  中心照旧；线上露出下面的矿/地板（没扫到的地方就是没建成）。顶部在建成前是静帧（0 秒），建完照旧用世界时钟。
* **设计者第一句的端到端证据**：`test_content_pack` 的 `the_games_own_content_is_a_pack_that_ships_its_own_art` 现在从
  **本体内容**一路断言到侧边栏条目——`content/` 里的石头钻头 → 定义 → `make_tile()` + `get_preview()` → `BuildSidebar` 的
  第一条：`preview.images.size() == 2`、第一张 `part` 空、第二张 `part == "top"`。
* **单测**：`test_mine_types` 22/272（建造中 refresh 不干活且 dirty 留着、机器不取回合也不攒时间）；`test_world` 19/194
  （扫线用例补：start 置位、半程仍置位、走完与 clear 复位）；`test_drills` 9/123（建造中 tick 不出料、建成后整周期才出料）；
  `test_warehouses` 8/138（建造中点击不打开、已打开的关掉；建造中拖到仓库格得 Left 且 drop 留在原地、建成后 Stored）；
  `test_content_pack` 18/281（上一条）。`mine_app` 在 `-Werror` 下零警告，五个套件全绿。
* **实测**（本机 Vulkan，1280×720、80 px/格，一份带本体美术的验证包）：建造中的钻头只显示扫描线以下的**底座+顶部**，
  线上是它下面的矿；点击建造中的仓库没有任何面板，建成后再点出现 `WAREHOUSE 0/50 EMPTY`；建成后钻头顶部开始转并丢出掉落物。
* **没做**：`draw_world_layer` 的**普通**绘制仍按纹理分组批处理，没有改走 `get_preview()`（只有建造中那一趟用）；没有新增截图文件。

### M2 交付状态（三十一）：修——建造菜单里选中的建筑没有高亮（已落地，实测）

设计者报的："建造菜单选中的建筑要高亮"。

* **根因是两趟绘制的顺序**：选中的方框在 `draw_build_sidebar()`（界面那一趟，字形图集）里画，建筑的贴图在
  `draw_panel_images()`（图片那一趟，每张内容图一张纹理）里画；贴图铺满整格，于是**先画的方框被后画的图标盖住**。
  本体内容都有 `image`，所以真机上选中建筑时看不到方框；没有贴图的内容（比如测试夹具）反而看得见——这正是截图里的差别。
* **修法**：方框挪进图片那一趟，在**该条目的贴图之后**画（`sidebar_.selected() == &entry` 直接比指针，页内槽位与条目下标
  仍按 `page() * kPageSize + slot` 对齐）；界面那一趟不再画第二个方框。栏底那一行的名字与材料本来是读选中项，不受影响。
* **实测**（本机 Vulkan，1280×720、80 px/格，本体美术验证包）：选中第二个钻头（`demo`）时它的格子上有一圈强调色方框，
  栏底写 `demo  COST STONE x10  5s`；改选第一个钻头（`stone`）后框跟着换，栏底写 `STONE  COST STONE x10  5s`。
* **没做**：格子里的名字仍在图标下面（视觉上被贴图盖住），本体靠栏底那一行读名字；如果需要名字浮在图标上也说一声。

### M2 交付状态（三十二）：修——建造侧边栏返回按钮随选中状态忽隐忽现（已落地，实测）

设计者报的："修复选择建筑或建造时建造侧边栏返回按钮可见性切换的问题"。

* **根因是一处提前返回**：`draw_build_sidebar()` 末尾才画 `draw_sidebar_button(layout)`，但"没选中建筑"的分支（栏底写
  `pick a building`）先 `draw_fitted(... build.none ...)` 然后 **`return`**——按钮、以及同一段里的**翻页标签**都被跳过。
  于是默认（刚展开）看不到按钮；选中建筑走正常路径，按钮出现；放下建筑后 `clear_selection()` 清空选中，下一帧又回到提前返回，
  按钮再次消失——正是设计者说的"选择建筑或建造时可见性切换"。
* **修法**：把**页码与按钮移到详情的选中分支之前**，无条件绘制；详情行仍按有无选中分别写名字/材料或 `pick a building`。
  模型与布局没动（`BuildSidebar::layout()` 两种状态本来都有 `toggle` 矩形，点击路径也一直在）。
* **实测**（本机 Vulkan，1280×720、80 px/格，本体美术验证包）：
  展开未选建筑 → `>` 在面板左上；选中 `demo` → `>` 仍在；点地图放下钻头（选中被清空）→ `>` 仍在；建造中 → `>` 仍在；
  按 B 收起 → 右边缘竖直居中的 `<` 仍在。四条展开态截图里按钮完全一样，不再忽隐忽现。
* **没做**：按钮外观/位置未改（仍是 §1.36 的小方块）；没有新增截图文件。

### M2 交付状态（三十三）：掉落物堆（已落地，含单测）

设计者原话："添加多个相同物品的靠得很近的掉落物自动合成一个掉落物堆的机制，掉落物堆和掉落物其他性质相同，但每次只能从中拖出
一个物品来"（§1.43）。

* **做法**：`Drop` 加 `count`（默认 1；`set_count` 钳到 >=1，`add` 忽略 0）——**不新增子类**，堆就是"一个大`count` 的 Drop"，
  所以位置、identity、图、可拖、不被 tick 全都原样复用。`MineLayer` 加 `kDropMergeRadius = 0.75f`、`drop(kind, id, pos, count)`
  （adopt 之后立刻尝试合并，返回最终承载 count 的那个）与 `merge_drop(Drop&)`（本层内最近的同 kind+id、存活、距离 <= 半径的
  那个；最近优先、距离相同取 serial 小者；把 count 加给目标并 destroy 被合并者；返回目标或 nullptr）。
* **谁会让它发生**：① 钻头 `throw_one()` 改走 `layer->drop(...)`，抛出即并；② `PointerDrag::end()` 在 `Left` / `Refused` 之后、
  返回之前 `merge_drop(*released)`（放回堆旁会并回去；合并后不再碰它）；③ `Stored` 不并——已经进仓库了。
* **从堆里拖一次只拿 1 个**：`PointerDrag::begin()` 发现最近的可拖实体是 `count > 1` 的 Drop 时，先把它 `set_count(count - 1)`，
  再在**同一位置裸 adopt** 一个 `count = 1` 的新 Drop 当 held（**不走** `layer->drop`，否则会立刻被并回去），抓取偏移按新 Drop 算。
  于是"原地松手并回去 / 拖远后堆+单个 / 拖进仓库只 +1"三件事都是同一个机制推出来的。
* **单测**：`test_drops` 4 → 7 用例 / 72 → 151 断言（合堆规则：同物品、不同物品、不同 kind、超距、正好在半径上、最近优先、
  死的不并、无可并不为 nullptr；从堆里拖：原地放回并回 3、拖远守恒、拖进仓库 +1、剩 1 时拖走堆本身；放开在堆旁会并、
  不同物品不并）；`test_warehouses` 8 → 9 用例 / 138 → 157 断言（堆 3 拖三次进仓库：仓库依次 1/2/3、堆 3 → 2 → 1 → 消失、
  三次都 `Stored`、最后地面 0 个实体）；`test_drills` 9 → 10 用例 / 123 → 132 断言（20 个周期：所有存活 Drop 的 count 之和 ==
  `produced()`、至少一个堆、地面 Drop 数 < 抛出数、全部 `kind == Item`；另外两个既有钻头用例改为按"物品数/存活堆"断言）。
  其余套件计数不变；全量 **debug 32/32、release 32/32** 绿。
* **实测**（本机 Vulkan，1280×720、80 px/格，本体美术验证包；起始仓库 10 石，建钻头花掉 10）：钻头 `demo`（1 秒一抛）
  5 秒建成后再跑约 9 秒，地面只有 **4 个掉落物**（按物品图的颜色连通块数；9 次抛出若不合堆应是 9 个），说明落地即并；
  对着同一个堆连拖三次进仓库，仓库面板依次 `1/100`、`2/100`、`3/100`（每次只 +1，堆一直留在地上），第四次换另一个堆再
+1 到 `4/100`，每次底部状态行都是 `STORED item #1 STONE`——**一次只拖出一个**，没有整堆进仓库。截图在
  `build/verify-shots/pile_after.png`、`pile_drag1..3.png`、`pile_drag4_other.png`（build 目录，未入库）。
* **没做**：① **堆没有数量角标**——图与单个掉落物完全一样（同一张图、同样大小），看不出堆里有几个；② **没有做堆与堆的自动
  合并**：正常玩法里堆不可整体拖动，一个堆不会自己跑到另一个堆旁边，所以不会出现"两个靠得太近的堆"；若以后有东西推着堆走
  （传送带之类），需要在移动路径上也调 `merge_drop`。

### M2 交付状态（三十四）：建筑解锁（已落地，含单测）

设计者原话："为建筑子对象添加一个unlocked共享属性，进入存档，只有解锁的建筑才会出现在建造菜单里，可以通过定义器的default_unlock
字段设置初始解锁状态"（§1.44）。范围已与设计者确认：unlocked 是**存档属性**（可版本化序列化、按 ContentRemap 读回），但游戏
本体还没有完整存档系统，所以**不落盘**；等完整存档接进来时直接写入。

* **定义侧**：`Building` 加 `default_unlock`（`types/building.h`），`building::` 里可写 `default_unlock:true|false`，不写就是
  true（老内容保持可见）；不是 bool 在读文件时报错，`building::` 表的未知字段报错里补上了它（materials, time, category,
  default_unlock）。只读 `building::` 里面，条目顶层的同名字段仍按"设计者的字段"忽略。
* **存档侧**：新类 `mine::BuildingUnlocks`（`mine/building_unlocks.h` + `src/building_unlocks.cpp`）：一个建筑内容（kind+id）
  一份 unlocked，所有实例共享；只收 `definition->building` 非空的内容，遍历顺序与建造栏相同（Structure/Machine/Drill/
  Warehouse/Floor/Ore，注册顺序）。`reset()` = 新存档按 `default_unlock` 建表；`refresh()` = id 不变的重载保留状态、新内容
  取默认、消失的丢掉；`unlocked()` / `set_unlocked()`（未知建筑 false、不改表）/ `size()` / `entries()`；`serialize()` =
  `'UNL1'` + version 1 + varint 条数 + 每行 kind/id/unlocked（全部条目）；`apply_saved(blob, ContentRemap)` = 按名字翻 id、
  只改当前存在的建筑、消失的跳过、未提到的保留默认，解析不完整就什么都不改。
* **建造栏**：`BuildSidebar::rebuild(registry, definitions, unlocks)` 只收 unlocked 的条目，类别因此只保留有已解锁建筑的
  （选中/翻页不变）。**app 接线三处**（`app.h` 的 `unlocked_`）：`open_world()` 建层前 `reset()`（新会话）；`reload_content()`
  先存 `ContentTable` + blob，load 后 `reset()` 再 `apply_saved(blob, ContentRemap::build(before, registry))`——F5 会重排 id，
  按 kind+id 的 `refresh()` 会把状态贴到别的建筑上，所以重载走按名字的路径（这也正是以后读存档的路径）；`enter_mine_layer()`
  把状态传给 `rebuild()`。sandbox 不受影响。
* **单测**：`test_building_unlocks`（新，8/100）覆盖默认值、共享、refresh 的保留/新增/删除、同注册表 blob 往返、换注册表
  （同名不同 id、顺序变化、消失与新增）的 remap 往返、空表往返，以及 12 种坏 blob 返回 false 且状态不变；`test_mine_types`
  22/281（新增 default_unlock 的读取/缺省/错值/未知字段/共享断言）；`test_build_sidebar` 4/63（locked 不出现、只有 locked
  建筑的类别消失、解锁后出现、页码与选中不受影响）；`test_content_pack` 19/295（真实 `.ecfg` 里 `default_unlock:false` 的
  端到端：定义读到 → 新存档锁着 → 建造栏空 → 解锁后出现）。其余套件计数不变；全量 **debug 33/33、release 33/33** 绿。
* **实测**（本机 Vulkan，1280×720、80 px/格，验证包 9 个 plot 定义；F6 内容列表里能看到 `drill #3 locked_by_default_copy`、
  `warehouse #3 locked_vault`、`structure #1 locked_bench` 三条锁定内容）：建造栏的 EXTRACTION 只出现 `stone` 与 `demo` 两个
  图标（`locked_by_default_copy` 不在），STORAGE 只出现 `vault_demo`（`locked_vault` 不在），只有 `locked_bench` 的 PROCESSING
  整列不出现；`demo` 不写字段（默认 true）和 `vault_demo` 显式 `default_unlock:true` 都能看到。解锁后出现的路径只有单测
  （`set_unlocked` + rebuild），真机没有解锁触发器/界面。截图在 `build/verify-shots/` 的 `unlock2_content_verify.png`、
  `unlock_extraction.png`、`unlock3_demo.png`、`unlock3_vault.png`（build 目录，未入库）。
* **没做**：① **没有落盘**——游戏还没有完整存档系统（设计者已确认），blob 与 `apply_saved()` 已就绪，接存档时直接写；
  ② **没有解锁触发器/界面**——`set_unlocked()` 留给以后的科技/需求系统；
  ③ 本体 `games/mine/content` 当时没改——后来 §1.45 把石头仓库改成了**默认锁定的建筑**（见（三十五））。

### M2 交付状态（三十五）：石头仓库成为建筑（已落地，含单测）

设计者原话："设置石头仓库为建筑，造价20石头，10s，默认不解锁"（§1.45）。

* **内容**：`games/mine/content/warehouses.ecfg` 的 `warehouse:: stone` 增加
  `building:: materials:["stone",20] time:10 category:"storage" default_unlock:false`；`image` 与 `capacity:100` 不变，
  文件头注释补了"默认锁定的存储建筑"。**没有改任何代码**：建筑字段解析、解锁状态与建造栏过滤都是 §1.44 已经落地的
  机制，这条需求是**用数据**把它们串起来。
* **效果**：新存档 `BuildingUnlocks::reset()` 后有两行（钻头 unlocked、仓库 locked）；建造栏只有 Extraction 一个类别、
  一个条目（石头钻头），Storage 整类不出现；`set_unlocked(Warehouse, stone, true)` 后 Storage 出现，条目是 stone×20 /
  10s / 仓库自己的图；再锁回去又消失。**故事层不受影响**：`place_block` 直接放内容，仓库照常放下、照常装着那 10 块石头
  （`test_layer_rules` 里补了一条断言钉住"锁定不影响直接放置"）。
* **单测**：`test_content_pack` 19/295 → 19/311（warehouse 定义多出的 building 字段、reset 后 2 行、菜单只有
  Extraction、解锁后的条目与再锁回去）；`test_layer_rules` 25/830 → 25/831（故事层那块仓库照常工作，且它在新存档里是
  锁着的）。其余套件计数不变；全量 **debug 33/33、release 33/33** 绿。
* **实测**（本机 Vulkan，本体内容、不带验证包）：F6 内容列表里 `warehouse #1 STONE WAREHOUSE` 仍在；建造栏只有
  EXTRACTION（石头钻头），**没有 STORAGE**（仓库是唯一 storage 且默认锁着）；故事层 `place_block` 放下的那块仓库在
  (50,50) 照常显示，双击出现 `STONE WAREHOUSE 10/100`——**锁定不是放置条件**。截图在 `build/verify-shots/` 的
  `stone2_content.png`、`stone2_menu.png`、`stone3_panel.png`（build 目录，未入库）。
* **没做**：不落盘、没有解锁触发器/UI（与 §1.44 一样）——仓库要等以后的科技/需求系统解锁；本轮只改内容数据与断言。

### M2 交付状态（三十六）：存档模块与 Mine 的存/读入口（已落地，含单测）

设计者原话："做存档功能，格式命名为.t2dsave，存档做成单独的模块方便多个游戏，甚至是多个机制不同的游戏复用"（§1.46）。

* **框架：容器独立成模块**。新头文件 `tile2d/include/t2d/save/archive.h`（506 行，**header-only**；CMake 里是一个
  `INTERFACE` target `t2d::save`，alias `t2d_save`）：`.t2dsave` = magic `T2DS` + 格式版本 + 游戏名 + 游戏版本 +
  chunk 表（四字符 id / 游戏自己的版本 / 长度 / CRC-32 / payload），`encode` / `decode` / `read_file` / `write_file` /
  `Writer` / `Reader` / `with_extension`；坏 magic、坏 CRC、截断、超限、重复 chunk、尾部多余字节都明确拒绝。容器不认识任何
  游戏的名字、格子或实体，第二个机制的游戏的用法在 `docs/SAVE.md`（`test_save` 里就是两个机制完全不同的游戏共用一个容器）。
* **Mine 模型**：`games/mine/include/mine/game_save.h` + `src/game_save.cpp`（99 + 575 行）——`make_game_save` 把会话
  （`META`）、注册表名字表（`CONT`）、建筑解锁（`UNLK`）、按放置顺序的地块与容器/计时/钻头产量（`PLOT`）、掉落物（`ENTT`）、
  进行中的扫描线（`BUIL`）写进六个 chunk；`load_game_save` 先完整解析、再把内容 id 按**名字**重映射、再按存档顺序
  `MineLayer::place` 重放（放置规则第二次也生效），任何一步不成立都整档拒绝并给出原因，绝不返回半座矿。复核时补了三处边界：
  只写 `alive()` 的掉落物（销毁后未 tick 的不复活）、`BUIL` 与 `PLOT` 的"建造中"严格一一对应（每块建造中的地恰好一条能恢复
  的扫描线，否则拒绝）、镜像计数在全部放置后用新入口 `MineLayer::recount_mirrored()` 重算（`place()` 掷的骰子不是存档里的）。
* **入口**：世界视图 F7 保存、F8 读取；文件默认 `save.t2dsave`（当前工作目录），`--save <path>` 改路径（`with_extension`
  补扩展名）；`--load <path>` 启动即读档、直接进入世界视图（跳过开始/会话界面），失败回开始界面并报错。读档失败不动当前
  世界：成功才替换，替换前 `building_.clear()`（旧地块还活着）、丢掉指针上拖着的掉落物，然后恢复会话/解锁/时钟/镜头、
  重建建造栏、清选中与双击；`world_.set_generator` 在启动新世界与读档后走同一个入口（`configure_world_generator()`），
  所以读档后 `[ ]` 换层仍是同一座矿的层。状态行文案 `world.save.ok/failed/no_layer`、`world.load.ok/failed/no_file` 进
  `assets/text/ui.ecfg`（en / zh-Hans / zh-Hant），底部提示行加 `F7 SAVE F8 LOAD`。
* **单测**：新 `tile2d/tests/test_save.cpp` **11 例 / 158 断言**；新 `games/mine/tests/test_game_save.cpp` **9 例 / 152 断言**
  （会话/世界/地块/容器/掉落/建造/解锁/镜头的往返与"回来再存字节相同"、换注册表按名字、缺内容/地块放不下/容器装不下/
  `BUIL` 不一致/坏容器整档拒绝、dead drop 不写、mirrored 计数重算、无层世界写出的档读不回来）；其余套件计数不变。
  全量 **debug 35/35、release 35/35** 绿（`-DT2D_BUILD_MEFEMMA=OFF` 的独立目录）。
* **实测**（本机 Vulkan，1280×720，验证包）：① F7 存出 `roundtrip.t2dsave`（4 915 字节；头 `5432 4453 0100
  0400 6d69 6e65 0100 0000 0600 0000 4d45 5441` = `T2DS` / format 1 / `mine` / game version 1 / 6 chunks / `META`），
  状态行 `SAVED 148 PLOT(S) AND 4 DROP(S)`（截图 `build/verify-shots/save_before.png`）；② 新进程 `--load` 同一文件：
  `LOADED 148 PLOT(S) AND 4 DROP(S)`，同一层同一相机，vault_demo(3,4)、demo(8,4) 两座建筑与 4 个 drop 都在（`load_after.png`），
  F8 再读一次同样成功（日志两条 load）；③ 中途建造：drill 放 2 秒后 F7，读档后 drill 是下半截+扫描线，再跑几秒完成
  （`save_mid.png`、`load_mid.png`、`load_mid_done.png`）；④ 坏档翻一位后 `--load` 被 CRC 拒绝、回开始界面并在底部显示
  `COULD NOT LOAD ... a chunk payload does not match its checksum`（`load_corrupt2.png`）；⑤ `--save .../noext` 实际写
  `noext.t2dsave`。不保存：钻头 RNG 流、界面选中/拖拽（见 docs/SAVE.md）。
* **没做**：网络同步存档、存档槽位、界面里的存档菜单（只有 F7/F8 与命令行；自动/退出存档随后在（三十七）接上）。
### M2 交付状态（三十七）：每 5 分钟自动存档 + 退出即存（已落地）

设计者原话："设置每5分钟/手动退出游戏（例如点窗口的叉）存档一次"（§1.47）。

* **计时自动存档**：`MineOptions::autosave_seconds`（默认 300 秒，0 关闭）与 `--autosave-seconds <n>`（`game_main.cpp`）；
  `MineApp::maybe_autosave(dt)` 在 `on_update()` 的世界视图这一帧走完后调用（`app.cpp`），只在 `screen_ == World` 且
  `world_.has_layer()` 时累计，其它界面清零；到时清零计时再 `save_game()`。F7、成功的 `save_game()`、`load_game_file()`、
  `open_world()` 都清零，周期从最后一次存档起算。
* **退出即存**：`on_shutdown()` 在 `batch_.reset()` 之前，若世界里还有层且 `save_allowed()`，`save_game()` 一次；窗口叉与
  `quit()`/调试 quit 都走这里，会话/内容界面（世界还在内存里）也存，开始界面没有层不存。失败只 warn，不阻止退出。
* **headless 约束**：`save_allowed()` = 窗口模式恒真；headless 只有显式 `--save`/`--load` 才为真——自动与退出存档共用它，
  截图/脚本默认不写 `save.t2dsave`。手动 F7 不受限制。
* **日志/文案**：自动触发 `T2D_INFO("autosave: ...")`、退出存档成功再一条 `T2D_INFO`；成功状态行沿用 `world.save.ok`，
  失败 `world.save.failed`；没有新增语言键。
* **验证**：不新增测试二进制（app 无单测）；`mine_game --help` 已有 `--autosave-seconds`；全量 debug 35/35、release 35/35
  绿（`-DT2D_BUILD_MEFEMMA=OFF` 的独立目录）。
* **实测**（本机 Vulkan，1280×720，验证包）：① 自动：`--autosave-seconds 2 --save build/verify-shots/auto.t2dsave`，
  进入矿后 2 秒日志出现 `autosave: 2 second(s) in the mine` + `save: 146 plot(s) and 0 drop(s)`，进程退出前文件已存在
  （`auto_shot.png`）；② 退出：`--autosave-seconds 0 --save .../exit.t2dsave`，放置 drill 后**不按 F7**直接 quit，日志
  `autosave: the mine was saved on exit` + `save: 147 plot(s) and 1 drop(s)`；`--load` 后 drill 与 drop 都在
  （`exit_after.png`）；③ headless 不给 `--save`/`--load` 时 quit 后没有 `save.t2dsave`（不污染），给了才写；
  ④ `--help` 显示 `--autosave-seconds ... (0 off; default 300)`。窗口叉与 quit 共用 `on_shutdown()`，本轮用 quit 验证的是
  同一条退出路径。
* **没做**：存档槽位、自动存档的界面开关、网络同步存档。

### M2 交付状态（三十九）：开始菜单子菜单、新建游戏名称输入与存档列表（已落地，含单测）

设计者原话："在开始游戏菜单的子菜单内添加两个选项：读取自动存档和存档列表，存档列表子菜单内展示所有存档，每个存档展开后是最近的自动存档，原来的开始变为新建游戏，并需要输入存档名称，输入框功能要完备，例如cjk字符支持，退格，tab,方向键移动输入光标等"（§1.48）。

* **菜单**：`MenuModel` 加 page（Main / StartMenu）；主菜单的 **Start Game** 进子菜单，子菜单是 **New Game** / **Load Autosave** /
  **Save List** / Back；Host/Join 仍在主菜单，沙盒没有子菜单。app 的开始界面按 page 画（同面板换标题、子菜单底部提示），
  Enter 或 Esc/Back 行回主菜单并聚焦 Start Game。
* **新建游戏**：app 加 Screen::SaveName 与 SaveNameFocus（Input/Create/Back）。`TextInput` 接 `input.text_input()`，CJK 与四字节
  emoji 直接可用；Backspace/Delete/Left/Right/Home/End 编辑，Tab/Shift+Tab 环走焦点（§1.49 改为 Up/Down 切焦点、Tab 插入制表符）；输入框画边框、文本、按 measure 前缀宽度
  画的 caret，空时 placeholder；Enter（Input 或 Create）创建，Back/Esc 返回。创建成功把 `saves/<名>/auto.t2dsave` 设为
  `active_save_path_`，用当前菜单的 mode/seed 以 Single 身份 `open_world()`，再 `save_game()` 写一份初始自动存档，进 World。
* **读取与列表**：Load Autosave 取全局最新 auto.t2dsave（空槽不算），没有则状态行 `save.load_autosave.none`；Save List 打开时
  扫描 saves/，槽位头行 + 展开后的"最近的自动存档"子行，上/下移动、Right/Enter 展开/收起、Left 折叠、子行 Enter 读取、
  Esc 回子菜单；空列表与无自动存档各有文案。读档失败不动当前世界，留在开始界面并显示原因。
* **路径**：`save_file_path()` 优先级 **--save > active > --load > 默认 save.t2dsave**；自动存档、退出存档与 F7/F8 全跟随；
  Host/Join 开始新会话时清掉 active，避免把别的槽位写坏。
* **本地化**：三语言 ui.ecfg 加 row.start_game/new_game/load_autosave/save_list/back、menu.start.title/hint、newgame.title/
  placeholder/create/hint、save.list.title/empty/recent/no_autosave/hint、save.load_autosave.none、save.name.empty/invalid/long/
  exists/failed；`test_text` 的三语言覆盖通过。
* **单测**：新 `test_text_input` 6/71、`test_save_library` 7/86、`test_save_list` 8/66；更新 `test_mine_menu` 12/274、
  `test_text` 9/439；全量 **debug 38/38、release 38/38** 绿（-DT2D_BUILD_MEFEMMA=OFF 的独立目录）。
* **实测**（本机 Vulkan，1280×720，验证包）：① 主菜单 Start Game → 子菜单 New Game/Load Autosave/Save List/Back；
  ② New Game 输入 `存档一`：CJK 正常显示、caret 在末尾；Left×2 后 caret 在“存/档”之间，Backspace 删掉“存”，Tab 把焦点移到
  CREATE（`menu_main.png`、`menu_submenu.png`、`name_cjk.png`、`name_arrow.png`、`name_backspace.png`、`name_tab.png`）；
  ③ Create 后自动写 `saves/存档一/auto.t2dsave`（10021 plots），状态行 `SAVED ...`（`newgame_world.png`）；④ 重新启动后
  Load Autosave 读回同一槽位（`LOADED 10021 PLOT(S)`，`load_auto.png`）；⑤ Save List 显示 CJK 槽位 `存档一`，Right 展开
  显示 `LATEST AUTOSAVE`，Down+Enter 读回（`save_list.png`、`save_list_open.png`）。输入框编辑/上限由 `test_text_input` 覆盖。
* **没做**：槽位删除/重命名、每个槽位的历史自动存档（只有一个 auto.t2dsave）、存档列表的鼠标点击。

### M2 交付状态（四十）：Esc 回开始菜单并存档、Tab 制表符、上下键切焦点、Wayland 原生 fcitx5（已落地，含单测）

设计者原话（四条 issue）："1) 游戏界面按 ESC 仍回到旧开始界面（Session 屏），不是新的 Start Game 子菜单；2) 按 ESC 回开始
界面时也要存档一次；3) Tab 改为输入制表符，上下方向键用于切换焦点；4) 输入框无法触发 fcitx5 中文输入。"（§1.49）

* **Esc 回开始菜单并存档**：`handle_world_input()` 的 Esc 先 `save_game()`（世界里还有层时；失败照旧在开始界面的状态行显示
  错误，但不阻止离开），再清选中/双击，`menu_.set_page(MenuPage::StartMenu)` 后 `screen_ = Screen::Start`——不再经过
  `Screen::Session`；开始界面画的就是 Start Game 子菜单，状态行显示保存结果。
* **Tab 是字符，Up/Down 是焦点**：`TextInput::insert/set_text` 与 `SaveLibrary` 的名称校验允许 0x09（tab），其它 C0 控制字符、
  换行与 DEL 仍拒绝；含 tab 的槽位可创建。名称界面 Tab 在输入框有焦点时插入制表符，Create/Back 焦点下不插入；Up/Down 在
  Input→Create→Back 间环走（Down 前进、Up 后退）。输入框把 tab 画成两个空格宽的空隙，caret 用同一展开测量（模型里仍是
  tab）；hint 三语言改成 UP/DOWN choose、TAB insert、ENTER create、ESC back。
* **Wayland 原生 IME（zwp_text_input_v3）**：GLFW 的 Wayland 后端没有 text-input，于是 Ore 自己在窗口层补上——
  `src/platform/wayland_text_input.{h,cpp}` 从 GLFW 的 `wl_display`/`wl_surface` 绑定 `zwp_text_input_manager_v3`，创建
  text input 并监听 enter/leave/preedit/commit/delete/done；`InputState` 加 `preedit()/set_preedit()/clear_preedit()`
  （`begin_frame()` 只清每帧文本，不清 preedit）。`Window::set_text_input_enabled()` / `set_text_input_cursor_rect()` 在
  所有平台可调用，非 Wayland/未编译支持时 no-op。app 只在 `screen_ == SaveName && save_name_focus_ == Input` 时 enable，
  并把输入框矩形（换算成窗口坐标）交给 IME 放候选窗；名称框把 `input().preedit()` 画在 caret 处（accent + 下划线），
  commit 后由 `input.text_input()` 进 `TextInput`。X11 仍走 GLFW 的 XIM/char callback；默认恢复 `WindowPlatform::Auto`
  （Wayland 优先），`--platform x11` 只是兜底。构建：root CMake 加 C 语言、PkgConfig `wayland-client`、`wayland-scanner`
  + wayland-protocols XML 生成协议代码，`ORE_HAS_WAYLAND_TEXT_INPUT` 控制；找不到时 no-op，不阻塞其它平台。
* **验证**：`test_text_input` 6/71 → **7/81**、`test_save_library` 7/86 → **8/92**（tab 断言与 DEL/换行仍拒绝）；其余套件
  计数不变；全量 **debug 38/38、release 38/38** 绿（-DT2D_BUILD_MEFEMMA=OFF 的独立目录）。窗口模式日志：
  `--platform wayland` 出现 `wayland text input: zwp_text_input_manager_v3 bound (version 1)` 与
  `text input object created (manager version 1)`；`--platform x11` 时窗口仍是 `(x11)` 且没有这两行（走 GLFW XIM）。
* **实测**（Wayland 会话 + fcitx5，lead 本机）：名称框聚焦日志 `enter` → `enabled`；用 uinput 注入 `nihao` + 空格，fcitx5
  经 `zwp_text_input_v3` 提交 **“你好”**（`committed 6 byte(s)`，`build/verify-shots/wl_ime_controlled.png`）。世界视图 Esc：
  日志先 `save:` 再回开始界面，`saves/存档一/auto.t2dsave` 的 mtime 更新，界面停在 START A GAME 子菜单且底部显示
  `SAVED 10021 PLOT(S)...`（`esc_after_save.png`）。名称框 `AB`+Tab+`CD` 显示为 `AB  CD`，Down 把焦点移到 CREATE
  （`tab_insert.png`、`updown_focus.png`）。`--platform x11` 仍 `(x11)` 且没有 Wayland text input 行。
* **没做**：Wayland 的 surrounding-text（不告诉 IME 周围文本，也不处理 delete_surrounding_text）；X11 之外的系统 IME
  仍是各平台自己的事。

### M2 交付状态（四十一）：科技树（内容字段、研究状态、树布局、界面、扣料/解锁、存档）（已落地，含单测）

设计者原话：见 §1.50（建造菜单的科技树按钮、入门分类、石头仓库根节点、研究消耗 20 石头、minlayer=1、research 参数、
节点位置程序计算、WASD 移动视图）。

* **内容字段**：`TileDefinition::research` + `research::` 解析（cost/parent/is_root/tree/min_layer，坏类型/未知字段拒绝）；
  石头仓库 `content/warehouses.ecfg` 加 `research:: cost:["stone",20] is_root:true tree:"intro" min_layer:1`。
* **模型**：`ResearchState`（每节点一行、RST1、按名字 remap）与 `ResearchTree`（名字唯一、parent 存在、root 无父、非 root 有父、
  无环、depth/column/row 程序布局、trees() 去重、visible/prereqs_met、edges）都进 mine_core 与 MINE_TABLE_SOURCES。
* **界面**：`BuildSidebar::Layout::tech` 在返回按钮右边；点击进入 `Screen::Research`，Esc 回世界。左侧分类（intro →
  入门科技），右侧节点图（程序布局、自下而上、同层居中）、只画两端可见的连线、颜色分已研究/可研究/前置未满足/层不够、
  选中框、底部名称/cost/min_layer/前置与 RESEARCH 按钮；鼠标点分类/节点/按钮，Up/Down 选节点、Left/Right 切分类、Enter 研究、Esc 返回，
  WASD 按 dt 平移并 clamp；节点位置程序计算为**自下而上**（root 在底、depth 越高越上、同层节点居中）。
* **增强（设计者追加，§1.50）**：节点**只显示地块自己的完整预览**（`make_tile` → `get_preview(0)`，`draw_research_images`
  在 chrome 后逐张画，方形图标节点，节点内不再写名称/层号）；树改成**自下而上**（根在图底居中、depth 越高越上、同层按出现
  顺序居中，连线从 parent 顶边到 child 底边的正交树枝；节点边框已研究金色、未研究灰色，选中只加粗；鼠标悬停浮层 tooltip
  显示名称/ROOT、cost、min_layer、前置、状态，选中节点的摘要仍在底部；RESEARCH 按钮按文字测量居中、边框留出高度；新增多节点单测（root + 3 child + 1 多父 grandchild）覆盖逐层可见与“只画两端都可见的边”。正式内容
  仍只有石头仓库一个节点。
* **研究动作**：可见+未研究+前置齐+`layer_reaches(min_layer, index)`（玩家层号 1 基；故事初始第 1 层满足 min_layer 1）；
  从 `selected_plot_to_change()` 的容器扣 cost，
  成功后 `research_.set_researched`、`unlocked_.set_unlocked`、`sidebar_.rebuild`、`save_game()`；失败给状态文案。
* **存档**：新 `RSCH` chunk（R,S,C,H，版本 1）；旧存档没有 RSCH 按无研究处理；app open_world reset / reload 按名字 / load 应用 /
  save 带上。
* **本地化**：三语言加 build.tech、research.title/category.intro/cost/min_layer/parents/research/researched/no_stock/short/
  layer/prereq/hint/close/done/root；test_text 三语言覆盖通过。
* **单测**：新 `test_research` 13/141（含多节点树与 1 基层号）、`test_research_state` 5/35；`test_game_save` 9/152 → **10/159**（RSCH
  往返与无 RSCH 的旧档向后兼容）；全量 **debug 40/40、release 40/40** 绿（-DT2D_BUILD_MEFEMMA=OFF 的独立目录）。
* **实测**（lead 本机，verify 包第 1 层）：建造侧边栏 `>` 右边出现 TECH；点击进入科技树，左侧 INTRODUCTION，右侧程序布局的
  STONE WAREHOUSE 根节点（FROM LAYER 1）；默认选中后底部显示 `COST: STONE x20` / `ROOT NODE` 和 RESEARCH；A 键按住 0.7s，
  节点随视图右移（`research_wasd_before.png` / `research_wasd_after.png`）。选中仓库有 100 石，研究后容器变 80/100、状态行
  `RESEARCHED STONE WAREHOUSE`、按钮变 RESEARCHED、存档写入 RSCH；重开 `save.t2dsave` 后仍是 RESEARCHED，存档状态行 LOADED，
  建造栏 STORAGE 分类出现已解锁的石仓库（`research_fixed.png`、`research_success.png`、`research_reload.png`、`research_storage3.png`）。
* **实测（多节点、preview、悬停、自下而上）**：临时内容包（root + 2 children + 1 多父 leaf）验证：根在底部、children 在上、
  leaf 再上一层；节点是 `get_preview(0)` 的 drill/vault 方形图标，节点内无文字；树枝是 parent 顶边到 child 底边的正交连线；
  鼠标移到节点上浮层显示名称、`COST: STONE x10`、`REQUIRES: stone`、`READY TO RESEARCH`（`icon_nodes.png`、
  `icon_nodes_hover2.png`）；边框颜色与按钮居中见 `node_borders.png`、`button_center_crop.png`。leaf 逐层研究后才从隐藏变可见
  （单测 13/141 覆盖）；正式内容仍只保留石头仓库一个节点。故事第 1 层
  （index 0）按研究按钮不再报层号不足，只按仓库里的 10 石报 `stone: 10 of 20`（`layer1_research.png`）。
* **没做**：科技树节点的鼠标拖拽/缩放、多分类的排序配置、研究完成后的通知动画。

### M2 交付状态（四十二）：内容运行时重写（数据对象、组件函数表、运行时注册/覆写、模组自定义类型）（已落地，含单测）

设计者要求把内容实现按“对象只存数据 + 类型级函数表 + 共享/实例/存档数据分层 + regist/link + dlopen 覆写”重写；不保留旧 concrete tile 类。

* **对象**：`Tile` 只保留 kind/id/layer/anchor/footprint/mirrored/definition 等核心字段和 `runtime::ObjectData`；行为全在组件函数表；删除 `SceneTile/EntityTile/Warehouse/Drill/Floor/SingleOre` 及其 `.cpp`。
* **组件**：stable ComponentTypeId/InterfaceId；`ComponentDesc`/`TileTypeDesc` C 兼容；`ComponentType` 持有 schema/构造析构/接口表；`Archetype` 计算对齐偏移；`ObjectData` 连续实例字节；函数统一 `fn(const void* shared, void* data, ...)`，data 为 self。
* **内置内容**：container/click/drag/ticker/preview/building/drill 函数表；floor/ore/warehouse/drill 内置 tile 类型；内容定义生成 per-content shared 和 archetype；`MineLayer` ticking、dragging、click、preview、build animation、save/UI 全走组件。
* **注册/覆写**：`MineModApi` v2 增加 register/find component/tile、override_component_interface；共享 RuntimeContext 在内容加载前创建，dlopen on_load 先于内容注册；active 表替换、previous 可调、已有/新对象都生效；reload 恢复原表并原地刷新。
* **自定义内容**：`TileDefinition::tile_type` 选择注册的 tile type；TileTypeDesc 可带每组件 shared；ComponentDesc 可带 C save/load；自定义组件状态进可选 `CMPT` chunk；真实 dlopen fixture 注册自定义组件/tile、shared、状态往返、覆写 preview。
* **codetab/dlopen 边界**：codetab 仍在游戏代码前合并/重定位，负责大改和非 inline 函数/vtable 覆盖；dlopen 负责运行期自定义类型和 active 接口表覆写；不能改写已链接的直接调用。
* **测试**：`test_component_runtime` 12/211、`test_content_runtime` 12/322、`test_mod_runtime` 3/61、`test_game_save` 10/160；全量 **debug 45/45、release 45/45**；code table release 1382 节 / 4248 符号 / 16601 重定位 / 2.11 MiB。
* **实测**：集成后 `mine_game --content build/verify-pack --world-view 1 --mine-layer 1` 正常加载 146 plots，窗口 smoke 通过；仓库选择/面板、建造栏、科技树、存档/读档均沿用现有行为。
* **已知限制**：自定义 shared 由 tile type 注册，内容文件目前不能逐字段配置自定义 shared；codetab 模组自定义类型注册仍走原生注册面（未来可加描述节）；自定义 CMPT 缺失/版本不一致拒绝整档。

### M2 交付状态（四十三）：2×1 任务方块 task_block、内容 `size::` 足迹与 task 组件（已落地，含单测）

设计者原话：见 §1.51（2×1 的 task_block、task 子对象处理任务系统、container 子对象接收物品输入、先做方块，任务系统之后实现）。

* **内容足迹（前置）**：`TileDefinition::width/height` 读内容条目的 `size::`（任何地块种类；默认 1×1，1..4096；
  非 table / 非整数 / 越界 / 未知字段按现有 fail 风格拒绝）；`make_tile` 的 width/height 默认 0 = 用定义尺寸、非 0 显式优先；
  `PlacedContent.width/height` 默认 0（0 = 内容定义声明的足迹，非 0 是这次放置自己说的——存档记录地块实际足迹）；
  `MineLayer::place/can_place` 共用 `footprint_of()` 解析：place 的格子、越界、重叠、报告、写格全用整块足迹，
  can_place 对整块足迹做越界与占用检查；app 的建造点击与 drill 的 build 检查都传 definitions。
* **内容**：新 `games/mine/content/task_blocks.ecfg`——`structure:: task_block::`（`image:"art/task_block.png"`、
  `tile_type:"task_block"`、`capacity:100`、`size:: width:2 height:1`）；**无 `building::`**（不进建造栏、不发明造价/时间）。
  `content/layers.ecfg` 的第 1 层 `place_block` 在 (52,50) 放下它（2×1，占 (52,50)-(53,50)，石头仓库右边隔一格；容器空）；
  **不可建造**（没有 building::，建造栏与解锁表都没有它的行）。贴图 `art/task_block.png` 为设计者提供的 128×64 图。
* **运行时**：新内置组件 `task`（`mine.component.task`）：`TaskData` 只有一个预留 `u32`，**无接口表**（interface_count=0），
  注释写明任务系统以后给它状态与行为；加入 `is_builtin_component`。新内置 tile 类型 `task_block`
  （`mine.tile.task_block`，名字 "task_block"，组件顺序 Task + Container + Drag + Preview + Building，role "task_block"）。
  内置注册从七组件/四类型改为八组件/五类型；`capacity` 的读取从只在 `warehouse::` 放宽到所有地块种类。
* **测试（本机实跑，debug）**：`test_content_runtime` **12 用例 / 351 断言**（八组件/五 tile 类型、task 名字与
  sizeof(TaskData) 与无接口、task_block 组件顺序与 role、重复注册 13 条错误；原 12/322）；`test_mine_types`
  **13 / 171**（size:: 2×1 生效、默认 1×1、make_tile 用定义尺寸而显式 3×2 仍优先、非 table/1.5/0/-1/4097/未知字段被拒）；
  `test_world` **21 / 225**（2×1 定义放置占两格、第二格再放被拒、can_place 整块足迹越界报 8x8、显式尺寸优先；
  task_block 2×1 + 容器拖入）；`test_content_pack` **19 / 345**（本体包 7 张图 / 5 个地块定义，task_block 的
  image/tile_type/capacity/2×1、make_tile 的 2×1 足迹与容器 add/拖入；第 1 层 `place_block` 2 条——仓库 + (52,50)
  的 2×1 任务方块；不可建造：解锁表 2 行没有它、任何建造分类都不出现它；原 19/335）；`test_layer_rules` **25 / 840**
  （本体第 1 层：10000 地板 + 矿 + 2 个放置地块，任务方块在 (52,50)-(53,50) 是同一 plot、width 2、有 task 组件与
  空容器、`building()==nullptr`、两格下都有泥地；原 25/831）；`test_game_save`
  **10 / 178**（存档场景加 2×1 task_block + 容器物品：读回宽度 2、第二格仍是它、容器内容回来；原 10/160）；
  `test_warehouses` **7 / 114**（"别种内容上的 capacity 被忽略"改为 floor 上的 dig_power，并注明 capacity 现在
  对所有地块种类生效）。本次验收的 **全套 45 个测试 debug 45/45、release 45/45 全绿**。
* **没做（当时的明确留白；§1.52 / M2（四十四）已实现）**：任务系统本身——当时没有任务表、任务状态机、进度、奖励或 UI，task 组件只有预留数据块；
  task_block 不进建造栏、没有解锁行（没有 `building::`）——它由第 1 层的层数据放在 (52,50)，不是玩家建造的。

### M2 交付状态（四十四）：任务系统——`tasks::` 数据、container 交付、点击任务面板、TASK 存档（已落地，含单测与无头冒烟）

设计者原话见 §1.52。

* **任务数据**：`TileDefinition.tasks` 读内容条目的 `tasks::`（顺序即执行顺序；只认 `type`/`item`/`count`，`type` 当时只有 `"deliver"`（§1.53 增加 `"rate"`），
  `item` 必须是名字、`count` 必须大于 0，最多 8 条；坏类型/缺字段/未知字段/第 9 条都拒绝）。游戏本体
  `content/task_blocks.ecfg` 绑两条：`first_delivery` 10 石头、`second_delivery` 25 石头。
* **运行时**：`kMaxTaskSteps`/`kTaskTypeDeliver`、`TaskStep`/`TaskShared`/`TaskData`/`TaskFunctions`（count/current/step/advance）；
  `kTaskInterface`；`settle_tasks(ObjectData&)` 把 container 里当前步的物品正好消费 count 个并推进，直到某步不满足为止。
  `Tile` 增 `has_task()/task()/run_tasks()/set_task_completed()/task_completed()`；`drag_receive`、`on_click`（covers 且非建造中）、
  `MineLayer::build` 的 `place_block` 填充之后、读档恢复容器与 TASK 之后都会结算。task_block 的 tile 类型组件改为
  Task + Container + Click + Drag + Preview + Building（6 个）。
* **UI / 本地化**：`app.h` 新增 `task_panel()`/`corner_task_panel()`/`draw_task_panel()`；单击 task 方块在右下角画两行
  （`TASK 当前/总` + `物品 已有/需要`；完成 `ALL TASKS DONE`、无任务 `NO TASKS`）；图片 pass 跳过 task 方块的面板。
  `assets/text/ui.ecfg` 三语言加 `world.task.progress/deliver/done/none` 与 `content.name.structure.task_block`。
* **存档**：可选 `TASK` chunk（plot 下标 + completed）；旧存档没有则从 0；下标越界/指向非 task 地块/重复/版本不符整档拒绝，
  completed 超过本次任务数时夹到总数并写 `report.warnings`（docs/SAVE.md）。
* **截图用 demo 包**：`games/mine/tests/data/task_demo/`（`pack.ecfg` + `layers.ecfg`，两层 16×9，`task_progress` 26 石头、
  `task_done` 40 石头，方块在 (7,4)，排在游戏本体 `entrance` 之后即 index 1/2；只用于截图，不进本体内容）。
* **无头冒烟（本机实跑）**：
  `cd /mis/oredusty/tile2d && ./build/mine/debug/games/mine/mine_game --headless --frames 3 --size 1280x720 --content games/mine/tests/data/task_demo --world story --world-view 1 --mine-layer 1 --screenshot /tmp/task_demo_smoke.png`
  → 退出码 0；日志 `content: ... 3 story layer(s), 0 error(s)`、`world: layer 1 is 16x9 with 3 tile layer(s): 145 plot(s)`、
  `world: layer 2 ... 145 plot(s)`（145 = 144 地板 + 1 座 2×1 任务方块；146 cells 也说明是 2×1），截图文件生成。
* **测试（本机实跑，debug）**：新增 `test_tasks` **8 用例 / 103 断言**（tasks 解析与拒绝、建出 task_block 的链、容器+拖动 6/10→
  完成、按顺序交付不提前消费、点击结算、place_block 初始物品结算、set_task_completed/clamp、解析不到的 item 永不满足）；
  `test_content_runtime` **12 / 369**（原 351：task 接口、6 组件、13 条重复注册）；`test_content_pack` **19 / 366**（原 345：
  定义两条任务、plot 的 has_task/has_click/step id）；`test_game_save` **12 / 202**（原 178：TASK chunk、旧存档无 chunk、
  非 task/重复/越界/版本拒绝、clamp+warnings）；`test_layer_rules` **25 / 852**（原 840：本体第 1 层 task().count()==2、
  step(0) 是 deliver stone 10，容器 add 10 + run_tasks 后 current 1）。**全套 46 个测试 debug 46/46、release 46/46 全绿**。
* **截图证据**：![任务进度](../games/mine/docs/images/task_block_progress_en.png) 与
  ![任务完成](../games/mine/docs/images/task_block_done_en.png)。
* **没做（明确留白；§1.53 已补 `rate`）**：当时只有 `deliver` 一种任务类型；没有奖励/解锁联动、没有任务刷新/多分支/放弃、面板是只读的（没有“领取”）。
  任务系统的服务端权威与多人同步沿用现有会话模型，不在本期。

### M2 交付状态（四十五）：第二种任务类型 rate——滑动窗口、实测速率、按速率交付（已落地，含单测与无头冒烟）

设计者原话见 §1.53。

* **数据**：`tasks::` 支持 `type:"rate"` + `item` + `rate`（件/秒）+ 可选 `window`（秒，默认 1.0）；rate 不接受 count、
  deliver 不接受 rate/window，未知字段按类型报出允许字段。`TaskSpec` 加 `rate/window`；解析时算出 `ceil(rate*window)`
  （至少 1 件）。
* **运行时**：`kTaskTypeRate`、`kMaxTaskWindowEntries=32`、`TaskDelivery`；`TaskData` 从 2 个 u32 变成
  `completed/reserved/entries/recent[32]`；`TaskFunctions` 加 `window_progress(now)`/`record(kind,id,amount,now)`
  （只记当前 rate 步、满 32 条时并入最新一条不丢量；`advance` 清空窗口）。`settle_tasks(ObjectData&, f32 now)`
  按类型分派：deliver 数容器、rate 问窗口；达标时都正好 take `count` 件再 advance，超出部分留在容器。
  `MineLayer::clock_seconds()`（`tick(dt)` 推进、负数夹 0、不计入 tick 返回值）；`Tile::note_delivery` 记窗口，
  `drag_receive` 先 note 再 settle，`place_block` 的填充也 note（初始库存算窗口内的一次性输入）。
  `tile_runtime.cpp` 在 rate 步写入 rate/window 与 `ceil(rate*window)`，并在任何一步的 count 超过 container 容量时
  报 T2D_ERROR（该步永不完成但不静默跳过）。
* **存档**：（**后来变了**：`TASK` 升到版本 2，窗口与 held 都会保存并在读档后继续，见（四十七）与 §1.55。）
  当时 `TASK` chunk 不变、只存 completed；rate 的滑动窗口是实时状态、不写档，读档后窗口为空、容器物品保留。
* **面板 / 本地化**：`task_panel` 对 rate 步显示 `物品  实测速率 / 要求速率 PER S`（三语言
  `world.task.rate`）；补 plain `content.name.task_block`（demo 的 machine:: 用，游戏本体仍由 kind 专属键优先）。
  （**后来变了**：rate 步有 `hold` 时面板多一行持续进度，见（四十六）与 §1.54。）
* **demo 内容包**（`games/mine/tests/data/task_demo/`，只用于截图/冒烟，不进本体）：新增 `rate_block.ecfg`
  （`machine:: task_block::`，容量 100、2×1、`rate:3 window:5` → 15 件）与自带 `art/task_block.png`；
  `layers.ecfg` 追加 `rate_progress`（10 石头 → 实测 2.0/3.0 每秒、TASK 1/1）与 `rate_done`（15 石头 → 正好达标，
  TASK 1/1、ALL TASKS DONE），排在原两层之后即 index 3/4。
* **测试（本机实跑，debug）**：`test_tasks` **16 用例 / 188 断言**（原 8/103；新增：rate 解析与 ceil(3*5)=15、
  window 默认 1 秒与按类型的拒绝、Task::step 的 rate/window/count、1 秒窗口的实测与 1.5 秒后滑出再交付完成、
  2 秒窗口的达标/过期、deliver→rate→deliver 混合链按序不提前消费、层时钟只随 tick 前进且不回退、读档式“容器直填不算窗口、
  note 后才完成”、放不下的 rate 步永不完成）；`test_content_runtime` **12 / 370**（原 369：TaskData 尺寸断言随窗口历史更新）。
  其余计数不变（`test_content_pack` 19/366、`test_game_save` 12/202、`test_layer_rules` 25/852）。**全套 46 个测试 debug 46/46、
  release 46/46 全绿**。
* **无头冒烟（本机实跑）**：`--content games/mine/tests/data/task_demo --world story --world-view 1 --mine-layer 3`（新
  `rate_progress`）与 `--mine-layer 4`（`rate_done`）各跑 3 帧 1280×720 → 退出码 0；日志 `content: ... 5 story layer(s),
  0 error(s)`、`world: layer 3/4 is 16x9 with 3 tile layer(s): 145 plot(s), 146 cell(s)`，截图生成。
* **截图证据**：![速率任务进行中](../games/mine/docs/images/task_rate_progress_en.png) 与
  ![速率任务完成](../games/mine/docs/images/task_rate_done_en.png)。
* **没做（明确留白）**：rate 的窗口仍是单次输入历史，不做长周期统计/奖励；没有“速率不够”的失败态（窗口滑出只是回到 0）；
  本体内容暂没有 rate 任务（设计者在 `tasks::` 里写 rate 步即可用，demo 已示范）。

### M2 交付状态（四十六）：rate 的 hold 持续判定——连续保持、面板第三行、demo 持续层（已落地，含单测与无头冒烟）

设计者原话见 §1.54。

* **数据**：rate 步新增可选 `hold`（秒，≥0，默认 0）；`TaskSpec.hold`、`TaskStepView.hold`、`TaskStep.hold`。
  deliver 不接受 hold；rate 的允许字段变为 type/item/rate/window/hold，负数/非数字按现有 fail 风格拒绝。
* **运行时**：`TaskData.held`（放在 reserved 与 entries 之间）；`TaskFunctions` 加 `held()` 与 `tick(now, delta)`：
  当前 rate 步条件成立时 held 累加该帧秒数，条件不成立立刻归零；`advance` 清窗口与 held。`settle_tasks` 的 rate
  分支在 hold>0 时要求 `held >= hold`。`MineLayer` 新增 task 地块列表，tick 里先 `task_tick(delta)` 再 `run_tasks()`
  （跳过建造中），**不计入 tick 返回值**；`Tile::task_tick` 走层时钟。（**后来变了**：hold 与窗口由 `TASK`
  版本 2 保存、读档后继续，见（四十七）与 §1.55；当时是不写档、读档后为 0。）
* **面板 / 本地化**：hold>0 时 `task_panel` 在 rate 两行之后再画一行 `HOLD {:.1f} / {:.1f} S`（三语言
  `world.task.hold`；zh 为“已持续/已持續 … 秒”）；hold=0 的内容仍是两行。
* **demo 内容包**：`rate_block.ecfg` 的 feed 加 `hold:2`；`layers.ecfg` 追加 `rate_hold` 层（20 石头，条件成立、
  HOLD 从 0 累计，排在 rate_done 之后即 index 5）。现有 rate_progress（10 件条件不成立：HOLD 0.0/2.0）与 rate_done
  （15 件条件成立：约 2 秒后自动完成）保持不变，只多了 hold 行。
* **测试（本机实跑，debug）**：`test_tasks` **20 用例 / 238 断言**（原 16/188；新增：hold 解析生效/默认 0/0 合法/
  负数与非数字拒绝/deliver 写 hold 拒绝、Task::step 的 hold 与 held 初值、rate 3/s window 1 hold 2 连续交付 4 次×0.5 秒
  后 held 到 2.0 时结算（正好消费 3 件、窗口与 held 清空）、条件中断（tick 超过窗口）held 立刻归零且不完成、再交付
  从零重新累计）；其余计数不变。**全套 46 个测试 debug 46/46、release 46/46 全绿**。
* **无头冒烟（本机实跑）**：demo 包 `--mine-layer 3 / 4 / 5` 各 3 帧 1280×720 → 三次退出码 0；日志
  `content: ... 6 story layer(s), 0 error(s)`，`world: layer 3/4/5 is 16x9 with 3 tile layer(s): 145 plot(s), 146 cell(s)`。
* **截图证据**：![速率任务进行中](../games/mine/docs/images/task_rate_progress_en.png)（重生成）、
  ![速率任务完成](../games/mine/docs/images/task_rate_done_en.png)（重生成）、
  ![速率任务持续中](../games/mine/docs/images/task_rate_hold_en.png)。
* **没做（明确留白）**：当时 hold 不跨读档保留（**后来由（四十七）补上**）；没有“条件被打断”的提示动画；demo 只用于截图，不进本体内容。

### M2 交付状态（四十七）：hold 与 rate 窗口进存档——TASK v2、剩余秒数、旧档兼容（已落地，含单测）

设计者原话见 §1.55（commit 由 lead 统一执行）。

* **`TASK` chunk 版本 2**（`game_save.h: kTasksChunkVersion = 2`）：count u32；每条 plot u32 + completed u32 +
  held f32 + entries u32；随后 entries 条 remaining f32 + amount u32。窗口只写**当前 rate 步**的（保存时按
  `layer.clock_seconds()` 算 remaining，丢弃 ≤0 的）；deliver 步写 held 0、entries 0。其它 chunk 版本不变。
* **保存/读取**：`game_save.cpp` 直接读内置 `TaskData`（与 PLOT 写内置组件字段同一条规矩），写入 v2；
  读取接受版本 1 与 2，v2 校验 held 有限且 ≥0、entries ≤ `kMaxTaskWindowEntries`、每条 remaining 有限且 >0、
  amount >0、窗口只属于 rate 步；坏记录整档拒绝。读档恢复 `at = remaining - window`（见 §1.55 ②），顺序在
  容器恢复之后、settle 循环之前，所以“存档前刚好够 hold”会在读档时立即完成并正确消费。
* **测试（本机实跑，debug）**：`test_game_save` **17 用例 / 263 断言**（原 12/202；新增 5 个用例：半程 hold
  续跑、完成态往返、v1 兼容、v2 坏记录拒绝（10 种）、纯 deliver 往返）——半程用例用 rate 3/s window 5 hold 2、
  20 石头（窗口需 15）：tick 0.8 s 存档，读档后 held≈0.8（1e-4 容差）、窗口仍 20 件、容器 20 件；再 tick 1.3 s
  后完成、窗口/held 清空、容器正好剩 5。`test_tasks` 仍 20/238。**全套 46 个测试 debug 46/46、release 46/46 全绿**。
* **文档**：`docs/SAVE.md` 的 TASK 行与段落重写为 v2（格式、remaining 约定、v1 兼容、读档顺序）；`docs/RUNTIME.md`
  TaskFunctions 段落与 `components.h` 注释同步；`docs/MODS.md` tasks:: 行末尾改成“会随存档保存”；§1.53 ③、
  §1.54 ④、M2(45)、M2(46) 的“不写档”说法改为指向 §1.55。
* **没做（明确留白）**：窗口历史仍只保留最近 32 条（满时并入最新一条不丢量）；不存层时钟（不需要）；
  其它 chunk 的格式/版本不动。

### M2 交付状态（四十八）：悬停框按地块足迹显示——2×1 任务方块整个框住（已落地，含无头输入冒烟）

设计者原话见 §1.56。

* **改动**：`src/app.cpp` 的 `draw_world_overlay` 里，悬停框从"按 `world_pointer_` 的格子画 1×1"改为：
  `world_.layer().top_plot_at(*world_pointer_)` 有地块 → `batch_->draw_rect_outline(plot_box_on_screen(*plot),
  2.0f, kPalette.accent)`（整个 footprint，与选中框/建造扫描线同一个 helper）；空格仍画原来的单格框。
  注释同步改为"指针标记的是它下面的整个地块（没有地块时才是格子）"，引用 §1.56。
* **不变**：1×1 内容仍是一格框；`select_at`、底部 HUD 文字（仍按指针所在格说 "CELL x,y …"）、面板逻辑、
  沙盒/试玩视图的按格指针框均未动。`draw_world_overlay` 之外的代码没有改。
* **验证（本机实跑）**：debug 构建 exit 0，`build/mine/debug` ctest **46/46**；release 构建 exit 0，
  `build/mine/release` ctest **46/46**（本任务不新增单测：悬停框是纯绘制路径，没有可断言的 CPU 状态；
  `test_render_offscreen` 等既有测试不变）。无头 + 输入服务器冒烟：`--headless --frames 100000 --size
  1280x720 --content games/mine/tests/data/task_demo --world story --world-view 1 --mine-layer 1
  --input-server 7792`，依次发 `mouse move 640 360`、`shot /tmp/hover_smoke.png`、`quit` 均回 `ok`，
  退出干净、截图生成；图里悬停框正好框住 (7,4)-(8,4) 的 2×1 任务方块，HUD 仍是 `CELL 8,4 structure #1
  TASK BLOCK 2x1 AT 7,4`（指针落在第二格，框覆盖两格）。**最终截图由 lead 用真实输入重新生成**：
  `task_block_hover_en.png`（真实游戏里悬停在任务方块上的 2×1 框）与其余五张任务截图（文件名不变，
  因悬停框/面板变化而重生成）。
* **截图证据**（真实游戏第一个故事层，指针停在 (52,50) 的任务方块上、未点击：悬停框覆盖 (52,50)-(53,50)
  两格，HUD 仍是 `CELL 52,50 structure #1 TASK BLOCK 2x1 AT 52,50`）：
  ![悬停框覆盖整个 2×1 任务方块](../games/mine/docs/images/task_block_hover_en.png)
* **没做（明确留白）**：不改按格指针框的沙盒/试玩视图；不做地块悬停时的名称浮层（HUD 已列出指针所在格
  与地块名）。

### M2 交付状态（四十九）：sys_building 中间方块、完成事件表、旧建造机制移除与存档双向兼容（已落地，含单测与无头冒烟）

设计者原话见 §1.57。

* **新机制（任务 L/M/N/O 的落地）**：`sys_building` 是系统内置的第 6 个 tile 类型（组件表只有 `sys_building`，
  `kSysBuildingKind` 保留 Structure、`kSysBuildingContentId = kMaxContentId - 1`，没有内容包定义、没有 `ContentKind`
  条目）。`MineLayer::place_sys_building(registry, definitions, where, seconds, report)` 在层里先建好目标（`make_tile`、
  钻头周期、随机镜像）并挂在 `build_targets_`，再把 `sys_building` 放在目标的格子上；`seconds` 必须有限且 ≥ 0
  （负数/非有限拒绝），`0` 秒立即完成（直接返回目标）。`build_target(const Tile&)` 取目标；
  `sys_building()` 返回 `SysBuilding`（`elapsed/seconds/progress/finished/advance/set_elapsed`）。
* **动画与完成**：`MineLayer::tick(dt)` 在任务地块之后推进每个 `sys_building`（副本遍历，`advance(max(0,dt))`，
  不计入返回值）；完成时先 `events_->fire(kBuildCompletedEvent, target->definition()->name, plot.anchor())`，再
  `finish_sys_building`：目标以同一 serial、同一批格子（网格 ref 改写为目标 kind/id）、同一 footprint 换上去，
  ticking/task 列表就位（目标在 spawn 时已配置，落成后首 tick 从整周期开始），`sys_building` 销毁。
  `build_target`、ticking/task 计数、镜像数在换牌时保持一致（`test_sys_building` 9/169 覆盖）。
* **事件表**：新 `include/mine/events.h` + `src/events.cpp`（进 `mine_core` 与 code table 源列表）：
  `kBuildCompletedEvent = "build.completed"`；`EventTable::submit` 接受 `void()` 与 `void(std::string_view info,
  GridPos position)` 两种触发器；`fire` 先拷贝匹配项再按提交顺序执行（触发器里再 submit 只影响下一次），返回执行数；
  `trigger_count`/`clear`；空函数指针忽略。事件表是**整局游戏一张**：`ContentPipeline` 的 `RuntimeContext` 持有
  `shared_ptr<EventTable>`（`events()`/`event_table()`，跨 F5 重载存活；Task P 落地）；`MineWorld`/`MineLayer` 默认
  各有一张（独立测试用），游戏里 `open_world` 与 `load_game_file` 后调用
  `world_.use_events(content_.runtime()->event_table())`（已有层一起换表）；app 的 `log_build_completed`
  （`world: built {} at {},{}`）在 `on_start` 首次 `load_content()` 后由 `install_event_triggers()` 提交一次，
  触发器**不存档**。`test_events` 8/43（Task P/Q 增补后 **14/87**，带 context 形状、`remove_context` 与 mod C 接口见（五十））。
* **玩家流程与绘制**：建造点击改走 `place_sys_building`（`can_place`/`can_afford`/`pay_for` 不变），日志放置时
  `world: building <name> at x,y (<seconds>s)`、完成时由触发器写 `world: built ...`；`MineApp::building_`、
  `on_update` 的 `building_.advance` 与各 `building_.clear()` 删除。`draw_world_layer` 跳过 `is_sys_building()`；
  `draw_builds` 遍历层里的 `sys_building` 画扫描线（目标 `get_preview(0)` 截断、`plot_box_on_screen(*plot)`、
  `progress()`）；overlay 扫描线同样按 `sys_building`；HUD 特判显示目标内容/footprint/锚点/百分比
  （`world.cell.building`，en/zh-Hans/zh-Hant 在 `assets/text/ui.ecfg`）。`selected_plot`/`select_at`/`pointer_drag`
  的 `under_construction` 判断删除——`sys_building` 没有 container/drag，自然选不中、收不到拖入。
* **旧机制移除**：删 `include/mine/build_animation.h`、`src/build_animation.cpp`；删 `BuildingShared/BuildingData/
  BuildingFunctions`、`building_under_construction/building_set_under_construction/kBuildingFunctions`、
  `kBuildingComponent/kBuildingInterface`、`Tile::building_functions/under_construction/set_under_construction` 及
  `on_click/refresh/advance` 里的判断、`RuntimeTileDefinition::building` 与 `shared_for`/`builtin_shared` 的 building 项、
  `GameSaveData.builds` 与 `make_game_save` 的 `builds` 参数。内置注册终态：组件 **8**（container/click/drag/ticker/
  preview/drill/task/sys_building）、tile 类型 **6**（floor/ore/warehouse/drill/task_block/sys_building）
  （generic structure `{preview}`、machine `{ticker,preview}`），重复注册错误 14（`test_content_runtime` 12/392）。
* **存档**：`PLOT`/`BUIL` 字节布局不变——`sys_building` 写目标的 kind/id 与 ticking/drill/container 状态、
  `under_construction=true`、anchor/尺寸/mirrored 取 sys 地块；`BUIL` 写 `(plot index, elapsed, seconds)`。读档：先读
  `BUIL` 预校验下标/重复，再逐条重建（有 BUIL → 要求 under_construction、`0<=elapsed<seconds`、seconds>0，
  `place_sys_building(seconds)` + `set_elapsed` + 镜像同步 + 按保存值核对并恢复目标的 ticking/drill/container；
  没有 BUIL 的 under_construction 地块拒绝；普通地块照旧 `place`）。`TASK`/`CMPT` 按 PLOT 下标写读，拥有者解析到
  `sys_building` 的目标（读写/结算都在目标）；读档后的结算循环对每个地块的拥有者跑一次（目标也在内）。`docs/SAVE.md`。
* **测试**：`test_events` 8/43、`test_sys_building` 9/169 新增；`test_game_save` 17/263 → **19/334**（新增
  `a_build_in_progress_resumes_after_a_load_and_completes_with_its_event`、
  `a_building_is_saved_exactly_as_the_old_format_wrote_it`；`a_save_whose_build_records_disagree_with_its_plots_is_refused`
  补全 elapsed==seconds、elapsed>seconds、elapsed<0、seconds==0 的拒绝；`a_save_whose_plots_no_longer_fit_is_refused`
  编辑 PLOT 时把 BUIL 清成 0）；`test_content_runtime` 12/413 → 12/392（去 building，单测改为
  `sys_building_times_the_sweep_and_says_when_it_is_done`）；`test_world` 21/230（sweep 测试改写为层内 sys_building）、
  `test_drills` 10/136（建造中的钻头不 tick、落成后整周期）、`test_warehouses` 7/114（点击/拖入阻挡改为 sys 仓库场景）、
  `test_tasks` 20/235、`test_mine_types` 13/169（去旧状态）、`test_mod_runtime` 3/61。debug 构建 exit 0，
  `build/mine/debug` ctest **48/48**；release 构建 exit 0，`build/mine/release` ctest **48/48**（本机实跑）。
* **demo 与冒烟**：新 `games/mine/tests/data/build_demo/`（`pack.ecfg` + `layers.ecfg`，不进本体内容）：一层 16x9
  `build_showcase`（index 1）：泥地、(5,4) 层 2 石仓库装 10 石、(9,4) 层 1 石矿；`--content games/mine/tests/data/build_demo
  --world story --world-view 1 --mine-layer 1` 无头冒烟退出 0，日志 `content: ... 2 story layer(s), 0 error(s)`、
  `world: layer 1 is 16x9 with 3 tile layer(s): 146 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`（144 地板 + 仓库 + 矿）。
  用法：双击 (5,4) 选仓库 → B → extraction 石头钻头 → 点 (9,4) 矿石格（造价 10 石正好由仓库付、建造 5 秒）→
  中途截 `sys_building` 进度、完成日志后截钻头。
* **无法避免的限制（明确留白）**：
  - 事件表触发器**不入档**：app 的 `log_build_completed` 在启动时提交一次（整局一张表，跨新 world/读档/换层都在），
    模组的触发器在 `on_load` 提交、由 mod 宿主在卸载前 / `on_load` 失败时移除；触发器是代码，不是存档数据（见（五十））。
  - `sys_building` 不走进内容表：`CONT` 里不会出现它，`PLOT` 写的是目标身份；它完全由 `BUIL` 配对派生，
    所以单独把 `under_construction` 位改掉或删掉 BUIL 的存档会被整档拒绝，而不是"降级成普通地块"。
  - 半建目标的 `TASK`/`CMPT` 写到目标上（PLOT 下标仍指 `sys_building`）；目标上的自定义组件在读档的 CMPT 阶段恢复，
    构建时的初始状态（spawn 默认值）不会先跑一次 read 之外的回调。
  - `sys_building` 的绘制是"线以下目标预览"的截断，不新增渲染特性；主体没有自己的贴图（没有内容定义，也就没有图片）。
  - 旧构建当然不认识 `build.completed` 事件（它只认识自己的 BuildAnimation）；兼容性只在存档字节层面成立。
  - demo 层只用于截图/冒烟，不是本体内容；HUD 的 `world.cell.building` 只加在 `assets/text/ui.ecfg` 的三语言表里。
* **截图证据**（lead 用真实输入生成，文件名固定）：
  ![sys_building 建造中](../games/mine/docs/images/sys_building_progress_en.png) 与
  ![sys_building 完成后的目标](../games/mine/docs/images/sys_building_done_en.png)。
### M2 交付状态（五十）：事件表的 C 接口（mod API v3）、整局一张表与触发器生命周期（已落地，含单测）

设计者原话见 §1.58。

* **EventTable**（`include/mine/events.h`、`src/events.cpp`）：新增 `ContextVoidTrigger`/`ContextInfoTrigger` 与
  `submit(event, trigger, context)` 两个重载；`fire` 四种形状按提交顺序混跑（context 原样交回）；`remove_context(void*)`
  只删带 context 且匹配的条目、保持其余顺序、返回删除数（null context 与无 context 触发器不动）；空函数指针四种形状
  都忽略；`trigger_count` 计入全部形状；`fire` 仍先拷贝匹配项。`test_events` 8/43 → **14/87**（新增：四种形状混合顺序
  与参数、只删自己的且保序/可重新提交、null context 不删任何东西、context 触发器里 submit 下次才跑、context 空指针
  忽略、clear 也清 context 触发器）。
* **整局一张表**（`include/mine/runtime/runtime_context.h`、`include/mine/world.h`、`src/world.cpp`、`include/mine/app.h`、
  `src/app.cpp`）：`RuntimeContext` 持有 `std::shared_ptr<EventTable>`（`events()` 两重载 + `event_table()`），随
  `ContentPipeline::runtime_` 跨 F5 重载存活；`MineWorld::use_events(shared_ptr<EventTable>)`（null 给新表、已有层立即
  `layer_->use_events`），默认仍自建一张；app 的 `install_event_triggers()` 改为提交到 `content_.runtime()->events()`
  并在 `on_start` 首次 `load_content()` 后调用一次（app.cpp:311）；`open_world`（app.cpp:1337）与 `load_game_file`
  （app.cpp:1475）改为 `world_.use_events(content_.runtime()->event_table())`，不再重新提交。`test_sys_building`
  9/169 → **10/187**（换表后旧表触发器不再被调、新表被调、触发里 submit 语义不变、旧表计数不受影响、null 表自建且与层
  共享）。
* **mod API v3**（`include/mine/mod_api.h`）：`kModApiVersion = 3`（:33）；新增 `MineEventTriggerFn = void (*)()`、
  `MineEventInfoTriggerFn = void (*)(const char* info, i32 x, i32 y)`、`kModBuildCompletedEvent = "build.completed"`
  （:40-44）；`MineModApi` 末尾追加 `submit_event_trigger`（:90）与 `submit_event_info_trigger`（:92）；`using t2d::i32`；
  版本 2 的模组被 `abi_version` 明确拒绝。
* **ModHost**（`include/mine/mod_package.h`、`src/mod_package.cpp`）：`Slot::event_triggers` 持
  `std::vector<std::unique_ptr<EventTrigger>>`（record 地址稳定，即事件表 context）；`api_submit_event_trigger` /
  `api_submit_event_info_trigger` 用 `loaded_slot`（只在 `on_load` 内，记 "only allowed from on_load()"）、校验 runtime
  context / 空事件名 / null 回调，record 先 make_unique 再以 raw 指针作 context 提交；`event_trigger_plain` /
  `event_trigger_informed` 静态适配器（informed 把 `string_view` 先拷成以 0 结尾的 `std::string` 再调 C 回调，x/y 转 i32）；
  `remove_slot_event_triggers` 在 `unload()` 里每个 slot 的 `on_unload` 之后、`module.reset()` 之前调用（mod_package.cpp:582），
  也在 `load_native()` 的 `on_load` 返回非 0 失败分支里、`restore_slot_overrides` 之后关库之前调用（mod_package.cpp:643）；
  `ModContext` 语义不变（仍只在 `on_load`/`on_unload` 期间有效），C 回调不带 self。
* **夹具与测试**（`tests/mods/example_runtime/native.cpp`、`tests/mods/example_runtime/mod.ecfg`、
  `tests/mods/example_native/mod.ecfg`、`tests/CMakeLists.txt`、`tests/test_mod_runtime.cpp`、`tests/test_mod_package.cpp`）：
  `MarkerShared` 扩展为 `{bump, plain_calls, info_calls, info_length, info_sum, last_x, last_y}`（bump 仍是 word 0 = 31/47，
  旧断言不变）；正常 `on_load` 末尾提交两个触发器（失败 return 30/31，native.cpp:235-236）；新增
  `EXAMPLE_RUNTIME_SUBMIT_FAIL` 变体（提交两个后 return 34，native.cpp:194-199）；CMake 加 `submit_fail` 变体与
  `T2D_TEST_RUNTIME_SUBMIT_FAIL`；`test_mod_runtime` 的临时 manifest 与两个夹具 `mod.ecfg` 改 `api:3`；
  `test_mod_package` 的 "needs api:2" → "needs api:3"（9/104；其它 api:1 manifest 与模块 ABI 校验语义不变）。
* **test_mod_runtime 新测试**（`tests/test_mod_runtime.cpp`）：① `a_mod_submits_both_trigger_shapes_to_the_games_event_table`
  （:379）：api 指针非空、加载 `example_runtime` 后 `trigger_count(kBuildCompletedEvent)==2`，`fire(kBuildCompletedEvent,
  "stone", {3,4})` 返回 2 并核对 shared 的 plain_calls/info_calls/info_length=5/info_sum/last_x=3/last_y=4，再 fire 计数 +1；
  `host.unload()` 后 `trigger_count==0` 且 `fire==0`（不调用已卸载代码）；重载后重新提交（trigger_count==2、新 shared
  0→1、参数正确）；② `a_mod_trigger_hears_a_system_building_finish_through_the_games_table`（:453）：
  `world.use_events(context->event_table())`、`enter` 后层共享、`place_sys_building` 一个 `mod_marker`（1 秒）、tick 完成后
  `finished` 是 `mod_marker` 且事件走 mod 的 C 回调（info="mod_marker" 长度 10 + 字节和、位置 (3,4)），再手动 fire 计数 +1；
  ③ `a_module_that_refuses_after_submitting_triggers_leaves_none_behind`（:510）：`EXAMPLE_RUNTIME_SUBMIT_FAIL` 变体 →
  errors 含 `on_load() returned 34`、`native_count()==0`、`trigger_count==0`、`fire==0`。`test_mod_runtime` 3/61 → **6/110**。
* **验证（本机实跑）**：debug 构建 exit 0，`build/mine/debug` ctest **48/48**；release 构建 exit 0，
  `build/mine/release` ctest **48/48**。
* **限制**：触发器不存档；C 回调没有 self（不能用宿主 API，只能靠模组自己的静态状态）；`info` 字符串只在回调期间有效
  （模组要保留须自己拷贝）；C 接口只提供"提交监听"，没有从模组 fire / remove 的入口；不调用 `use_events` 的独立
  `MineWorld`（测试/工具）仍用自己的一张表；旧 api:2 模组需要重新编译（`abi_version` 拒绝）；宿主按记录的指针
  `remove_context`，保证在库关闭前完成。

### M2 交付状态（五十一）：任务方块子对象 tutorial（检测器/主系统/UI）+ 教程存档 TUTS + 任务 id 与 TASK v3（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.59（a–d 四条逐字引用）。

* **教程核心**（`include/mine/types/tutorial.h`、`include/mine/types/tutorial_input.h`、`src/tutorial.cpp`）：`TutorialKey` 镜像 GLFW 键码（`kTutorialKeyCodeCount=349`），`tutorial_key_name`/`tutorial_key_from_name` 规范化按键名与别名；`TutorialInput{down, pressed, released}` 每键一字节。`TutorialOp/Trigger/Persistence/Tick` 枚举；解析期 `TutorialDetector/TutorialSpec/TutorialRule` + `read_tutorial_rule`（:220，错误以 `tutorial: ` 开头，字段/上限/唯一 id/on_fail 目标/retry 互斥校验）；`build_tutorial_program`（:375）编成后序 `TutorialProgram`（`TutorialStep`/`TutorialNode`/`TutorialLeaf`，on_fail 解析成下标）；`Tutorial` 视图（:136）经 `kTutorialFunctions`（:776）读取/推进 `TutorialData`；`tutorial_requirement_text`（:468）递归生成需求文案；`tick`（:603）实现 press/hold/down/release 叶子、persistent 锁存（节点位）/temporary 每帧、and/or/xor（恰好一个）/not 多位与嵌套、judge 延时（开始帧不计 dt、到期判真/变假）、成功推进/清状态、失败 retry/on_fail/保留锁存、每帧最多推进一次；`restore`（:745）按当前教程夹取/掩码/清零非有限值。
* **组件与注册**（`include/mine/runtime/content/components.h`、`content_ids.h`、`builtin.h`、`src/runtime/content/builtin.cpp`）：tutorial 成为第 **9** 个内置组件（`kTutorialComponent`/`kTutorialInterface`，`TutorialData{current, latched, judging, reserved, judge_elapsed, elapsed[8]}`，`TutorialFunctions{count,current,latched,judging,judge_elapsed,elapsed_of,tick,restore}`，上限 `kMaxTutorialSteps=16/Leaves=8/Detectors=16/Depth=8/IdBytes=128`）；`task_block` 的组件数组变为 `{task,tutorial,container,click,drag,preview}`（6 个）；tile 类型仍 6 个；内置重复注册错误 **15** 条（`test_content_runtime` 12/425）。
* **地图与层**（`include/mine/types/tile.h`、`src/types/tile.cpp`、`include/mine/world.h`、`src/world.cpp`、`include/mine/layer_rules.h`、`src/layer_rules.cpp`）：`place_block:: subobject:: tutorial::` 由层规则读取（「tutorial:: 必须是表」，错误经 `read_tutorial_rule` 带出；未知子对象消息改为 `container and tutorial`）；`PlacedContent.tutorial` 由 `story_layer_generator` 透传；`place`/`place_sys_building` 把链挂到地块/在建目标（`attach_tutorial`，无 tutorial 组件则 build report 拒绝并仍放地块，`world.cpp:55-71`、`:434-436`、`:496-498`）；`Tile::has_tutorial/has_tutorial_program/set_tutorial_program/tutorial_program/tutorial`；`MineLayer::tick_tutorials(input, dt)`（`world.cpp:780-813`）按 plots 顺序推进、打印 `world: tutorial ...` 日志、返回非 None 事件数（不属于 `tick()`）。
* **游戏本体内容**：`content/layers.ecfg` 第 1 层 `task_block` 的 `tutorial::`（ui 0.02/0.10）三条：`press_b`（B）、`hold_w`（W 长按 1.0 秒）、`centre_and_zoom`（C 与 =，and 的持久叶子）；描述 `tutorial.press_b.description` / `tutorial.hold_w.description` / `tutorial.centre_zoom.description` 三语言在 `assets/text/ui.ecfg`（en :86-88、zh-Hans :288-290、zh-Hant :490-492）。演示包 `games/mine/tests/data/tutorial_demo/`：`tutorial_showcase` 层（16×9×3 泥地，(7,4) 2×1 任务方块）三条 `warm_up`/`hold_space`/`choose_one`（xor A/D、judge 0.6、retry:true、字面英文描述）。
* **app**（`include/mine/app.h`、`src/app.cpp`）：`MINE_TUTORIAL_KEY_AGREES` 展开为全部支持键的 `static_assert(ore::Key::X == TutorialKey::X)`（app.cpp:27-118）；`tutorial_input_from(ore::InputState)`（:122-135）；`on_update` 在 `screen_==Screen::World && world_.has_layer()` 时每帧调 `world_.layer().tick_tutorials(...)`（:484-491，其他界面暂停）；`draw_tutorial_panels()`（:3850-3910）在 overlay 末尾（`draw_world_overlay` :4050，draw_build_sidebar 之后）为每个未完成且有程序的地块按 `ui_x/ui_y` 屏幕比例画面板（三行：title/requirement/description，空行不占，夹进屏幕内；多块各自画、不堆叠）。
* **任务 id 与 TASK v3**（`include/mine/types/task.h`、`src/types/tile_definition.cpp`、`include/mine/game_save.h`、`src/game_save.cpp`、`content/task_blocks.ecfg`、`tests/data/task_demo/rate_block.ecfg`）：`TaskSpec.id` + `task_id()` + `kMaxTaskIdBytes=128`（task.h:52/59-63/75）；`tasks::` 解析 `id`（非空、≤128、有效 id 唯一；未知字段 allowed 列表加 id）；本体内容加 `deliver_10_stone`/`deliver_25_stone`，rate demo 加 `feed_stone`；`TASK` 版本 **3**（game_save.h:72）：每条在 completed 后写当前任务有效 id（空串=完成/链空），读档按 id 找当前步骤（重排/插入仍对、找不到警告 `the task ... is not in the content any more; resuming at step N`、id 空保留 `clamped` 逻辑、已完成+追加从新任务继续，v1/v2 仍读、其它版本拒绝；`game_save.cpp:236-246`、`:738`、`:742`、`:759`、`:818-849`）。
* **TUTS 存档与按 id 恢复**（`include/mine/game_save.h`、`src/game_save.cpp`、`src/app.cpp`）：`kTutorials`/`kTutorialsChunkVersion=1`（game_save.h:60-64/80）；`load_game_save` 加 `const LayerRules* layers = nullptr`（:124-131，app.cpp:1460 传 `&content_.report().layers`）；写 TUTS（game_save.cpp:311-351，只有教程记录>0 才写）；读档在 PLOT 重建时按 `block_rule_for` 重挂 tutorial（:683-714），TASK 结算后读 TUTS（:983-1116）：按 id 恢复（重排/插入保持）、结构变化重启并警告、id 删除回退+警告、tutorial 整体移除跳过+警告、完成+追加从新教程开始、无 TUTS 从 0 开始、畸形整档拒绝；owner 为 sys_building 的目标（`tutorial_owner` :91-106）。
* **测试（本机实跑）**：`test_tutorial` **35 用例 / 860 断言**（§1.59 ⑨ 列出的全部侧）；`test_layer_rules` **28 / 912**；`test_game_save` **22 / 388**；`test_tasks` **21 / 248**；`test_content_runtime` **12 / 425**；`test_events` 14/87、`test_mod_runtime` 6/110、`test_content_pack` 19/366 不变；全量 **49/49**（debug 与 release）。
* **无头真输入冒烟（本机实跑，debug 二进制，`--input-server`）**：`./build/mine/debug/games/mine/mine_game --headless --frames 200000 --size 1280x720 --content games/mine/tests/data/tutorial_demo --world story --world-view 1 --mine-layer 1 --input-server 39471`，socket 发 `shot /tmp/tutorial_smoke_1.png`、`key press B`、`shot ..._2.png`、`key down Space`（等 1.2s）`key up Space`、`shot ..._3.png`、`quit`，退出码 0。日志关键行：`content: 2 base pack(s) ... -> 8 registered, 5 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`；`world: layer 1 is 16x9 with 3 tile layer(s): 145 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`；`world: tutorial 'warm_up' completed`；`world: tutorial 'hold_space' completed`；`saved screenshot '/tmp/tutorial_smoke_1.png' (1280x720)`（2、3 同）。三张 PNG 均 1280×720。另跑 `--lang zh-Hans` 到第 3 条（`/tmp/tutorial_smoke_zh.png`）：面板显示"新手教程 3/3"、"只完成其中一个：按下 A / 按下 D"，描述原样英文。
* **截图证据**（lead 用真实输入生成，文件名固定）：![Tutorial panel in English: TUTORIAL 1/3, PRESS B](images/tutorial_press_en.png)、![Tutorial panel in Chinese: hold Space for one second](images/tutorial_hold_zh.png)、![Tutorial panel in Chinese: only one of them, press A / press D](images/tutorial_xor_zh.png)。
* **限制与留白**：教程状态按层记录（在层里的地块数据中）；切换层/重进该层会重建并按该层教程从头开始，TUTS 只在存/读档时恢复；TUTS 只保存当前教程的 id 与当前教程的锁存/计时/elapsed（§1.60 的 TUTS v2 另存变量），教程结构改变时当前教程状态清零；已按过的教程进度不单独存（推进后清空）；没有 tutorial:: 的地块不显示面板；多个带教程的地块各自按自己的 ui 画面板（不堆叠，可能重叠）；面板是只读的三行文本（不能点击/跳过/静音，无动画）——**§1.64 起 dialog 教程面板在标题/可选描述/当前段文本下多一行蓝色 `tutorial.dialog.next`（NEXT/下一段/下一段，RGB 110,180,255）可点击（仅 NEXT 命中消费点击，非 dialog 面板仍只读）**；只有按键类检测器（key 叶子 + 逻辑算子），还没有"建造完成"等非按键触发器的数据检测器（事件表 §1.58 是代码触发器，不是教程检测器）——**§1.60 已加入 build 检测器（经 build.completed 事件）与变量；变量目前仅 Position、用于描述插值**；描述用字符串表 id 或字面文字，不做格式化（§1.60 加 `{变量名}` 插值）；教程只在世界界面推进；任务 id 与教程 id 都是内容数据，没有运行时改 id 的规则；TUTS 读档需要提供当前 `LayerRules`（不传则 TUTS 记录整体跳过并警告）；旧构建不认 TUTS/TASK v3 的新字段（TASK 版本 3 会被旧构建拒绝，教程/任务状态按各自兼容规则）。**§1.60 起加 `build` 检测器、§1.61 加 `container`、§1.62 给 container 加 `on_error` 读取错误分支、§1.63 加第四种叶子 `research`（研究内容状态检查，探针由 app 提供）；未知 op 消息列表 §1.63 起为 `key, build, container, research, and, or, xor and not`；§1.64 起加第五种叶子 `dialog`（非任务、独立成条教程、蓝色 NEXT 点击、无需求/无变量/无 `on_error`），未知 op 消息列表 §1.64 起为 `key, build, container, research, dialog, and, or, xor and not`；`TUTS` 仍版本 2、dialog 页不存档。**

### M2 交付状态（五十二）：教程 build 检测器（build.completed 触发器）+ 教程变量 dump_position + TUTS v2（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.60（"非常不错，现在添加下一个教程类型……dump_position:aaa"；ecfg 写法 `dump_position:"aaa"`）。

* **核心**（`include/mine/types/tutorial_input.h`、`include/mine/types/tutorial.h`、`include/mine/runtime/content/components.h`、`src/tutorial.cpp`、`assets/text/ui.ecfg`）：`TutorialBuildEvent{content,kind,x,y}` 与 `TutorialInput.builds/build_count`（键盘快照保持默认 null/0）；`TutorialValue{u32 kind,i32 x,i32 y}`、`kTutorialValueNone=0/kTutorialValuePosition=1`、`kMaxTutorialVariables=8`/`kMaxTutorialVariableNameBytes=32`、`TutorialData.variables[8]`、`TutorialFunctions.variable_get/variable_set`（表尾追加；`static_assert` TutorialValue 标准布局/可平凡复制）；`TutorialOp::Build=6`、`TutorialDetector.content/kind/dump_position`、`TutorialLeaf.op/content/kind/dump_position`、`TutorialProgram.variables`（首现顺序）、`kNoTutorialVariable`、`tutorial_variable_name_valid`；解析 `op:"build"`（字段/默认/拒绝/全块 8 变量上限）、编译 build 叶（与 key 共用叶子序号/预算、dump_position 登记槽位）、tick build 分支（事件按序第一个匹配、持久叶锁存后不再找事件/不覆盖、临时叶每帧匹配覆盖、dump 写 Position）、`reset_state` 不清变量、`restore` 清变量、`variable_get/set`、`Tutorial::variable_count/variable_name/variable/find_variable/set_variable/interpolate`、`tutorial_requirement_text` build 分支（内容显示名 `<kind>.<content>` → `<content>` → 原文）；`ui.ecfg` 三语言 `tutorial.requirement.build`（`BUILD {}`/`建造 {}`）。
* **层**（`include/mine/world.h`、`src/world.cpp`）：`~MineLayer()`；构造时在自己的事件表提交 `ContextInfoTrigger`（context=层）监听 `build.completed`（:364）；`use_events` 先旧表 `remove_context(this)` → 换表 → 新表 submit → 清收件箱（:568-574）；析构 `remove_context(this)`（:367-371）；`PendingTutorialBuild{content,kind,at}` 收件箱 `tutorial_builds_`；回调 `on_build_completed_event` 从 `build_targets_`（锚点 + 目标内容名）解析 kind，多义/外部事件为空（:583-612）；`tick_tutorials` 物化 `TutorialBuildEvent` 批次、复制 `frame_input`（builds/build_count）逐块 tick、末尾总是清空（:827-865）；返回值/日志不变；`fire_build_completed` 仍在替换前 fire，`EventTable` 与 `fire` 顺序未改。
* **存档**（`include/mine/game_save.h`、`src/game_save.cpp`）：`kTutorialsChunkVersion=2`（:82）；TUTS 每条 elapsed 后写 `variable_count`（只数已设置槽，:358-377）+ 每变量 name/kind u8/x i32/y i32（完成态也写）；读版本 1/2（其它拒绝 `the TUTS chunk is at version <v>, and this build reads versions 1 and 2`，:1016-1019）；v2 读变量段（count>8、名字非法/空/超 32、kind≠1、同名两次、截断均整档拒绝，:1058-1127）；restore 后按变量名恢复（find_variable→set_variable，:1186-1200），未声明变量警告 `the tutorial variable '<name>' is no longer defined; dropped`；恢复独立于教程 id/形状/夹取/完成态；记录整条跳过时不恢复/不额外警告。
* **app**（`src/app.cpp`）：`draw_tutorial_panels` 描述先 `locale_.text(...)` 再 `tutorial.interpolate(...)`（:3874）；标题/需求不插值。
* **演示包**（`tests/data/build_tutorial_demo/`，新）：`pack.ecfg`（id `build_tutorial_demo` name `Build tutorial demo` version 0.1）+ `layers.ecfg`（story 层 1 `build_tutorial_showcase`：16x9×3 泥地；层 2 (5,4) 石头仓库装 10 石；层 1 (9,4) 石头矿；层 2 (7,1) 2×1 任务方块；教程链 `build_drill`（build drill/stone、dump_position:"built_at"、字面英文描述）→ `centred`（key C press，描述含 `{built_at}`））；不改本体 layers.ecfg/教程链。
* **测试（本机实跑）**：debug 构建 exit 0，ctest 49/49；release 构建 exit 0，ctest 49/49。`test_tutorial` 35/860 → **56 用例 / 1304 断言**（16 个核心用例 + 5 个层/存档集成：`the_layer_hears_a_finished_build_and_hands_it_to_the_tutorials`（:4180）、`a_batch_of_build_events_uses_the_first_matching_one_in_placement_order`（:4250）、`an_event_fired_directly_on_the_layer_has_no_kind_and_matches_an_unkinded_detector`（:4316）、`the_layers_build_listener_moves_with_its_event_table_and_goes_with_the_layer`（:4396）、`tuts_v2_saves_the_dumped_variables_and_restores_them_by_name`（:4463）；TUTS 畸形用例补 v1 成功/版本 3 拒绝/变量 9 类拒绝）；`test_sys_building` 10/187、`test_mod_runtime` 6/110（仅触发计数期望：层监听 +1；`test_sys_building` :404/:533/:546/:568/:577/:623/:642，`test_mod_runtime` :503 fire 2→3）；`test_game_save` 22/388；`test_events` 14/87 不变。
* **无头真输入冒烟（本机实跑，debug 二进制，`--input-server 39481`，`--content games/mine/tests/data/build_tutorial_demo --world story --world-view 1 --mine-layer 1`）**：shot 1 → 双击 (470,365) 仓库（`world: selected warehouse #1 at 5,4`、`world: it holds 10 of 100 (1 slot(s))`）→ `key press B` → 点 extraction 石头钻头条目 (1098,246) → 点矿石 (742,365)（`world: building stone at 9,4 (5s)`）→ 等 5.2 s+ → shot 2 → `key press C` → shot 3 → `quit`，退出码 0。日志关键行：`world: built stone at 9,4`、`world: tutorial 'build_drill' completed`、`world: tutorial 'centred' completed`、`world: all tutorials completed`；三张 1280×720 截图（/tmp/build_tutorial_smoke_1.png 第 1 条 TUTORIAL 1/2、BUILD STONE 与描述；_2.png 第 2 条 TUTORIAL 2/2、PRESS C、`Drill built at (9, 4). Press C to centre the view.`；_3.png 完成后无面板）。
* **截图证据**（lead 用真实输入生成，文件名固定）：![Tutorial panel before the build: TUTORIAL 1/2, BUILD STONE](images/tutorial_build_en.png)、![Tutorial panel after the build: TUTORIAL 2/2, PRESS C, Drill built at (9, 4)](images/tutorial_build_done.png)。
* **限制与留白**：变量类型目前只有 Position（`None=0`/`Position=1`），只用于描述插值，没有其它消费者（没有算术/条件/取变量的检测器；`op` 仍只有 key/build/and/or/xor/not）——**§1.61 起 `op` 加 `container`，变量的用途加上 `target` 选块（仍只有 Position、仍只有这两个消费者）**；build 检测器只在**当前教程被求值**时看事件——之前/之后完成的建造不计，事件不会存历史，同一帧多个事件只看第一个匹配，推进下一教程后下一教程从下一帧开始才看事件；已锁存的持久 build 叶不再接收/覆盖变量；外部直接 `events().fire(kBuildCompletedEvent, …)` 进收件箱但 kind 为空（只匹配未写 kind 的检测器），只有本层 `build_targets_` 能解析出 kind；`use_events` 换表清空收件箱且旧表事件不带入，层监听只在当前事件表上；`tick_tutorials` 才清收件箱（app 每帧调用；若长时间不调用，事件累积在同一批）；变量是每任务方块一套、不按教程槽隔离——同名变量全块共用一槽，只按变量名恢复，变量恢复独立于教程 id/形状/夹取/完成态的解析；`tutorial.requirement.build` 的内容显示名只查字符串表（`content.name.<kind>.<content>` → `content.name.<content>` → 原文，不回查注册表）；插值只对描述、在本地化之后，未设置/未声明/非法名字/不完整括号原样保留；不改本体内容与本体教程链（仍 3 条按键教程），build 演示在 `build_tutorial_demo` 包；触发计数变化仅内部监听（用户/模组触发器语义、顺序、行为不变；`test_events` 不变）。**§1.61 起加 `container` 检测器、§1.62 加 `on_error`、§1.63 加 `research` 检测器（无事件、无变量、无 on_error；TUTS 仍版本 2）；§1.64 起加 `dialog` 检测器（非任务、无事件、无变量、无 on_error、无需求；蓝色 NEXT 点击；TUTS 仍版本 2、页不存档）。**

### M2 交付状态（五十三）：教程 container 检测器（container 对象跟踪：新增物品 / 达到数量、变量选块）+ 演示包（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.61（"非常不错，现在加入第三种检测类型，container对象跟踪，支持通过变量选择方块，跟踪类型包括新增指定物品，指定物品达到指定数量"）。

* **核心**（`include/mine/types/tutorial_input.h`、`include/mine/types/tutorial.h`、`include/mine/runtime/content/components.h`、`src/tutorial.cpp`、`assets/text/ui.ecfg`）：`TutorialContainerProbe{void* context, bool (*count)(context, x, y, item, out_count)}` 与 `TutorialInput.containers`（:119-122、:137；app 键盘输入保持 null）；`TutorialContainerSeen{i32 x, y; u32 count, valid}` 与 `TutorialData.container[kMaxTutorialLeaves]`（components.h :330-335、:355，:416-417 static_assert；`TutorialFunctions` 无新函数指针）；`TutorialOp::Container = 7`、`TutorialTrack{Add=1, Count=2}`（tutorial.h :45-48）、`TutorialDetector.target/track/item/count`（:83-86）、`TutorialLeaf.target/track/item/item_id/count`（:126-131）、`build_tutorial_program(rule, const ContentRegistry* registry = nullptr)`（:169-170，前向声明 `mine::ContentRegistry`）；解析 `op:"container"`（tutorial.cpp :233-292：仅允许 op/mode/target/track/item/count；target 必填字符串+变量名规则；track add/count；item 必填非空；count 仅 count 轨必填正整数 1..u32；add 写 count 拒绝；mode 缺省 persistent；占 1 叶共享 8 叶/16 节点/深度 8；:335-350 `validate_container_targets` 在解析完全部教程后校验 target 必须是全块 `dump_position` 声明过的名字，可前向引用；:105 未知 op 消息更新）；两遍编译（:354-361 `variable_slot`、:363-420 `append_node(…, variables, registry)`、:595-618 `build_tutorial_program` 先收集全部变量再编译叶；container 叶 `item_id = registry ? registry->find(ContentKind::Item, item) : 0`）；tick（:1012-1068：persistent 已锁存不探针；target 槽读 `TutorialData.variables` 仅 Position 解析；未解析/无探针为假并让 Add 记忆无效；`count(context, x, y, item_id, &stock)`；found=false 为假并让 Add 记忆无效；Count → `stock >= leaf.count`；Add → 首看/换格/重现取基线为假、否则 `stock > mem.count` 并更新 `mem.count = stock`；统一锁存）；`reset_state`（:1103-1107）与 `tutorial_restore`（:1180-1182）清 `data->container`（变量保留/由 restore 清）；需求文案（:637-650 `content_display_name(locale, kind, name)` 共享回退，:681 build 用它，:684-692 container：add → `tutorial.requirement.container.add` 参数=物品显示名；count → `.count` 参数=count 后物品显示名）；`ui.ecfg` 三语言 2 条（:87-88 EN `ADD {} TO THE CONTAINER` / `HAVE {} {} IN THE CONTAINER`；:292-293 zh-Hans `把{}放进容器` / `容器中有 {} 个{}`；:497-498 zh-Hant `把{}放進容器` / `容器中有 {} 個{}`）。
* **层**（`src/world.cpp`；`include/mine/world.h` 未改）：`attach_tutorial(plot, where, layer_index, cells, registry, report)` 调 `build_tutorial_program(*where.tutorial, &registry)`（:60-74）；新探针 `tutorial_container_count(context=层, x, y, item, out_count)`（:76-96：out_count 置 0；越界/context 空 false；从最高瓦片层往下 `plot_at`，跳过没有 container 的地块，第一个带 container 的地块用 `container().count_of(ContentKind::Item, item)` 写入并返回 true（未知/0 物品也 true、数量 0）；都没有 false）；`place()`（:470）与 `place_sys_building()`（:532）传 registry（读档重建走同路径，`game_save.cpp` 未改）；`tick_tutorials`（:860-865）构造局部 `TutorialContainerProbe containers{this, &tutorial_container_count}` 并填 `frame_input.containers`。本轮**不新增事件监听/不改触发计数**（`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 不变），**不改 TUTS 格式**（仍版本 2；container 记忆是临时观察状态，不入档），不改 app（键盘 `TutorialInput` 默认 `containers=nullptr`）。
* **演示包**（`tests/data/container_tutorial_demo/`，新）：`pack.ecfg`（id `container_tutorial_demo` name `Container tutorial demo` version 0.1）；`content.ecfg` 新增 `warehouse:: crate`（`image:"art/crate.png"`、`capacity:10`、`building::{materials:["stone",2], time:1, category:"storage"}`，不写 default_unlock → 默认解锁）；`layers.ecfg` 给 story 加两层（index 1 `container_add_showcase`、index 2 `container_count_showcase`；各 16x9×3 泥地；层 2 (5,4) `warehouse::stone` 装 10 石、层 1 (9,4) `ore::stone`、层 2 (9,4) `drill::stone`（直接放矿上，每秒产一块石头掉落物）、层 2 (7,1) 2×1 `structure::task_block`；教程链 `build_crate`（build warehouse/crate dump_position crate_at）→ 层 1 `add_stone`（container target crate_at track add item stone）/ 层 2 `hold_five`（container target crate_at track count item stone count 5）；描述字面英文、`{crate_at}` 插值 `(7, 4)`）；`art/crate.png` 从本体 `content/art/capacity_stone_warehouse.png` 复制。不改本体 `content/`/`layers.ecfg`/本体教程链。
* **测试（本机实跑）**：debug 构建 exit 0，ctest 49/49；release 构建 exit 0，ctest 49/49。`test_tutorial` 56/1304 → **72 用例 / 1725 断言**（16 个新用例：`a_container_detector_parses_defaults_tracks_and_forward_targets`（:4842）、`the_tutorial_rule_refuses_bad_container_detectors`（:4921）、`container_leaves_compile_with_target_slots_and_item_ids`（:5041）、`the_requirement_of_a_container_detector_names_the_item_in_every_language`（:5120）、`a_container_probe_looks_up_the_cell_the_target_variable_names`（:5202）、`a_count_container_leaf_latches_once_the_stock_reaches_count`（:5286）、`an_add_container_leaf_tracks_the_rise_since_its_last_look`（:5380）、`the_add_baseline_resets_on_new_targets_reappearing_containers_and_new_tutorials`（:5496）、`a_container_leaf_can_target_a_variable_a_later_tutorial_declares`（:5599）、`container_leaves_combine_with_keys_and_the_nested_operators`（:5643）、`a_container_failure_retries_or_branches_and_clears_its_observations`（:6012）、`restore_clears_the_container_memory_and_variables`（:6127）、层侧 `the_layer_container_probe_counts_the_stock_at_the_dumped_position`（:6309）、`the_layer_container_add_track_takes_a_baseline_before_counting_rises`（:6360）、`the_layer_container_probe_skips_plots_without_containers_and_looks_down_the_tile_layers`（:6398）、`tuts_v2_keeps_the_crate_and_its_stock_while_the_container_track_restarts_on_load`（:6447））；`test_text` 9/521（新增 2 条 × 3 语言）；`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87、`test_game_save` 22/388 不变。
* **无头真输入冒烟（本机实跑，debug 二进制，`--input-server`，`--content games/mine/tests/data/container_tutorial_demo --world story --world-view 1 --lang en`）**：内容加载 `content: 2 base pack(s) ... 1 pack(s) ... -> 10 registered, 6 plot definition(s), 1 item definition(s), 3 story layer(s), 0 error(s)`；`world: the story describes 3 layer(s)`；`world: the drill 'stone' at 9,4 mines ore 'stone' (hardness 1.00 / power 1.00 = 1.00s per drop of 'stone')`。层 1（`--mine-layer 1`，HUD LAYER 2/3）：双击 (470,365) 仓库（`world: selected warehouse #1 at 5,4`、`world: it holds 10 of 100 (1 slot(s))`）→ `key press B` → 点 STORAGE 分类 (963,270) → 点 crate 条目 (1102,246) → 点空位 (7,4) 中心 (606,365)（`world: building crate at 7,4 (1s)`）→ 等 1s 以上（`world: built crate at 7,4`、`world: tutorial 'build_crate' completed`）→ `key press B` 关侧栏。面板 `TUTORIAL 2/2`、`ADD STONE TO THE CONTAINER`、`Drop a stone on the crate at (7, 4).`；把钻头掉的石头（截图定位的灰色斑块，约 (676,344)）用 `mouse down left` 抓取、分步 `mouse move` 到 crate 中心 (606,365)、`mouse up left`：日志 `world: STORED item #1 STONE`、`world: tutorial 'add_stone' completed`、`world: all tutorials completed`。层 2（`--mine-layer 2`，HUD LAYER 3/3）：同流程建 crate；面板 `TUTORIAL 2/2`、`HAVE 5 STONE IN THE CONTAINER`、`Put 5 stone into the crate at (7, 4).`；重复拖拽 5 次掉落物/堆到 crate（5 行 `world: STORED item #1 STONE`）→ `world: tutorial 'hold_five' completed`、`world: all tutorials completed`；退出码 0。截图 1280×720（/tmp/container_smoke_add_step2.png、/tmp/container_smoke_layer2_step2.png；lead 用真实输入复跑生成正式截图）。
* **截图证据**（lead 用真实输入生成，文件名固定）：![Tutorial panel before the stone is dropped: TUTORIAL 2/2, ADD STONE TO THE CONTAINER, Drop a stone on the crate at (7, 4).](images/tutorial_container_add_en.png)、![Tutorial panel before five stone are in: TUTORIAL 2/2, HAVE 5 STONE IN THE CONTAINER, Put 5 stone into the crate at (7, 4).](images/tutorial_container_count_en.png)。
* **限制与留白**：变量类型仍只有 Position（`None=0`/`Position=1`），现在有两个消费者——描述 `{变量}` 插值与 container 的 `target` 选块；没有算术/条件/取变量的检测器。`target` 必须由本块 `dump_position` 声明（前向引用允许；运行时未设置/非 Position 为假）。`track:"count"` 是当前库存状态检查（不是事件；persistent 首次达到锁存、temporary 只在保持 `>= count` 时为真，judge 到期低于阈值会失败）；`track:"add"` 是相邻教程 tick 的库存差（同帧先加后减净变化 ≤0 不触发；取基线时已有库存不算新增；下降更新观察、之后再升仍能检测；persistent 首次增加锁存、temporary 只在增加那帧真）；层探针读到的是本帧输入/世界 tick 处理完后的容器状态，且只在该次 `tick_tutorials` 有效。探针在该格从最高瓦片层往下找第一个带 container 的地块（没有 container 的地块不遮挡下面的容器；多格容器按覆盖该格的地块找到）。物品 id 在挂教程程序时用当前注册表解析；无注册表/未注册名 → `item_id=0`（探针数量恒 0，永不满足 count>=1，也不会有 add 增加）。container 观察记忆是临时状态、不入档（TUTS 仍版本 2）：读档后 add 重新取基线、count 按当前库存立即检查。本轮不新增事件监听/不改触发计数；不改 app/本体内容/本体教程链（演示在 `container_tutorial_demo` 包）。**§1.62 起 container 叶还可写可选 `on_error`（另一条教程 id）：读取错误立即分支并清状态保留变量；写 `on_error` 的已锁存叶每 tick 仍探针；无 `on_error` 行为同本节；TUTS 仍版本 2。§1.63 起 `op` 再加第四种叶子 `research`（app 提供 `TutorialResearchProbe`、`research_researched` 查 `RSCH`；persistent 锁存后不探针、temporary 每帧；无探针只是 false 非读取错误；无 `on_error`；未知 op 消息含 `research`；TUTS 仍版本 2；演示在 `research_tutorial_demo`）；§1.64 起 `op` 再加第五种叶子 `dialog`（非任务、独立成条教程、蓝色 NEXT 点击推进、无需求/无变量/无 `on_error`；TUTS 仍版本 2、页不存档；演示在 `dialog_tutorial_demo`）。**

### M2 交付状态（五十四）：教程 container 检测器的读取错误分支（`on_error`）+ 演示包（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.62（"非常好，为这个检测器添加一个读取错误分支，例如找不到container对象或者方块消失等情况"）。

* **核心**（`include/mine/types/tutorial.h`、`src/tutorial.cpp`；`components.h`/`tutorial_input.h`/`app`/`ui.ecfg`/TUTS 未改）：`TutorialTick` 加 `ReadError = 5`（`Tutorial::tick` 上界同步 `<= ReadError`）；`TutorialDetector.on_error`（原始 id 字符串，仅 container 叶）与 `TutorialLeaf.on_error`（编译后的目标教程下标，`kNoTutorial` = 无分支）；`op:"container"` 的 `check_fields` 加 `on_error`（key/build/and/or/xor/not 写 → 原 `field 'on_error' is not allowed in a '<op>' detector`）；解析校验 `on_error`：非字符串 `on_error must be a string`、空串 `on_error must not be empty`；`validate_container_on_error` 在所有教程解析完后（变量/target 校验之后）遍历检测器树：指向所属教程自身 → `on_error '<id>' must name another tutorial`，全块找不到 → `on_error '<id>' does not name a tutorial`（可前向/后向、多叶各自目标、不占预算）；`append_node`/`build_tutorial_program` 按教程 id 解析成目标下标写 `leaf.on_error`（手工无效规则/自指 → `kNoTutorial`）；`tick` 的 container 分支：`has_error_branch = leaf->on_error < count`；`latched_already && !has_error_branch` 保持旧优化（不探针、computed=true）；否则解析 target（仅 Position 可解析）→ 探针缺失/found=false/target 未解析算读取错误；`read_error && has_error_branch` → `data->current = leaf->on_error; reset_state(); return TutorialTick::ReadError`（立即返回：剩余节点/根/judge/成功失败本 tick 不再执行；`reset_state` 已移到节点循环前，清 latched/judging/judge_elapsed/elapsed/container，**变量保留**）；读取错误无 on_error → 照旧 false + track add 记忆清零；已锁存 + found=true → 保持 computed=true、不比较库存、不更新观察记忆；否则按 count/add 原语义。需求文案不变（`on_error` 不显示、无新 locale key）。
* **层**（`src/world.cpp`）：`tick_tutorials` 的 `TutorialTick` switch 新增 `case types::TutorialTick::ReadError:` → `++events; T2D_INFO("world: tutorial '{}' read error; branching to '{}'", before_id, tutorial.id()); break;`（before_id = 跳转前教程 id；`tutorial.id()` = 目标教程 id）。只计非 None 事件，不新增事件监听/不改 `EventTable`/触发计数（`build.completed` 每层仍 1 个内部监听）；app 不改（键盘 `TutorialInput.containers` 仍空，app 不产生 ReadError）；`attach_tutorial`/探针不变。TUTS 仍版本 2、无新字段：读取错误只是普通 current 教程变化，按 id 照旧存/读；`container` 观察记忆仍不入档。
* **演示包**（`games/mine/tests/data/container_error_tutorial_demo/`，新，独立于保持两层不变的 `container_tutorial_demo`）：`pack.ecfg`（`id:"container_error_tutorial_demo"`、`name:"Container error tutorial demo"`、`version:"0.1"`）；`content.ecfg`（`warehouse:: crate`：`image:"art/crate.png"`、`capacity:10`、`building:: materials:["stone",2] time:1 category:"storage"`，不写 `default_unlock` → 新存档默认解锁）；`art/crate.png`（878 字节，从 `container_tutorial_demo/art/crate.png` 复制，与本体石头仓库图同源）；`layers.ecfg`（给 story 追加一层 `container_error_showcase`，排在本体 `entrance::` 之后 → index 1、故事共 2 层；16×9×3 泥地：(5,4) 层 2 `warehouse::stone` 装 10 石、(9,4) 层 1 `ore::stone`、(9,4) 层 2 `drill::stone` 直接放在矿上、(7,1) 层 2 2×1 `structure::task_block` tutorial ui 0.02/0.10；教程链：`await_crate`（`id:"await_crate"`，字面描述 `Bring 5 stone into the crate at {crate_at}.`，`op:"container" target:"crate_at" track:"count" item:"stone" count:5 on_error:"build_crate"`——`crate_at` 由后面的 `build_crate` 前向声明）→ `build_crate`（`id:"build_crate"`，字面描述 `Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`，`op:"build" kind:"warehouse" content:"crate" dump_position:"crate_at"`）→ `hold_five`（`id:"hold_five"`，字面描述 `Put 5 stone into the crate at {crate_at}.`，`op:"container" target:"crate_at" track:"count" item:"stone" count:5`））。
* **测试（本机实跑）**：debug 构建 exit 0，ctest **49/49**（11.01s）；release 构建 exit 0，ctest **49/49**（3.88s）。`test_tutorial` 72/1725 → **86 用例 / 2142 断言**（本轮 +14：核心 10 + 层 4）。核心 10 个：`a_container_on_error_parses_compiles_and_keeps_the_requirement`（:6680）、`the_tutorial_rule_refuses_bad_container_on_error_fields`（:6786）、`a_container_read_error_branches_immediately_and_clears_the_tutorial_state`（:6853）、`a_container_read_error_fires_for_both_tracks_when_the_container_is_gone`（:6932）、`a_container_reading_a_cell_does_not_error_while_the_stock_is_read`（:7020）、`a_container_without_on_error_keeps_the_plain_false_read_failure`（:7123）、`a_latched_container_with_on_error_still_probes_for_a_vanished_container`（:7190）、`a_container_read_error_takes_priority_over_the_root_and_the_judge`（:7297）、`the_first_container_read_error_in_leaf_order_branches`（:7483）、`a_read_error_branch_keeps_the_variables_the_target_tutorial_uses`（:7612）；层 4 个：`a_layer_read_error_branches_to_its_on_error_tutorial`（:7797）、`a_layer_read_error_fires_when_the_target_cell_has_no_container`（:7850）、`a_layer_read_error_fires_when_the_target_container_is_gone`（:7894）、`a_latched_layer_container_with_on_error_keeps_checking_and_branches`（:7946）。覆盖：解析/编译 on_error（前向/后向/多叶/嵌套）、拒绝表（非串/空串/自指/未知 id/非 container 字段 `key`/`build`/`and`/`or`/`xor`/`not`）、需求文案不变、三类读取错误（target 未设置/非 Position、探针缺失、found=false 含容器消失）、count/add 正常路径不受影响（含 item_id=0 读取不是错误、temporary 到期失败）、无 on_error 对照（false/清 Add 记忆/锁存不探针）、已锁存 + on_error 每 tick 探针（found=true 保持锁存不比较/不更新记忆；found=false 分支清状态）、优先级（or+key、not、judge 计时/到期帧容器消失 → ReadError 抢先）、多叶按求值顺序第一个失败、分支清状态保留变量且目标下一 tick 才求值；层 4 个覆盖起层变量未设分支、无容器地块分支、跟踪中目标改空地（`set_variable` 模拟容器消失，未改生产 API）分支、锁存+on_error 层验证。`test_text` 9/521、`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87、`test_game_save` 22/388、`test_content_runtime` 12/425 均不变。
* **无头真输入冒烟（本机实跑，debug 二进制 `--headless --frames 200000 --size 1280x720 --input-server 39521 --content games/mine/tests/data/container_error_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en`，日志 `/tmp/container_error_smoke.log`，exit 0）**：内容加载 `content: 2 base pack(s) with 9 and 8 image(s), 1 pack(s) ... -> 9 registered, 6 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`；起层第一帧（无按键前）`world: tutorial 'await_crate' read error; branching to 'build_crate'`（日志 :43），面板直接 `TUTORIAL 2/3`、`BUILD crate`、`Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.`。同前两轮坐标建 crate：双击 (470,365) 选仓库 → B → STORAGE (963,270) → crate 条目 (1102,246) → 空位 (7,4) 中心 (606,365) → 等 2.4s → B 关侧栏；日志 `world: building crate at 7,4 (1s)`（:119）、`world: built crate at 7,4`（:121）、`world: tutorial 'build_crate' completed`（:122），面板 `TUTORIAL 3/3`、`HAVE 5 STONE IN THE CONTAINER`、`Put 5 stone into the crate at (7, 4).`。把预置钻头 (9,4) 产出、散落钻头周围的 5 个石头掉落物（灰色图标 RGB `(116,116,116)`，每块 194–199 像素连通块；投屏定位如 (741,426)、(687,399)、(704,300)、(674,344)、(808,350) 等）逐个从掉落物中心 `mouse down left` → 分 5 步 `mouse move` 拖到 crate 中心 (606,365) → `mouse up left`：日志 5 行 `world: STORED item #1 STONE` → `world: tutorial 'hold_five' completed`（:180）→ `world: all tutorials completed`（:181）。截图：`/tmp/container_error_smoke_step2.png`（起层：LAYER 2/2、TUTORIAL 2/3、BUILD crate）、`/tmp/container_error_smoke_step3.png`（建好 crate：TUTORIAL 3/3、HAVE 5 STONE IN THE CONTAINER、Put 5 stone into the crate at (7, 4).）、`/tmp/container_error_smoke_done.png`（全部完成，面板消失；HUD `STORED item #1 STONE`）；另存 sidebar/picked/placed/probe 中间截图。
* **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_container_error_en.png`（`container_error_tutorial_demo` 起层后读取错误已分支到 `build_crate`：`TUTORIAL 2/3`、`BUILD crate` 与该教程描述；对应 `/tmp/container_error_smoke_step2.png`）：
    ![Tutorial panel after the read-error branch: TUTORIAL 2/3, BUILD crate, Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.](images/tutorial_container_error_en.png)
* **限制与留白**：当前游戏没有拆除/移除方块动作，“方块消失”在真实游戏里要等拆除机制；本轮以核心假探针 `found=false`、层测试与演示 `set_variable` 把目标变量改到无 container 的格模拟容器消失（不改生产 API），冒烟里真实覆盖的是起层变量未设置触发的 `await_crate` → `build_crate` 分支。`on_error` 只能指向本块另一条教程（不能自身重试；与教程级 `retry`/`on_fail` 正交）。读取错误立即分支并优先于根求值/judge 到期：同一表达式中若带 `on_error` 的 container 叶排在 build 叶（`dump_position`）之前且变量未 dump，会先读取错误分支。没有 `on_error` 的锁存叶仍不探针（旧优化）；写了 `on_error` 的已锁存叶每 tick 仍探针以发现容器消失。TUTS 仍版本 2、无新字段；未改 app/本体内容/ui.ecfg/`container_tutorial_demo`/事件表与触发计数。详见 §1.62 ⑩。**§1.63 起 `op` 再加第四种叶子 `research`（研究内容状态检查）：读取错误分支/`on_error` 仍只 container 有，research 无 `on_error`、无读取错误分支；演示在 `research_tutorial_demo`；TUTS 仍版本 2；§1.64 起 `op` 再加第五种叶子 `dialog`（非任务、蓝色 NEXT 点击推进、无 `on_error`/无读取错误、无需求；TUTS 仍版本 2、页不存档；演示在 `dialog_tutorial_demo`）。**
### M2 交付状态（五十五）：教程 `research` 检测器（要求玩家研究指定内容）+ 研究探针接线 + 演示包（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.63（"很好，现在继续下一个检测器，要求玩家研究指定内容，非常感谢，也夸奖一下writer"）。

* **核心**（`include/mine/types/tutorial_input.h`、`include/mine/types/tutorial.h`、`src/tutorial.cpp`、`assets/text/ui.ecfg`；未改 `components.h`/`app.h` 以外接口/TUTS/EventTable）：`TutorialOp` 加 `Research = 8`（排在 `Container = 7` 后）；`TutorialDetector.content/kind` 与 `TutorialLeaf.content/kind` 复用（无新字段）；`op:"research"` 只接受 `op`/`mode`/`content`/`kind`（其它字段 → `field '<字段>' is not allowed in a 'research' detector`）：`content` 必写非空（缺 `a research detector needs content`、非串 `content must be a string`、空 `content must not be empty`），`kind` 可选非空合法 kind 名（非串 `kind must be a string`、空 `kind must not be empty`、未知 `unknown kind '<值>'`，大小写敏感存规范小写），`mode` 缺省 persistent；与 key/build/container 共用 8 叶/16 节点/深度 8 预算；未知 op 消息 `unknown op '<值>'; the ops are key, build, container, research, and, or, xor and not`；`append_node` 编译 `leaf.op=Research` 并保留 `content`/`kind`；`render_requirement` 加 `tutorial.requirement.research` 分支（`content_display_name(locale, kind, content)` 与 build 相同回退）；`tutorial_tick` 加 `Research` 分支（`latched_already` 时 computed=true 不调探针；否则 `input->research` 有效则 `researched(context, leaf->content, leaf->kind)`，无 input/无 research/回调空 → false，不是读取错误、无 on_error；统一锁存 persistent、temporary 每帧）。`ui.ecfg` 三语言加 `tutorial.requirement.research`（en `RESEARCH {}`、简 `研究{}`、繁 `研究{}`；文件 :89/:295/:501）。`TutorialResearchProbe{void* context, bool (*researched)(context, content, kind)}` 与 `TutorialInput.research`（默认 nullptr，仅本次调用有效）在 tutorial_input.h。
* **helper 与 app 接线**（`include/mine/research.h`、`src/research.cpp`、`include/mine/app.h`、`src/app.cpp`；`src/world.cpp` 未改）：`research_researched(const ContentRegistry&, const ResearchState&, content, kind = {})`（research.h:42-45、research.cpp:172-185）：content 空 / 未知 kind（含大小写不符）/ 未注册 content → false；kind 非空 → `registry.find(kind, content)` 后 `state.researched(kind, id)`；kind 空 → 遍历全部 `ContentKind` 任一 kind 同名内容已研究 → true；**不依赖 `ResearchTree` 是否构建/科技树是否打开**，非研究内容无状态行自然 false。app：`MineApp::on_update` 世界界面分支（app.cpp:489-493）构造局部 `types::TutorialResearchProbe research_probe{this, &MineApp::tutorial_research_probe}` 并赋给 `TutorialInput.research` 后调 `tick_tutorials`；静态回调（app.h:181-184、app.cpp:1898-1902）context 空防御 false，否则 `research_researched(app->registry_, app->research_, content, kind)`。层 `tick_tutorials` 复制 input 时只覆盖 builds/build_count/containers，`research` 原样透传；研究界面/内容列表/存档界面暂停教程，研究完成后 Esc 回世界当帧 `handle_research_input` 先改 `screen_`、随后同一帧 `tick_tutorials` 即带新状态探针运行（冒烟日志验证 `study_storage completed` 当帧出现）。研究状态由 `RSCH` 保存；`TUTS` 仍版本 2、无新字段/新状态。
* **演示包**（`games/mine/tests/data/research_tutorial_demo/`，新；不新增任何内容定义，只用本体石头仓库/石头/任务方块）：`pack.ecfg`（`id:"research_tutorial_demo"`、`name:"Research tutorial demo"`、`version:"0.1"`）；`layers.ecfg` 给 story 追加一层 `research_showcase`（排在本体 `entrance::` 之后 → index 1，故事共 2 层、HUD LAYER 2/2；16×9×3 泥地）：(5,4) 层 2 本体 `warehouse::stone` + `container:: items:["stone",50]`（容量 100，研究要 20 石 → 付完 30/100）、(7,1) 层 2 2×1 `structure::task_block` tutorial ui 0.02/0.10，教程链：`study_storage`（`id:"study_storage"`，描述 `Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.`，`op:"research" content:"stone" kind:"warehouse"`）→ `press_c`（`id:"press_c"`，描述 `Press C to centre the view.`，`op:"key" key:"C" trigger:"press"`）。本体石头仓库是研究树 `INTRO` 根节点（`research::`），进入科技树默认已选中，Enter 即研究（扣 20 石、解锁、写 `RSCH` 并随存档保存）。
* **测试（本机实跑）**：debug 构建 exit 0，ctest **49/49**（10.52s）；release 构建 exit 0，ctest **49/49**（3.88s）。`test_tutorial` 86/2142 → **97 用例 / 2429 断言**（本轮 +11：核心 8 + 层 3）：核心 `a_research_detector_parses_with_defaults_kind_and_mode`（:8045）、`the_tutorial_rule_refuses_bad_research_detectors_and_its_field_list`（:8118）、`research_detectors_compile_to_leaves_and_mix_with_other_leaves`（:8203）、`the_requirement_of_a_research_detector_names_the_researched_content_in_every_language`（:8306）、`a_research_probe_value_drives_the_research_leaf`（:8416）、`a_temporary_research_leaf_rechecks_every_tick`（:8535）、`a_persistent_research_leaf_latches_and_stops_asking`（:8660）、`a_research_detector_combines_with_keys_and_nested_operators`（:8767）；层 `a_layer_research_leaf_reads_the_callers_probe`（:8944）、`the_layer_passes_research_through_and_a_kindless_leaf_asks_for_any_kind`（:8986）、`a_latched_layer_research_leaf_stops_asking_and_a_temporary_one_does_not`（:9020）。`test_research` 13/141 → **15 用例 / 172 断言**（+2：`research_researched_answers_a_named_kind_from_the_state`（:424）、`research_researched_without_kind_accepts_any_kind_with_that_name`（:456））。`test_text` 9/521 → **9 用例 / 523 断言**（新 key ×3 语言）。`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87、`test_game_save` 22/388、`test_content_runtime` 12/425 均不变。
* **无头真输入冒烟（本机实跑，debug 二进制 `--headless --frames 200000 --size 1280x720 --input-server 39611 --content games/mine/tests/data/research_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en --save /tmp/research_smoke_save.t2dsave`，日志 `/tmp/research_smoke.log`，exit 0）**：加载 `content: 2 base pack(s) with 8 and 7 image(s), 1 pack(s) ... -> 8 registered, 5 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`（:17）；`world: the story describes 2 layer(s)`；`world: layer 1 is 16x9 with 3 tile layer(s): 146 plot(s), 0 ticking, 66 mirrored, 147 cell(s)`。起层面板 `TUTORIAL 1/2`、`RESEARCH STONE WAREHOUSE`、描述 `Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.`（`/tmp/research_smoke_initial.png`）。双击仓库 (470,365) → :101 `world: selected warehouse #1 at 5,4`、:102 `world: it holds 50 of 100 (1 slot(s))`；`key press B` 开侧栏 → 点顶行 `TECH` 按钮（**实际坐标 (1018,178)**，侧栏顶行关闭/`>`/`TECH` 同一行；`/tmp/research_smoke_sidebar.png`）→ 科技树界面（`TECHNOLOGY`；`/tmp/research_smoke_screen.png`）→ `key press Enter` 研究 → :114 `sandbox: RESEARCHED STONE WAREHOUSE`（存档写 `--save` 指定 /tmp 文件；`/tmp/research_smoke_researched.png` 显示 `RESEARCHED` 按钮与底部状态、仓库 30/100）→ `key press Escape` 回世界：**同一帧** :117 `world: tutorial 'study_storage' completed`；按 B 关侧栏 → `/tmp/research_smoke_after.png`（`TUTORIAL 2/2`、`PRESS C`、`Press C to centre the view.`、仓库 30/100 STONE x30、底部 `RESEARCHED STONE WAREHOUSE`）→ `key press C`：:122 `world: tutorial 'press_c' completed`、:123 `world: all tutorials completed`（`/tmp/research_smoke_done.png`，面板消失）。
* **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_research_en.png`（起层：`TUTORIAL 1/2`、`RESEARCH STONE WAREHOUSE`、描述 `Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.`）、`tutorial_research_done_en.png`（研究完成 + Esc 回世界并关侧栏：`TUTORIAL 2/2`、`PRESS C`、描述 `Press C to centre the view.`）：
    ![Tutorial panel before researching: TUTORIAL 1/2, RESEARCH STONE WAREHOUSE, Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.](images/tutorial_research_en.png)
    ![Tutorial panel after researching and returning to the world: TUTORIAL 2/2, PRESS C, Press C to centre the view.](images/tutorial_research_done_en.png)
* **限制与留白**：research 检测器是**状态检查**不是事件（教程开始前已研究、读档后已研究都算满足；“新研究”需靠前置教程/条件）；未知 content 不报错但永不满足；`kind` 省略=同名任意 kind 的研究节点（研究树节点名全局唯一），写错/大小写不符解析拒绝；`research_researched` 只查 `RSCH` 与注册表，不检查 `ResearchTree`/`min_layer`/前置节点（正常游戏由科技树规则把关）；当前本体只有石头仓库一个研究节点，`kind` 用于消歧与需求显示名；research 叶无 `on_error`/读取错误分支（缺失探针只是 false）；persistent 锁存后不再探针、temporary 每帧；研究状态存 `RSCH`、不进 `TUTS`（TUTS 仍版本 2，无新字段/新状态；读档/重载后研究叶按当前 `RSCH` + 当前注册表在下次世界界面 tick 求值，除非 TUTS 已恢复锁存位）；没有取消/遗忘研究动作；研究界面/内容列表/存档界面暂停教程，Esc 回世界当帧即可见；不改 `world.cpp`/事件表/触发计数/本体内容/旧 demo。详见 §1.63 ⑦。**§1.64 起 `op` 再加第五种叶子 `dialog`（非任务、独立成条教程、蓝色 NEXT 点击推进、无需求/无变量/无 `on_error`；TUTS 仍版本 2、页不存档；演示在 `dialog_tutorial_demo`）。**
### M2 交付状态（五十六）：教程 `dialog` 检测器（非任务提示文本 + 蓝色 NEXT 点击推进）+ UI/层测试/演示包（已落地，含单测与无头真输入冒烟）

设计者原话见 §1.64（"非常感谢，现在添加下一个检测器，dialog，这个不是任务，只按照预设的顺序和内容显示提示文本，ui上会有一个蓝色高亮的下一段文字，点击后显示下一段文本，显示完成后进入下一阶段教程。顺便夸奖writer"）。

* **核心解析/编译**（`include/mine/types/tutorial.h`、`include/mine/runtime/content/components.h`、`src/tutorial.cpp`、`assets/text/ui.ecfg`；未改 world.cpp/TUTS/EventTable/研究/容器/旧 demo）：`TutorialOp` 加 `Dialog = 9`（tutorial.h:44-55）；`TutorialDetector.texts`（:108-110）与 `TutorialLeaf.texts`（:144-162）；`TutorialSpec` 的 description 对 dialog 可空（:119-120 注释）；`kMaxTutorialDialogTexts = 16`（components.h:318-319）；`TutorialData.dialog[kMaxTutorialLeaves]`（components.h:340-359，+32 字节，transient）；`TutorialFunctions` 末尾 `dialog_page`/`dialog_advance`（components.h:387-397）；`op_from_name` 加 `dialog`（tutorial.cpp:41）；未知 op 消息 `unknown op '<op>'; the ops are key, build, container, research, dialog, and, or, xor and not`（:108）；`parse_detector` Dialog 分支（:271-301：`check_fields({"op","texts"})`；缺 `a dialog detector needs texts`；`texts must be an array`；空 `texts needs at least one text`；>16 `at most 16 dialog texts are allowed`；非串项 `a dialog text must be a string`；空项 `a dialog text must not be empty`；预算 `at most 8 leaves`；缺省 persistence persistent 但无 mode；`parsed.texts` 按序保存）；`append_node` 复制 `leaf.texts`（:511-517）；`detector_contains`（:540-547）；`read_tutorial_rule`（:647-660 在 description 校验前 peek `detector:: op == "dialog"`：dialog 允许缺 description，非 dialog 仍 `tutorial '<entry>' needs description`，有 description 仍校验非串/非空；:679-683 非根/混合树拒绝 `a dialog detector must be the whole detector of its tutorial`；:685-696 dialog 教程写 `judge`/`retry`/`on_fail` 任意值即拒：`judge is not allowed in a dialog tutorial` / `retry is not allowed in a dialog tutorial` / `on_fail is not allowed in a dialog tutorial`）；`render_requirement` `case Dialog: return std::string{}`（:868-870，无需求文案/不新增 requirement key）；`ui.ecfg` 三语言 `tutorial.dialog.next`（:90 `NEXT`、:297 `下一段`、:504 `下一段`）。
* **状态、函数表、视图与 tick**（`components.h`、`tutorial.h`、`src/tutorial.cpp`）：`TutorialData.dialog[8]` 每叶当前页（0 起，== 段数表示全部显示完，不入 TUTS）；`reset_state` 清全部 dialog 页（:1189-1196）；`tutorial_restore` 清全部 dialog 页（:1456-1457）；tick 新增 Dialog 分支（:1276-1285）：`computed = data->dialog[node.leaf] >= leaf->texts.size()`（显示完才为真；tick 从不改页）；根真时统一 `advance`（`current+1`、`reset_state`）并写 `world: tutorial '<id>' completed`（全完成加 `world: all tutorials completed`）；无 judge/retry/on_fail/读取错误/变量/elapsed/container；`dialog_leaf_of` + `tutorial_dialog_page`（夹到 text count；非 dialog/越界/空指针 0）+ `tutorial_dialog_advance`（page<count 自增写回返回新页，否则原页；非 dialog/非法 0 不改）（:1489-1523）；`kTutorialFunctions` 追加两表项（:1541-1542；`header.struct_size == sizeof(TutorialFunctions)`）；`Tutorial` 视图方法 `dialog()/dialog_texts()/dialog_text(index)/dialog_page()/dialog_advance()`（tutorial.h:250-264，tutorial.cpp:1040-1085；`dialog_leaf` 私有 :273-274）；`tutorial_requirement_text` 对 dialog 返回空（三语言）。TUTS 仍 **版本 2**、无新字段：dialog 页不入档，读档/restore 从第一段重显，完成后下一教程进度正常保存；无事件监听/触发计数变化。
* **app 面板与点击**（`include/mine/app.h`、`src/app.cpp`）：Palette 加 `dialog_next = ore::make_rgba(110, 180, 255)`（app.cpp:144-146，RGB 110,180,255，仅 NEXT 用）；共享布局 `TutorialPanelLine`/`TutorialPanelLayout`（app.h:393-411）与 `tutorial_panel_layout`（app.cpp:3867-3962）供绘制与命中；非 dialog 面板保持原行为（title accent → requirement text 空跳过 → description dim 空跳过，同测量/换行/宽高/夹取/`draw_line`）；dialog 顺序：标题 accent → 可选 description dim（`locale.text`→`interpolate`）→ 当前段文本正文色（`page < dialog_texts()` 取 `dialog_text(page)`→`locale.text`→`interpolate`；defensive `page >= texts` 显示最后一段且无 NEXT）→ 蓝色 `locale.text("tutorial.dialog.next")`（仅 `page < dialog_texts()` 时画行并算 `next_hit` = 文本测量矩形 + 4*unit_ 边距；每页含最后一页）；`draw_tutorial_panels`（app.cpp:3984-4005）按共享布局绘制；`dialog_next_clicked`（app.cpp:3964-3982）按 `plots()` 逆序（后画在上）命中运行中 dialog 面板 `has_next && next_hit.contains(point)` → `tutorial.dialog_advance()` 并 return true 消费；`handle_world_input`（app.cpp:2738-2746）左键按下分支最前 `if (mouse_pressed(Left) && dialog_next_clicked(mouse)) { /* 已消费 */ } else if (...原条件...) { ...原拖拽/点选/放置/侧栏/地图点击... }`——不进入点击目标，且不要求鼠标在地图区域内；同帧其余部分（按键/世界 refresh/tick/指针更新）照常；点面板其它位置/非 dialog 面板不消费照旧。时序：`on_update` 先 `handle_world_input`（改页）→ 同帧 `tick_tutorials`：非最后一页同帧显示下一段；最后一页同帧推进下一教程并立即切面板；未点击永不自动推进。研究/内容列表/存档界面暂停教程照旧。
* **演示包与真输入冒烟**（`games/mine/tests/data/dialog_tutorial_demo/`，不新增内容定义，只用本体任务方块/地板）：`pack.ecfg`（id dialog_tutorial_demo、name "Dialog tutorial demo"、version 0.1）；`layers.ecfg` 给 story 追加层 `dialog_showcase`（排在 entrance 后 → index 1，故事 2 层、HUD LAYER 2/2；16×9×3 泥地 `floor layer 0 dirt`）：层 2 (7,1) 2×1 `structure::task_block`（占 (7,1)-(8,1)）tutorial ui 0.02/0.10，链 `welcome`（id welcome，**不写 description**；`op:"dialog"` texts `["Welcome to the mine.", "Drag drops onto a warehouse to store them.", "Click NEXT to continue."]`）→ `press_c`（id press_c，description `Press C to centre the view.`；key C press）。**真输入无头冒烟**（debug 二进制 `--headless --frames 200000 --size 1280x720 --content games/mine/tests/data/dialog_tutorial_demo --world story --world-view 1 --mine-layer 1 --lang en --input-server 39613 --save /tmp/dialog_smoke_save.t2dsave`，脚本 `/tmp/dialog_smoke.py`，日志 `/tmp/dialog_smoke.log`，exit 0）：:17 `content: 2 base pack(s) with 8 and 7 image(s), 1 pack(s) with 0 and 0 image(s), 0 mod(s) ... -> 8 registered, 5 plot definition(s), 1 item definition(s), 2 story layer(s), 0 error(s)`；:39 `world: the story describes 2 layer(s)`；:40 `world: layer 1 is 16x9 with 3 tile layer(s): 145 plot(s), 0 ticking, 66 mirrored, 146 cell(s)`。NEXT 蓝色 RGB (110,180,255) 像素定位命中框约 x 39-61、y 144-151，取中心 **点击 (50,147)** 三次（`mouse move 50 147`+`mouse click left`）：第 1 次 → 第二段 `Drag drops onto a warehouse to store them.`；第 2 次 → 第三段 `Click NEXT to continue.`；第 3 次（最后一页）→ 同帧 :102 `world: tutorial 'welcome' completed`、面板立即 `TUTORIAL 2/2` `PRESS C` `Press C to centre the view.`、无 NEXT；按 C → :106 `world: tutorial 'press_c' completed`、:107 `world: all tutorials completed`。截图（1280×720，已目视）：`/tmp/dialog_smoke_1.png`（TUTORIAL 1/2、Welcome to the mine.、蓝色 NEXT）、`/tmp/dialog_smoke_2.png`（第二段+蓝色 NEXT）、`/tmp/dialog_smoke_3.png`（第三段+蓝色 NEXT）、`/tmp/dialog_smoke_done.png`（TUTORIAL 2/2 PRESS C）、`/tmp/dialog_smoke_complete.png`（面板消失）。日志无 selected/drag/drop 行，HUD `POINTER OFF THE MAP`（点击坐标在地图左侧 void 且被消费）。另用本体 `tutorial_demo` 起层核对非 dialog 面板（TUTORIAL 1/3、PRESS B、Press B to warm up.）与之前一致。
* **测试（本机实跑）**：debug 构建 exit 0，ctest **49/49**（7.16s）；release 构建 exit 0，ctest **49/49**（3.17s）。`test_tutorial` 97/2429 → **106 用例 / 2864 断言**（本轮 +9：核心 6 + 层 3）：核心 `a_dialog_detector_parses_with_optional_description_and_texts`（:9141）、`the_tutorial_rule_refuses_bad_dialog_detectors_and_fields`（:9212）、`dialog_detectors_compile_to_one_leaf_and_have_no_requirement`（:9363）、`a_dialog_leaf_page_is_read_and_advanced_through_the_view`（:9458）、`a_dialog_tutorial_advances_only_once_every_text_was_shown`（:9645）、`a_dialog_page_is_not_saved_and_a_load_shows_the_first_text_again`（:9738）；层 `a_layer_dialog_advances_on_clicks_and_then_moves_on`（:9845）、`a_single_text_dialog_finishes_on_its_one_click`（:9913）、`restore_clears_a_dialog_back_to_its_first_text`（:9963）。`test_text` 9/523 → **9 用例 / 525 断言**（`tutorial.dialog.next` ×3 语言）；`test_content_runtime` **12/425 不变**（`TutorialData`+`dialog[8]`、`TutorialFunctions`+2 表项后 static_assert/表大小仍通过）；`test_research` 15/172、`test_game_save` 22/388、`test_sys_building` 10/187、`test_mod_runtime` 6/110、`test_events` 14/87 均不变。
* **截图证据**（lead 用真实输入生成，文件名固定）：`tutorial_dialog_en.png`（起层：`TUTORIAL 1/2`、`Welcome to the mine.`、蓝色 `NEXT`）、`tutorial_dialog_second_en.png`（第 1 次点击 NEXT 后：`TUTORIAL 1/2`、`Drag drops onto a warehouse to store them.`、蓝色 `NEXT`）、`tutorial_dialog_done_en.png`（点完所有段进入下一教程：`TUTORIAL 2/2`、`PRESS C`、`Press C to centre the view.`、无 NEXT）：
    ![A dialog tutorial on its first text: TUTORIAL 1/2, Welcome to the mine., and a blue NEXT.](images/tutorial_dialog_en.png)
    ![The dialog tutorial after one NEXT click: TUTORIAL 1/2, Drag drops onto a warehouse to store them., and a blue NEXT.](images/tutorial_dialog_second_en.png)
    ![The tutorial after the last dialog text was clicked: TUTORIAL 2/2, PRESS C, Press C to centre the view.](images/tutorial_dialog_done_en.png)
* **限制与留白**：dialog **不是任务**：无需求文案/需求行、无变量、无 `judge`/`retry`/`on_fail`/失败分支；必须**独立成条教程**（不能 and/or/xor/not/混合/多个）；`texts` 1..16 条非空字符串（字面或字符串 id，显示时 `locale.text`+`interpolate`）；`description` 可选（写了仍校验非空并照常 dim 显示）；必须显示完所有段并在最后一页**再点一次** NEXT 才满足（不自动推进）；页进度是临时显示状态**不入 TUTS**（TUTS 仍版本 2、无新字段，读档/restore 从第一段重显）；只消费落在 NEXT 命中矩形的一次左键（面板其它位置/非 dialog 面板/其它点击照旧作用于原目标）；多个面板重叠按绘制顺序最上层；**只能点击 NEXT 推进**（没有键盘/J 键推进）；没有头像/音效/打字机动画/其它文案（除 `tutorial.dialog.next`）；dialog 不经过事件表/不新增触发器/触发计数不变；不改研究/内容列表/存档界面暂停教程规则；不改 `world.cpp`/EventTable/本体内容/旧 demo；无新增变量/需求 key。详见 §1.64 ⑧。

### M1 验收标准（已满足）

1. 本文档存在，且代码中**没有任何预设的游戏内容**（资源/结构/配方/建筑清单均无硬编码）。
2. `mine_game` 启动后显示开始界面，可 ↑/↓ 选择、←/→ 修改、Enter 确认、Esc 退出。
3. 开始界面提供：世界类型（故事 / 无尽）、种子（无尽时可改、可随机）、以及单机 / 主持 / 加入 / 退出。
4. 选择后进入会话界面，显示本次会话的**世界类型、角色、种子**，并明确标注"层内容尚未提供"。
   （M2.8 之后：故事有层数据时这一行改成 `STORY DATA: N LAYER(S)`，只有一层都没有时才说"尚未提供"——见（五）。）
5. 菜单逻辑有纯 CPU 单测（无 GPU、无线程、毫秒级）。
6. 开始界面与会话界面各有 1 张离屏截图作为视觉证据。

---

## 9. 技术映射

**复用 Tile2D（不重复造）**：确定性 tilemap（多层 + 层掩码碰撞 + 序列化）、`Tileset`、`Rng`、
`ByteWriter/Reader`、日志、CLI、`.ecfg` 读取器；传输层 `ILink`（共享内存 SPSC 环 / KCP over UDP）、
消息分帧与握手、地图分块传输；渲染（`SpriteBatch`、字形图集、`TextRenderer`、`TilemapRenderer`）；
测试基建（`t2d_add_test`、离屏回读测试）。

**随横版演示一起删除的**（不是本项目的目标，留着会把设计往横版形状上带）：平台跳跃的 `World`、
它的快照格式与命令位、客户端预测/和解/插值、`ServerHost`/`LocalClient`、三个演示程序
（`tile2d_game`/`tile2d_server`/`tile2d_bot`）、内置平台 tileset 与程序化 tileset 图集、演示关卡与
其截图。传输层本身是内容无关的，全部保留并被 `test_kcp` / `test_protocol` 覆盖；
游戏的模拟、快照与预测在 M2/M3 按那时的内容重建（见 §8）。

**游戏新增**：

* `[已实现]` `mine_core`：会话配置（世界类型 / 角色 / 种子）、开始界面模型、内容注册表与
  每存档 id 表——纯逻辑，无 Ore 依赖。
* `[已实现]` `mine_app`：Ore 应用外壳 + 界面状态机（开始界面 ⇄ 会话界面）+ 绘制。
* `[已实现]` `mine_game`：可执行程序（`--world`、`--seed`、`--host`、`--connect`、`--start`、
  `--headless`、`--frames`、`--screenshot`）。
* `[已实现]` 配置读取器 `t2d/core/ecfg.h`（`.ecfg` 格式，严格报错带行列号）与内容加载器
  `mine_core/content_loader.h`；单测 `test_ecfg`、`test_content_loader`。
* `[已实现]` **字体引擎与多语言**：自研 TrueType/CFF 解析 + 解析式抗锯齿栅格化 + 字形图集 +
  排版（`t2d/text/*`、`t2d/render/{glyph_atlas,text_renderer}`），界面字符串按 id 从
  `assets/text/ui.ecfg` 取，支持 `en / zh-Hans / zh-Hant` 并可运行时切换；中文界面截图见
  `docs/TEXT.md`。单测 `test_font`、`test_cff`、`test_text`。
* `[已实现]` **单层沙盒**：`mine_core/sandbox.h`（网格、内容面板、光标、相机、按名字重载、
  布局序列化、文字导出）+ `mine_app` 的沙盒界面；单测 `test_sandbox`；说明 `docs/SANDBOX.md`。
* `[已实现]` **多层瓦片地图**：`TileMap` 支持 1..32 个瓦片层（构造参数，默认 1，因此所有既有调用
  行为不变）、按层掩码的碰撞/危险/单向/射线查询、`topmost()`、逐层填充与计数、逐层 ASCII 读写与
  盖章（`stamp_ascii`）；序列化格式升到 v2（逐层 RLE，运行不跨层），校验和与层数一起哈希。
  渲染器按层自下而上绘制。单测 `test_tilemap`（17 用例 / 359 断言）
  与离屏像素测试 `test_render_offscreen`（高层覆盖低层、掩码选层）。
* `[已实现]` 沙盒支持瓦片层：`--tile-layers / --layer / --fill-layer`，`[ ]` 切换当前层，非当前层压暗，
  光标处的"格子"报告整叠内容；布局文件（magic `MSB2` + 一个版本字节，当前 3）逐层存取。
* `[已实现]` **相机（框架）**：`t2d/core/camera2d.h`——世界↔屏幕映射、以锚点缩放、`fit`、`clamp_to`、
  `visible_cells`（剔除范围）。纯数学、无 GPU；沙盒的相机就是它，单测 `test_camera2d`。
* `[已实现]` **大图存储（游戏）**：`mine/content_grid.h`——每格 32 位的内容引用（id/kind/缺失标志）、
  按层惰性分配、O(1) 已放置计数；沙盒改用它，世界地图将来用它。单测 `test_content_grid`。
* `[已实现]` **大图绘制**：只走 `visible_cells()`，超过四边形预算时按块采样（`draw_step_for`），
  低缩放自动关掉网格线与标签；沙盒状态栏新增 `VIEW`（像素/格、可见格数、丢帧警告）与 `STORAGE` 行。
* `[已实现]` **框架修复**：`Application::run()` 退出顺序改为 `wait_idle()` → `on_shutdown()`（此前无头运行
  必然 `VK_ERROR_DEVICE_LOST`）；`AppConfig::upload_segment_size`（每帧动态数据段大小，默认 1 MiB，mine 用 4 MiB）。
* `[已实现]` **沙盒试玩（playtest）**：`P` 在同一层上切换“编辑 / 试玩”，`--playtest 1` 直接进入。
  试玩按**游戏的方式**画这一层（所有瓦片层自下而上、不压暗、贴图按格子铺满，没有网格线、标签、面板与
  状态栏），按**游戏的方式**操作（只有相机与指针：方向键/WASD 连续平移、滚轮或 `+`/`-` 缩放、中键拖动、
  `C` 复位；指针指着哪一格就在哪一格画框，底部一行 HUD 说出那一格是什么）。切换只换视口、不重置相机，
  所以“看的就是刚才在改的那块”。它**不是玩法**：没有模拟、需求、推进与动作（动作表属 §7.14），也没有
  角色——它验的是引擎这一半，并且是 M2 世界视图的第一个使用者。纯逻辑侧：`SandboxModel::point_at()` /
  `hovered()` / `point_at_cell()` / `set_viewport()`，单测 `test_sandbox`（28 用例 / 716 断言）。
  说明与截图：`docs/SANDBOX.md` §9。
* `[已实现]` **框架修复（文字行盒）**：`t2d::line_box()` + `layout_text()`（`t2d/text/text_layout.cpp`，
  `t2d::text`，**无 GPU 也能排版**）——pen 是第一行行盒的左上角，基线在它下方一个 ascent，
  `measure()` 的盒子就是 `draw()` 填充的盒子；行距是下限（盒子不短于字体自己的行高）。界面行高统一
  走 `line_for(size)`，开始/会话面板按内容定高，高亮条就是行盒本身（见 `docs/TEXT.md`）。
* `[已实现]` **框架修复（指针坐标）**：`ore::PixelScale` + `InputState::add_pointer_event()`——平台层把指针
  从窗口系统的 screen coordinates 换算成帧缓冲像素（逐轴；窗口尺寸为 0 时退化为 1.0），窗口尺寸或帧缓冲
  尺寸变化时重算，因子进启动日志；`Window::pixel_scale()` 供应用自己换算。单测 `test_input_map`（含 2 倍
  与 1.6667 倍缩放、退化尺寸、进入窗口后的首个事件不带增量）。
* `[已实现]` **内容包与模组包**：`mine/content_pack.h`（**一个目录 = 一个内容包**：若干内容文件 + 资源，
  可选 `pack.ecfg`；目录发现——它本身是包就用它，否则里面的每个包目录都是包；依赖排序）与
  `ContentPipeline`（本体内容包 → 内容包 → 模组包，同一个注册表、同一份报告）；
  `t2d/core/module.h`（动态库加载：`dlopen`/`LoadLibrary`、符号解析、
  错误报告、移动语义）与 `mine/mod_package.h`（清单解析、目录扫描、依赖拓扑排序、冲突报告、
  原生模块宿主与 C ABI 实现）；模组 SDK 头 `mine/mod_api.h`（版本化、只追加的 C ABI）；示例包
  `games/mine/tests/mods/*`（一个纯数据、一个原生）；沙盒 `--mods`、F5 连模组一起重载、状态栏 MODS 行。
  单测 `test_module`（5 用例 / 33 断言）、`test_mod_package`（9 用例 / 104 断言）。
* `[已实现]` **第一份本体内容：泥地**（§1.17）：`games/mine/content/floors.ecfg` 用 `floor:: dirt::`
  声明它，贴图 `content/art/floor_dirt.png` 与它放在一起。**本体内容是加载顺序的第一段**，
  不需要任何参数就会加载（`--content` 是在它之后追加）：沙盒打开就列出 `floor #1 DIRT`（M2.16 起名字
  来自字符串表），
  空格键铺到格子上画的就是这张贴图。为此补上的工程：**引擎会读的字段现在有两个**（`image`、
  `random_reverse`，后者读不懂会报告而不是当成假）；**图片对所有来源一视同仁**——本体内容、内容包、
  模组内容文件都按"相对声明它的那个文件"解析、校验、加载（此前只有内容包有这一步）。
* `[已实现]` **内容逻辑层（游戏）**：`mine::types`（`docs/TYPES.md`）——定义是数据、逻辑是 C++，
  这个命名空间是两半之间的契约，里面不出现任何内容名字。第一个类型是**地块基类**
  `types/tile.h`：kind + id（与地图格/存档同一套身份，名字永远问注册表）、**占地矩形**
  （锚点 = 左上角，`covers`/`cell_count`/`within`/`overlaps`，2×2/3×3/2×3 是同一个矩形而不是特例）、
  "内容是否还在"（消失时保留 id 与位置，回来按名字修好）、以及**渲染朝向**（`random_reverse` 开关 +
  `mirrored()` 结果 + `randomise_mirror(rng)`：地图初始化时用层自己的随机数掷一次，50% 左右翻转，
  开关为假的地块不消耗随机数，且它只关于渲染——做什么从不被镜像）。地块是一棵继承树：
  `SceneTile`（场景/矿物/地板：**没有每帧路径**，脏标记 + `refresh()`，调用方只为改过的东西付钱）→
  `EntityTile`（**继承场景地块**，所以世界变化时的按需刷新它一样有；在此之上**自己带节奏**，
  `Floor`（继承场景地块，只多一个 `is_floor()` 标记）、`SingleOre`（同上，只多一个 `is_ore()`
  标记：一格一块、可以挖出来的东西，散点生成器一格放一个），
  `period_seconds()` 0 = 每 tick、`advance(dt)` 到点才跑，余数留下、长帧只跑一次并把整段时间交给
  `on_update(elapsed)`）。因为实体地块**是**场景地块，"要不要 tick"由**层在创建时**分列表决定，
  不靠运行时判类型。纯逻辑、无 Ore 依赖，
  另有**定义器**（`types/tile_definition.h`）：把一条内容读成 `TileDefinition`（`image`、
  `random_reverse`），再由 `make_tile` 按类别造出地块（floor → `Floor`、machine → `EntityTile`、
  structure → `SceneTile`），加载时也读一遍这两个字段所以写错当场报告。
  单测 `test_mine_types`（14 用例 / 187 断言：身份与命名、占地的每一格、同层重叠、地图边界、
  内容消失后保留 id、场景地块"没人叫就不跑"、节奏与余数、长帧只跑一次、**机器既是场景地块又有节奏
  且两条路径互不代替**、**翻转掷骰的 50% 与同种子可复现**、通过基类指针的多态与析构）。
  还没有用户：**M2 的模拟是它的第一个使用者**，而"一个机器具体做什么"是设计者的内容（§7.3/§7.4/§7.7）。
* `[已实现]` **内容列表（游戏）**：`mine/content_list.h`——把一次加载摊成一张表：一行一个来源
  （本体文件 / 内容包 / 模组包），按加载顺序，**失败的那些也在表里**（一个解析不了的包同样是一行），
  每行给出它注册的每一条内容与 id、贴图数、`NATIVE` 标记与状态 `OK` / `PARTIAL` / `FAILED`；
  展开一行看它注册了什么，`MESSAGES` 区放这次加载自己、不属于任何一行的问题（某一行的错误不在那里重复）。
  入口：开始界面 `CONTENT` 行、沙盒 `F6`、`--content-list 1`；列表里 `F5` 即重载。
  数据侧由 `ContentPipelineReport::sources` 提供（`ContentPipeline` 逐来源记录，`ModHost` 现在把
  **被拒绝的清单**也记进报告，所以"这个包在这儿、它没加载"看得见）。单测 `test_content_list`
  （9 用例 / 238 断言）。说明与截图：`docs/MODS.md` §5、`docs/SANDBOX.md` §10。
* `[已实现]` **调试输入服务器（框架）**：`ore/debug/input_server.h` + `--input-server <port>`——
  在 127.0.0.1 上开一个 TCP 端口，一行一条命令（`key` / `mouse` / `scroll` / `text` / `shot` / `quit`），
  喂给**窗口层填的同一个 `InputState`**，因此应用分不出真人按键与脚本按键。回复 `ok` 表示**帧循环已经应用**，
  所以"读到 ok 再截图"截到的就是这条命令之后的那一帧；`shot` 让一次运行能截多张；`timeout` 表示这条命令作废。
  窗口不一定敲得进去（Wayland 会话自己决定谁拥有键盘、嵌套合成器先截走事件、无头运行没有窗口），
  而这个服务器绕开的正是这些：脚本化验证不再依赖合成器、焦点与指针位置。配套的两处框架修正：
  无窗口运行时帧循环同样调用 `begin_frame()`（否则一次按下会被读成永远按下），mine 的输入处理器改用
  `Application::input()` 而不是 `window()->input()`（无头运行因此可被驱动）。另外 `--platform wayland|x11|null`
  可以指定窗口系统（GLFW 默认自己挑）。单测 `test_debug_input`（6 用例 / 103 断言，含真实 socket 往返）。
* `[已实现]` **世界（游戏）**：`mine/world.h`——`MineLayer`（地图格 + 地块 + 块索引 + 层自己的骰子）
  与 `MineWorld`（种子、层形状、生成器、**只有被进入的那一层在内存里**）。`place()` 把一条内容变成地块：
  按类别造类（`make_tile`）、掷一次翻转骰子、把占地写进每一格、进块索引，**占地放不下、同层重叠、
  注册表里没有这条内容都当场拒绝并说明**（不半途放下）。两条推进路径 `refresh()`（只为脏的付钱）与
  `tick(dt)`（只走"会跑的"）各一帧一次。查询：`ref_at`（格子）、`plot_at`/`top_plot_at`（占地感知、
  走块索引）、`blocks(掩码, 格)`（掩码挡路由，图外算挡路）、`for_each_plot_in(矩形, 访问者)`
  （跨块的地块只访问一次）。单测 `test_world`（12 用例 / 130 断言）。
* `[已实现]` **定义留下来给建层用**：`ContentDefinitions`（`content_loader.h`）——管线本来就逐文件读
  `tile_definitions` 好把写错的字段当场报出来，现在把它**留下**并合进 `ContentPipelineReport`，
  于是"这块内容能不能掉头"由数据决定，建层不再猜。
* `[已实现]` **世界视图（游戏）**：会话界面 `Enter` 或 `--world-view 1` 进入矿场的一层；
  `--layer-fill bands|scatter` 是调试填充；`[ ]` 换层、`C` 复位、`F5` 重载并重建、
  `F6` 内容列表、`Esc` 回会话界面。绘制走 `draw_layer_images()`：**按不同图片分批**（`docs/MODS.md` §0）、
  每个地块画满自己的占地、`mirrored` 把 uv 的 u 轴反过来。
* `[已实现]` **游戏自己找内容（框架 + 游戏）**：`t2d/core/executable.h`——`executable_path()`（Linux 走
  `/proc/self/exe`、Windows 走模块句柄、macOS 走 `_NSGetExecutablePath`，拿不到就回空串）与
  `parent_directory_of()`（纯字符串规则，可无文件系统测试）；`mine/content_search.h`——
  `packs_beside()` 与 `default_content_directories()`：可执行文件旁边的 `packs/` 第一顺位、
  工作目录下的第二顺位、同一目录只算一次、只有存在的才进列表。单测 `test_executable`（2 用例 / 18 断言）
  与 `test_content_search`（5 用例 / 41 断言，含"一个目录里同时放包和模组、两者都加载且无冲突"）。
  顺带定下一条规则：**带 `mod.ecfg` 的目录不是内容包项目**，`ContentPack::scan_directory` 不再往里递归。
* `[已实现]` **框架修复（重载会丢设备）**：重载内容时替换纹理前先 `renderer().wait_idle()`——
  上一帧可能还在 GPU 上读那张纹理，销毁在用的纹理会 `VK_ERROR_DEVICE_LOST`（`sync.cpp:72`，
  退出码 134）。复现步骤与修后数字见 §8 的 M2 交付状态。
* `[已实现]` **代码表（框架）**：`t2d/core/object_file.h` + `t2d/core/code_table.h` + `tools/codetab`——把系统
  编译器编出来的目标文件打成一张表（`.codetab`），运行时在内存里合并多张表、建一张符号表、**在合并之后**填
  所有重定位。于是"模组覆盖本体函数"与"模组覆盖虚函数、本体的虚调用改道"都成立（实测 11 → 101、25 → 97）。
  设计、边界与实测数字：`docs/TABLES.md`；公开面与版本规则：`docs/ENGINE_API.md`。
* `[已实现]` **整块本体进表，可执行文件变启动器（游戏）**：`mine.codetab` 里是**整个游戏**，由工具链编
  （release 818 节 / 2585 符号 / 9891 重定位 / 1.26 MiB；debug 6011 / 20457 / 27140 / 3.80 MiB），
  `mine_game` 只做启动：收集表
  （本体表 + `--table` + `packs/*.codetab`）、合并、校验公开面与版本、调用入口符号 `mine_game_main`。演示模组
  `mods/demo_mod/mod.codetab` 顶掉本体一个函数：输出从 `Mine, unmodified` 变成 `Mine, modded`。
* `[已实现]` **发布包与开发包（工程）**：`mine_package` 出 `mine-0.1.0-Release.zip`（启动器 + 表 + `engine.api` +
  界面文本 + 本体内容包 + 着色器 + `packs/` 模板，strip 后约 0.9 MiB），`builddev` 出 `mine-dev-0.1.0-Debug.zip`
  （头文件含生成的 `config.h` + `engine.api` + 本体表 + `codetab` + 模板 + 文档）。两个包都在"只有解压目录"的
  环境里实跑过：`0 error(s)`。
* `[已实现]` **框架修复（同一份定义两个函数体）**：GCC 在 `-O3` 下会把同一个 vague linkage 函数吐成两份不同的
  机器码（实测 253 与 744 字节），旧的合并按"组内位置"去重，留下小的那份却把大的那份的重定位写了进去——
  Release 包一启动就报 "a relocation runs past the section"。现在按**组签名 + 节名 + 字节**认同一份定义，字节
  不同就各留各的；被丢掉的拷贝连同它的重定位一起丢；`from_objects` 还会拒绝任何越界的重定位，于是这类问题
  变成**构建失败**而不是坏包（回归测试在 `test_code_table`）。
* `[已实现]` **界面文本跟着包走（工程）**：`assets/text/ui.ecfg` 现在优先从**可执行文件旁边**读
  （`mine/content_search.h` 的 `ui_text_beside()`），源码树只是构建目录里跑游戏时的回退——包拷到别的机器上
  也还有文字，而不是一串 id。
* M2 还差：**层规则的内容**——格式已落地（`layer::` 的 `size::` 与 `floor::`，见下面的"（二）"），
  还在等设计者的 §7.3、§7.4、§7.8、§7.9：每层生成哪些资源/结构、一张图的每个瓦片层放什么、
  故事有多少层；**层间通道与解锁**（§7，当前唯一确认的解锁条件是"本层需求全部完成"）、
  以及模组的 tick/行为钩子（等模拟的形状定了再往 ABI 末尾追加）。
* M3：需求与提交渠道、物流与加工（按设计者清单）。
* M4：内容数据、存档、联机回归。

---

## 10. 非目标（工程边界）

* 不做 3D、体素、复杂光照、大规模粒子。（"多边形风格"指的是 2D 贴图的美术风格，不是 3D 建模。）
* 不做玩家角色/化身：没有角色贴图、角色移动、角色碰撞，也没有"出生点"（§1.11）。
* 不做矢量多边形渲染：贴图是图片资源（PNG），"多边形"是美术风格，不是渲染方式（§1.10）。
* 不预设任何玩法内容（战斗、敌人、经济、成就……）——需要就由设计者提出。
* M1 界面只支持 ASCII 大写（框架内置 5×7 位图字体）；中文界面需换字体，等设计者确认（§7.12）。
* 不做横版动作（重力 / 跳跃 / 单向平台）：框架里曾经的横版演示已删除，游戏是平面俯视无重力。
* 不引入第二套网络栈，联机一律走 Tile2D 的 `ILink`（共享内存 / KCP）与同一套分帧握手。
* 沙盒是开发工具，**不是第三种玩法模式**：它不含内容、不做地形生成、不对布局文件承诺存档兼容
  （见 `docs/SANDBOX.md`）。

---

## 11. 术语

| 术语 | 含义 |
|---|---|
| 层（Layer） | 矿场的一层，一张独立地图实例，带资源/结构/需求描述 |
| 地块（Tile） | 地图中占据格子的**固定物体**（地板、矿物、机器…），可以占 1 格或 2×2、3×3、2×3 等；基类 `mine::types::Tile`（§1.12） |
| 场景地块（SceneTile） | 构成矿场的地块（场景、矿物、地板）：**仅在需要时更新**，没有每帧成本（§1.13） |
| 实体地块（EntityTile） | 功能地块（机器…）：**继承场景地块**，在此之上**每 tick 或每 xx 秒更新**，节奏由地块自己持有（§1.13、§1.14） |
| 渲染翻转（random_reverse） | 地块基类上的开关：为真时地图初始化随机决定是否**左右翻转渲染**（50%），只影响渲染（§1.14）；**由内容作者在数据里写**，`mirrored` 由 `PLOT` chunk 保存、读档时 `recount_mirrored()` 重新统计（§1.15、§1.46） |
| 地板（Floor） | 其他东西站上去的那一层：`SceneTile` 的子类，只多一个 `is_floor()` 标记；`floor::` 表声明（§1.16） |
| 矿物（SingleOre） | 一格一块、可以挖出来的东西：`SceneTile` 的子类，只多一个 `is_ore()` 标记；`ore::` 表声明，散点生成器撒的就是它（§1.19） |
| 散点生成器（ScatterRule） | 层创建器的一种（`layer::` 的 `scatter::`）：在指定瓦片层上按**平均密度**撒指定内容，**最小/最大数量**夹住结果，**地板限制**决定哪些格子可用（`mine/layer_rules.h`） |
| 本体内容 | 游戏自己带的内容，`games/mine/content/`，加载顺序的第一段，无需参数（§1.17） |
| 层描述（LayerSpec） | 层的数据表示：地图形状 + 要放的内容（kind、名字、瓦片层、锚点、占地）；故事模式来自设计者数据，无尽模式由种子生成 |
| 层规则（LayerRule） | 故事模式里一层的描述：`size::`（多大、几个瓦片层）与 `floor::`（地板创建器，规则 `full_flash`）；**`layer::` 的书写顺序就是矿场顺序**（`mine/layer_rules.h`） |
| 世界（MineWorld） | 一座矿场：种子、层形状、生成器，以及**当前被进入的那一层**（`mine/world.h`）；层数可以很多，内存里只有一层 |
| 层实例（MineLayer） | 一层矿场：地图格（`ContentGrid`）+ 地块（`mine::types`）+ 块索引 + 这一层自己的骰子；两条推进路径都在它身上 |
| 需求（Demand） | 层目标：通过某种提交方式提交指定原料或产物；完成即推进 |
| 提交渠道（Submit channel） | 接收提交的机制（规则由设计者定义，实现提供抽象） |
| 会话（Session） | 一次游戏运行：世界类型 + 角色 + 种子（+ 连接信息） |
| 上帝视角（God view） | 没有化身的操作方式：输入驱动相机与指针，作用在地图上（§1.11） |
| 多边形风格（Polygon style） | 贴图的**美术风格**：低多边形、平色块、硬边；贴图本身仍是图片资源（§1.10） |

---

## 12. 变更记录

| 版本 | 变更 |
|---|---|
| M2.44 | **科技树**（设计者新要求，§1.50）：`TileDefinition::research` + `research::` 解析（cost/parent/is_root/tree/min_layer）；
`ResearchState`（RST1 + ContentRemap）；`ResearchTree`（父子校验/环/depth/列行布局/可见性/前置/边）；石头仓库本体内容成 intro 根节点
（20 石，min_layer=1）；app 侧边栏 TECH 按钮 + Screen::Research（分类、程序布局、只画两端可见的连线、WASD 平移、鼠标/键盘、
研究扣料 + 解锁 + save_game）；game_save 加 RSCH chunk（旧档无 RSCH 按无研究）；三语言文案。增强：节点图标=地块自己的
preview（`make_tile` → `get_preview(0)`，节点只显示图标、无文字）、鼠标悬停 tooltip、树自下而上（根在底、depth 越高越上、
正交树枝 parent 顶边→child 底边）、多节点单测、研究层号 1 基、已研究金/未研究灰的节点边框与居中 RESEARCH 按钮。**单测**：
新 test_research 13/141、test_research_state 5/35，test_game_save 10/159；全量 debug 40/40、
release 40/40 绿。**实测**：TECH 按钮、INTRODUCTION/根节点、WASD 平移、研究扣 20 石、重开后仍已研究、STORAGE 解锁；临时多节点包
（root 底 + children 上 + leaf 顶层）验证 preview 图标、正交树枝、悬停 `REQUIRES`/`READY`（`multi_tree_levels.png`、`multi_tree_hover.png`）。 |
| M2.43 | **四个界面问题修复 + Wayland 原生 IME**（设计者报的，§1.49）：世界视图 Esc 先 `save_game()` 再回 Start Game 子菜单
（不再经会话屏）；`TextInput`/`SaveLibrary` 允许 tab，名称界面 Tab 插入制表符、Up/Down 在 Input/Create/Back 环走，输入框把
tab 画成空隙；**Ore 窗口层实现 Wayland `zwp_text_input_v3`**（`src/platform/wayland_text_input.{h,cpp}`、registry 绑定
manager、enter/leave/preedit/commit/done、enable+content-type+cursor-rect+commit），`InputState` 加
`preedit()/set_preedit()/clear_preedit()`，`Window` 加 `set_text_input_enabled()/set_text_input_cursor_rect()`；app 名称框聚焦
时 enable 并把 preedit 画在 caret 处；root CMake 加 C、PkgConfig wayland-client、wayland-scanner + wayland-protocols XML 生成
协议，`ORE_HAS_WAYLAND_TEXT_INPUT` 找不到时 no-op；**默认恢复 Auto（Wayland 优先），`--platform x11` 兜底**；三语言 hint 更新。
**单测**：`test_text_input` 7/81、`test_save_library` 8/92（无新单测）；全量 debug 38/38、release 38/38 绿。**验证**：
`--platform wayland` 日志 `wayland text input: zwp_text_input_manager_v3 bound` + `text input object created`；实际 fcitx5 输入（uinput
注入 `nihao`）提交“你好”；Esc 先存档再回 Start Game 子菜单，Tab/上下键实测；`--platform x11` 仍 `(x11)` 且无这些行。 |
| M2.42 | **开始菜单子菜单：新建游戏名称输入、读取自动存档、存档列表**（设计者新要求，§1.48）：`MenuModel` 加 page
（Main/StartMenu）与 OpenStartMenu/NewGame/LoadAutosave/OpenSaveList；主菜单 Start Game 进子菜单（New Game/Load Autosave/
Save List/Back），Host/Join 仍主菜单、沙盒无子菜单。app 加 Screen::SaveName/SaveList 与 SaveNameFocus（Input/Create/Back），
`TextInput` 输入框（CJK/四字节 emoji、Backspace/Delete/方向键/Home/End、Tab/Shift+Tab 焦点、caret、placeholder、48 字符上限）；
`SaveLibrary` 槽位 = `saves/<名>/auto.t2dsave`（48 字符/128 字节、非法字符/保留名/重名拒绝，CJK 合法）；Load Autosave 取全局最新
auto（`save.load_autosave.none`），Save List 槽位头 + 展开的最近自动存档子行（上/下/Right/Enter/Left/Enter/Esc）；
`save_file_path()` 优先级 --save > active > --load > 默认；三语言 ui.ecfg 新键。**单测**：新 test_text_input 6/71、
test_save_library 7/86、test_save_list 8/66，更新 test_mine_menu 12/274、test_text 9/439；全量 debug 38/38、release 38/38 绿。
**实测**：主菜单/子菜单、CJK 名称输入（caret/Left/Backspace/Tab）、新建即写 `saves/存档一/auto.t2dsave`、重启后 Load
Autosave 读回、Save List 展开最近自动存档并读回 |
| M2.40 | **自动存档：每 5 分钟 + 退出即存**（设计者新要求，§1.47）：`MineOptions::autosave_seconds`（默认 300，0 关）+
`--autosave-seconds <n>`；`MineApp::maybe_autosave(dt)` 只在世界视图、有层时累计，到时清零再 `save_game()`，F7/成功存档/
读档/进世界都重新计时；`on_shutdown()` 在释放 GPU 资源前存一次（窗口叉、quit 都走这里，开始界面无层不存）；新增
`save_allowed()`：窗口恒真、headless 仅显式 `--save`/`--load` 才写，自动与退出共用；自动/退出各一条 `T2D_INFO("autosave: ...")`，
不新增语言键。**验证**：`--help` 列出 `--autosave-seconds`；全量 debug 35/35、release 35/35 绿。**实测**：2 秒周期自动
  写出 `auto.t2dsave`、退出（quit，同窗口叉的 on_shutdown）在不按 F7 时写出 `exit.t2dsave` 并可 `--load` 恢复 drill+drop；
  headless 无显式路径不写档 |
| M2.39 | **存档模块与 Mine 的存/读入口**（设计者新要求，§1.46）：新 header-only 容器 `t2d/save/archive.h`（`.t2dsave`：
magic、格式版本、游戏名与版本、chunk 表 + CRC-32；CMake `INTERFACE` target `t2d::save`）；Mine 侧 `mine/game_save.h` 六个 chunk
`META`/`CONT`/`UNLK`/`PLOT`/`ENTT`/`BUIL`：读档按名字把内容 id 重映射、按存档顺序 `place` 重放、`BUIL` 与“建造中”严格一致、
只写 `alive()` 的掉落物、`recount_mirrored()` 重算镜像计数，任何不一致整档拒绝；世界视图 F7 保存 / F8 读取（默认
`save.t2dsave`，`--save` 改路径），`--load` 启动即读档、失败不动当前世界；文案进 `ui.ecfg` 三语言。**单测**：新 `test_save`
11/158、新 `test_game_save` 9/152；全量 debug 35/35、release 35/35 绿。**实测**：F7 存 148 plots/4 drops -> `--load` 恢复同层
  同相机、两座建筑与 4 个 drop，F8 重读成功；中途建造的扫描线进度恢复；坏 CRC 被拒绝并在开始界面显示原因；`--save noext`
  补成 `.t2dsave`（截图 `save_before.png`、`load_after.png`、`load_mid.png`、`load_corrupt2.png`） |
| M2.38 | **石头仓库成为建筑**（设计者新要求，§1.45）：本体 `content/warehouses.ecfg` 的 `warehouse:: stone` 加
  `building:: materials:["stone",20] time:10 category:"storage" default_unlock:false`，`image`/`capacity:100` 不变——它是
  **默认锁定的存储建筑**：新存档的建造栏只有 Extraction（石头钻头），Storage 整类不出现，等以后解锁；故事层 `place_block`
  直接放下的仓库不受影响。没有代码改动（§1.44 的机制用数据串起来）。**单测**：`test_content_pack` 19/311、
  `test_layer_rules` 25/831；全量 debug 33/33、release 33/33 绿。**实测**：本体菜单只有 EXTRACTION、无 STORAGE；F6 里
  `warehouse stone` 仍在；故事层那块仓库照常 10/100（锁定不是放置条件） |
| M2.37 | **建筑解锁：unlocked 是共享存档属性，只有解锁的建筑进建造栏**（设计者新要求，§1.44）：`Building` 加定义字段
  `default_unlock`（bool，默认 true，不写就是解锁；只读 `building::` 里面）；新类 `mine::BuildingUnlocks` 按 kind+id 存每份
  存档的建筑状态：`reset`（新存档按 default_unlock）/ `refresh`（id 不变的重载保留）/ `unlocked` / `set_unlocked`（留给科技
  系统）/ `serialize`（'UNL1' + version + varint 条数 + kind/id/unlocked，写全部条目）/ `apply_saved(blob, ContentRemap)`
  （按名字翻 id、只改当前存在的建筑、坏 blob 一行不改）。`BuildSidebar::rebuild` 只收 unlocked 的条目与类别；app 的
  `open_world` reset、`reload_content` 走"旧 ContentTable + blob → ContentRemap → apply_saved"（F5 会重排 id，不能按 kind+id
  refresh）、`enter_mine_layer` 传状态。**单测**：新 `test_building_unlocks` 8/100、`test_mine_types` 22/281、
  `test_build_sidebar` 4/63、`test_content_pack` 19/295；全量 debug 33/33、release 33/33 绿。**没做**：不落盘（完整存档系统
  未实现）、没有解锁触发器/UI、本体 content 不改。**实测**：验证包的 F6 内容列表里有 locked_by_default_copy / locked_vault /
  locked_bench，建造栏只出现 stone/demo 与 vault_demo，PROCESSING 整列不出现（`unlock2_content_verify.png`、
  `unlock_extraction.png`） |
| M2.36 | **掉落物堆：同物品靠近自动合成一堆，一次只拖一个出来**（设计者新要求，§1.43）：`Drop` 加 `count`（默认 1，
  `set_count` 钳到 >=1，`add` 忽略 0），`count > 1` 就是堆，**不新增子类**。`MineLayer` 加 `kDropMergeRadius = 0.75f`、
  `drop(kind, id, pos, count)` 与 `merge_drop(Drop&)`：同 kind+id、距离 <= 半径、最近优先、等距取 serial 小者，
  存活者位置不变、被合并者 destroy。钻头 `throw_one` 改走 `layer->drop(...)`；`PointerDrag::end` 在 `Left` / `Refused`
  时把放下的东西并入附近堆（`Stored` 不并）；`begin` 从 `count > 1` 的堆里拿时堆 `count - 1`、指针拿一个**裸 adopt** 的
  `count = 1` 新 Drop（不走 `layer->drop`，否则立刻并回去）。**单测**：`test_drops` 7/151、`test_warehouses` 9/157、
  `test_drills` 10/132（两个既有钻头用例改为按物品数/存活堆断言）；全量 debug 32/32、release 32/32 绿。**没做**：
  堆没有数量角标（图与单个掉落物相同）、堆与堆不自动合并。**实测**（本机 Vulkan）：约 9 次抛出后地面只有 4 个掉落物
  （按物品图连通块数），同一堆连拖三次仓库依次 1/100、2/100、3/100 且堆一直在，第四次换堆到 4/100——一次只存 1 个 |
| M2.35 | **修：建造侧边栏返回按钮随选中状态忽隐忽现**（设计者报的，§1.42）。根因：`draw_build_sidebar()` 在"没选中建筑"的
  分支里提前 `return`，把末尾的 `draw_sidebar_button(layout)`（以及同段的翻页标签）跳过了——默认看不到按钮，选中建筑才出现，
  放下建筑后选中清空又消失。修法：**页码与按钮移到详情分支之前无条件绘制**，详情仍按有无选中分别处理。实测：展开未选 /
  选中 `demo` / 放下钻头后 / 建造中，四种展开态按钮完全一样；收起态右边缘 `<` 不变。只动绘制顺序，模型与单测不变 |
| M2.34 | **修：建造菜单里选中的建筑没有高亮**（设计者报的，§1.41）。根因是**两趟绘制的顺序**：选中方框画在界面那一趟
  （`draw_build_sidebar`），建筑贴图画在图片那一趟（`draw_panel_images`），贴图铺满整格把先画的框盖住了——本体内容都有
  贴图，所以真机上选中时看不到框，没有贴图的内容反而看得见。修法：方框挪到图片那一趟、在该条目贴图之后画
  （`sidebar_.selected() == &entry`，页内槽位仍按 `page() * kPageSize + slot`）。实测：选中 `demo` 时它格子上有强调色框、
  栏底 `demo COST STONE x10 5s`，改选 `stone` 框跟着换。只动绘制，模型与单测不变 |
| M2.33 | **建造中的建筑不更新、不接受交互（附：钻头预览带顶部的端到端断言）**（设计者新要求，§1.40）：
  `SceneTile::under_construction()` 是**地块实例状态**（不是享元定义里的属性）：`BuildAnimation::start` 置 true，
  `advance` 走到 `progress() >= 1` 或 `clear()` 置回 false。建造中：`EntityTile::advance` 不取回合且**不攒时间**、
  `SceneTile::refresh` 跳过但保留 dirty、`Warehouse::on_click` 不打开（已开则关）、`PointerDrag` 跳过建造中的仓库
  （drop 留在原地）、app 的 `selected_plot`/`select_at` 不选中也不当付款仓库。**建造中的贴图改用完整预览**：世界层跳过建造中的
  地块，扫描线那趟用 `get_preview(0 秒)` 逐张截断画（钻头=底座+顶部的下半截，线上露出地层；顶部建成前不转）。实测截图：建造中
  只显示下半截、点击建造中的仓库无面板、建成后顶部转起来并丢出石头。**端到端**：
  `test_content_pack` 从本体内容断言到侧边栏条目 `preview = [底座, "top"]`。**单测**：`test_mine_types` 22/272、
  `test_world` 19/194、`test_drills` 9/123、`test_warehouses` 8/138、`test_content_pack` 18/281，`mine_app` 零警告 |
| M2.32 | **地块的完整渲染预览 `Tile::get_preview()`，与从它取图的建筑侧边栏**（设计者新要求，§1.39）：`TilePreview` 是按绘制
  顺序的图片清单（`part` / `mirrored` / `radians` / `pivot`），基类默认空、`SceneTile` 答自己的 `image`、`Drill` 先底座再追加
  绕 `spin_origin` 转 `spin_angle(秒)` 的 `"top"`（**无底座不出顶部**）。侧边栏 `BuildEntry::preview` 在 `rebuild()` 里由
  `make_tile() + get_preview()` 填成 0 秒静帧，`app.cpp` 逐张 `draw_quad_rotated` 画——**钻头图标第一次底座+顶部一起显示**。
  顺带修了第 2 页图标/名字错位（拿布局槽位下标当条目下标用，改成 `page() * kPageSize + slot`）。**单测**：`test_mine_types`
  21/256、`test_drills` 8/113、`test_build_sidebar` 3/52，`mine_app` 零警告。**没做**：`draw_world_layer` 的地图绘制仍按纹理
  分组批处理，未改走预览 |
| M2.31 | **掉落物按物品生成**（设计者更正 §1.25 的模型）：**没有 `drop::` 表了**——矿物的 `drop:` 写的是**物品**名，
  钻头丢出去的那件东西**就是那个物品**（同名、同图、同一个 id，`Drop` 的 kind 传 `ContentKind::Item`），`content/drops.ecfg`
  删除。这从根上解决了"仓库里明明有石头却说 0/10"：拖进仓库的是**物品**，价格数得到；上一轮"同名物品与掉落物都算"的
  补丁因此撤掉，价格只数物品。顺带：双击**空地**不再清掉选中（放下的方式是双击它自己），免得建造途中一次误双击丢掉仓库。
  **端到端实测**：选中 10 石头的仓库 → `built stone at 1,2` → 挖出的石头拖进仓库（`STORED item #1 STONE` ×18）→
  **`built stone at 2,5`**（第二台用拖进来的石头付账）。**单测**：`test_drills` 夹具改注册物品并断言丢出物的 kind 是 Item、
  `test_content_pack` 6 张图 / 4 个地块定义且钉住"drop 名字在物品表里找得到"、`test_world` 删掉过时用例。
  **没做**：`ContentKind::Drop` 与它的定义器成了死代码，留待下一轮删。套件 **32 个测试**全绿 |
| M2.30 | **修：仓库里明明有石头却说 stone 0/10**（设计者报的 bug）。根因：**掉落物与物品是两种内容**——钻头丢出的
  石头是 `drop:: stone::`（§1.25），`item:: stone::` 才是"机器产出、配方进出"的那一样（§1.23）；把地上的石头拖进仓库
  存的是 **drop**，而 `can_afford()` 只数 `ContentKind::Item`，于是"箱子里有石头"与"一块都没有"同时成立（上一轮加的
  `it holds 10 of 100` / `STORED drop #1 STONE` 日志正好照出这件事）。修法：`can_afford()` 把同名的 `item::` 与 `drop::`
  都算上，`pay_for()` 两样都扣（先物品后掉落物）。**单测**：`test_world` 19 → 20 用例 / 189 → 197 断言（箱里 10 个 drop
  付得起并扣光、5 物品 + 5 掉落物也付得起且物品先扣）。实测拖了 9～12 块地上石头进仓库（`STORED drop #1 STONE`）。
  **没跑完**：把"用拖进来的石头再建一台"整条链路脚本化（自动拖拽难命中三分之一格大的掉落物）。套件 **32 个测试**全绿 |
| M2.29 | **修：建完第一个之后建不了第二个、仓库选不掉**（设计者报的 bug）。根因：世界视图里"侧边栏选了建筑 → 点地图放置"
  排在**双击判定之前**且自己 `return`，于是只要建造栏里选着建筑，**每一次点击都被放置吃掉**（包括双击的第二下）——想双击仓库
  取消选中永远清不掉；而放置失败只在日志里说，屏幕上没反应。修法：① `double_click_.press(cell)` 提到放置之前算**一次**、两处
  共用，放置只吃**单击**，双击那一下交给选中（双击已选中地块＝取消）；② 放置被拒写**状态行**（屏幕右下红字），新增三语言
  文案 `world.build.refused` / `world.build.no_stock` / `world.build.short`；③ 状态行日志前缀按当前画面写 `world:` 而不是一律
  `sandbox:`。实测复现设计者步骤：建第一个（`built stone at 1,2`）→ 再选再点（`cannot be paid for: stone: 0 of 10`，屏幕红字）
  → **还选着建筑时双击仓库** → `selection cleared`。套件 **32 个测试**全绿 |
| M2.28 | **掉落物画成三分之一格 + 钻头丢出方向随机**（设计者要求）：实体那一趟从"一格宽"改成**三分之一格**、仍以位置
  为中心（掉落物是躺在地上的小东西，不是一格地块，按格画会盖住脚下的格子）；`Drill::throw_one()` 从 `kThrowSides[thrown_ % 4]`
  （顺时针一格一格转）改成**随机挑一个方向**，随机流是钻头自己的、构造时由"id + 所在格"播种——所以同一张图每次建出来丢法
  一样（可复现），而钻头的 tick 不会去动地图自己的那条流。**单测**：`test_drills` 6 → 7 用例 / 72 → 91 断言（落在四邻居之一、
  连丢九块后四个方向都出现过、两次从同样数据建出的层丢法逐块相同）。套件 **32 个测试**全绿 |
| M2.28 | **掉落物画成三分之一格 + 钻头丢出方向 360 度随机**（设计者要求，随后更正为 360 度）：实体那一趟从"一格宽"改成
  **三分之一格**、仍以位置为中心（掉落物是躺在地上的小东西，按格画会盖住脚下的格子）；`Drill::throw_one()` 从
  `kThrowSides[thrown_ % 4]`（顺时针）改成 **`angle = 2π × rng.next_float()`**、落点 = 格心 + `(cos, sin)`、**距离仍一格**
  ——落在半径一格的圆上任意角度，边缘按格夹住。随机流是钻头自己的、构造时由"id + 所在格"播种（同一张图丢法可复现，且
  钻头的 tick 不动地图的流）。**单测**：`test_drills` 6 → 7 用例 / 72 → 98 断言（落点在圆上、十六块至少十二个不同角度、
  两次建出的层丢法逐块相同）。套件 **32 个测试**全绿 |
| M2.27 | **修：建造时整张地板被画成别的贴图**（设计者报的 bug）。原因：`SpriteBatch` 的 descriptor set 轮流用、池子只有
  **8 个**，而世界视图一帧的批次数 = 屏幕上每种不同贴图一个 + **每个正在建造的地块一个** + 界面若干——没有建造动画时正好
  压着 8，**一有东西在建就超**，轮回到第一个 set 时把它重写，而它正被地板那一批用着，于是整张地板换上别的贴图（所以只在
  建造时出错）。修法：池子 8 → **64**（注释写清为什么必须多于一帧的批次数），并且**不再静默**——每帧记批次数（用
  `RenderFrame::number` 认帧界），超了就 `T2D_WARN` 一次并计数（新增 `batches_this_frame()` / `batches_over()`）。
  **回归测试**：`test_render_offscreen` 新增一条——一帧录 16 个批次、红蓝贴图交替、每批一条横带，池子轮回时两种颜色必少
  一种；实测把池子临时改回 8 该用例当场失败（`batches_over() == 8`），改回 64 就过。`test_render_offscreen` 10 → 11 用例 /
  71 → 76 断言；套件 **32 个测试**全绿。本体表不变 **927 / 2923 / 11273 / 1.44 MiB**，debug 6571 → **6576 / 22340 / 30440 /
  4.20 MiB** |
| M2.26 | **石头的硬度与掉落、钻头的建造时间**（本体内容）：`ore:: stone::` 加 `hardness:1` + `drop:"stone"`；新增
  `content/drops.ecfg`（`drop:: stone::`，图沿用 `art/item_stone.png`——同一块石头在地上与在手里长得一样）；
  `drill:: stone::` 的 `building::` 加 `time:5`（放下后走扫描线）。实测日志：
  `the drill 'stone' at 1,2 mines ore 'stone' (hardness 1.00 / power 1.00 = 1.00s per drop of 'stone')`——钻头不再空转，
  每 1 秒丢一块石头。`test_content_pack` 18 用例 / 278 → **285 断言**（本体包 7 张图，顺序 drills→drops→floors→items→
  ores→warehouses；钉住 hardness / drop / 该名字在注册表里真有掉落物 / building.seconds == 5）。内容不进代码表，本体表
  仍是 **927 节 / 2923 符号 / 11273 重定位 / 1.44 MiB**；套件 **32 个测试**全绿 |
| M2.25 | **设计者的石头钻头**（本体内容）：新增 `games/mine/content/drills.ecfg`——`drill:: stone::` 用设计者已放进包里的
  两张图（`art/drill_stone_drill_base.png` 底座、`art/drill_stone_drill_top.png` 顶部），`dig_power:1`，
  `building:: materials:["stone",10] category:"extraction"`。**没写** `spin`/`spin_origin`（设计者没说，不替他定：顶部
  现在不转）与 `building:: time`（不写就是 0 秒、瞬间建成）。实测：双击选中仓库（10 石头）→ 建造栏 `EXTRACTION` →
  选 `STONE` → 点地图，日志 `world: built stone at 1,2`，仓库随即 `0 / 100 EMPTY`；放到无矿格子上被拒并说明理由。
  `test_content_pack` 18 用例 / 210 → **278 断言**（本体包 6 张图 / 4 个地块定义，钻头两张图 base 在前 top 在后，
  并钉住 dig_power / 两张图 / 分类 / 材料）。内容不进代码表，所以本体表仍是 **927 节 / 2923 符号 / 11273 重定位 /
  1.44 MiB**；套件 **32 个测试**全绿 |
| M2.24 | **钻头顶部的旋转中心**（设计者新要求，§1.38）：钻头条目可写 `spin_origin:: x:0.25 y:0.5`——贴图自己坐标系
  里的一点（不写就是正中，只写一半另一半取 0.5；越界/非表/非数字/多余字段读文件时报错），是定义属性，
  `Drill::spin_origin()` 从共享定义读。引擎侧：`core/math2d.h` 新增纯函数 `rotated_corners(矩形, 中心, 弧度)`，
  `SpriteBatch::draw_quad_rotated` 多一个带中心点的重载（原重载 = 以正中为心），`engine.api` 加条目，表面检查 0 越界。
  实测：`x:0.25` 的钻头一秒后横杆甩出格子外（以正中为心时不会出格）。**单测**：`test_sprite_projection` 2 → 3 用例 /
  29 → 39 断言（含"绕左下角转时那个角一动不动"）、`test_mine_types` 19 → 20 用例 / 233 → 244 断言。本体表 924 →
  **927 节 / 2905 → 2923 符号 / 11250 → 11273 重定位 / 1.44 MiB**，debug 6568 → 6571 / 22316 → 22324 / 30241 → 30368 /
  4.19 MiB，align `{1:150, 2:76, 4:7, 8:96, 16:518, 32:50, 64:30}`。套件 **32 个测试**全绿 |
| M2.23 | **钻头的两张贴图与旋转**（设计者新要求，§1.38）：钻头条目可写 `image`（底座）+ `top_image`（顶部）+
  `spin`（每圈秒数），两者都是定义属性；`Drill::spin_seconds()` 读共享定义、`Drill::spin_angle(秒)` 是纯函数
  （`2π × frac(秒/圈)`）。绘制时底座照旧，顶部用同一个四边形**绕中心转**那个角度（引擎新增
  `SpriteBatch::draw_quad_rotated`，`draw_quad` 成为它的零角度情形；`engine.api` 加条目，表面检查 0 越界）。实测
  两帧间隔 1 秒（`spin:4`）：顶部横杆从指向右转到指向右下，底座不变。**单测**：`test_drills` 4 → 6 用例 / 44 → 72 断言、
  `test_mine_types` 17 → 19 用例 / 224 → 233 断言。顺带记下：`place_block` 按表内顺序放，矿要写在钻头前面；游戏自己的
  `stone` 还没写 `hardness`/`drop`，所以钻头空转。本体表 904 → **924 节 / 2838 → 2905 符号 / 11007 → 11250 重定位 /
  1.43 MiB**；套件 **32 个测试**全绿 |
| M2.22 | **建造的钱、选中的语义、扫描线动画**（设计者新要求，§1.37）：① 放置前先 `can_afford`（按 `building::
  materials` 逐项问），不够或没选中仓库就**什么都不建**并记一行缺哪一样、差多少；够才 `pay_for` + `place`
  （`mine/build_cost.h`）。② 点别处**不再**取消选中，**再双击同一个地块**才取消（地块消失仍会清）。③ 放下后按条目的
  `time` 走一条**从下往上**的扫描线，线以下是**按线截断的贴图**（目标矩形与 UV 同比例切），线本身是强调色亮带；模型在
  `mine/build_animation.h`。**单测**：`test_world` 15 → 19 用例 / 153 → 189 断言（扫描线的推进与夹取、付不起时不动
  库存、按定义付款）。实测：装着 10 块石头的仓库建完造价 10 的建筑后变成 `0 / 100 EMPTY`，再建得 `stone: 0 of 10`。
  套件 **32 个测试**全绿 |
| M2.21 | **建造侧边栏**（设计者新要求，§1.36）：世界视图里按 `B` 开合一条屏幕**右侧、竖直居中**的栏——左列**建筑类别**
  （只有真有建筑的类别才出现），右列该类别下的**建筑**（注册顺序，选中的加**强调色方框**），栏底一行写选中的**名字**
  与**建造材料**（`材料 stone x10 chunk x2` + 建造秒数）。只列有 `building::` 的内容；栏里的点击是栏的，不会再落到
  地图上。模型在 `mine/build_sidebar.h/.cpp`（类别分组、选中、开合、布局、命中判断），世界视图只画与转交点击；文案
  三语言齐（en / zh-Hans / zh-Hant）。② **选中后能放置**：点地图格子，落在那一格第一个空的瓦片层上，先问 can_place，
  不许就记一行理由。新增 `test_build_sidebar` **3 用例 / 25 断言**；套件 **32 个测试**全绿 |
| M2.20 | **`building` 子对象 + 放置前的 `can_place` + 定义属性/存档属性（享元）**（设计者新要求，§1.34、§1.35）：
  ① 内容条目可以写 `building:: materials:["stone",10] time:5 category:"extraction"`，分类是引擎的词（storage /
  processing / extraction，别的名字报错），地块用 `SceneTile::building()` 回答。② `MineLayer::can_place(placed,
  &why)` 是放置前的询问：在不在图上、瓦片层有没有、格子空不空、内容自己的条件——今天唯一一条是设计者给的例子
  **钻头必须站在矿上**，层构建时对钻头强制。③ **一份内容条目 = 一份定义**（`TileDefinition`，含 `building`），
  活过所有层；地块实例只存自己的状态，固定属性通过新的 `SceneTile::definition()` 从那一份读——享元。层设置写不进
  定义属性（`container::` 只认 `items`，`capacity:` 报错）。④ 设计者的四条答复："一次完善"——容量也改成定义属性
  （`Warehouse::capacity()` 读定义，没有 setter 了）；"等后续加入"——更多 `can_place` 规则等设计者给；"等后续开发"
  ——建造本身等后续；"完善"——单测补上（`test_mine_types` 17/224、`test_world` 16/168）。套件 **31 个测试**全绿 |
| M2.19 | **层定义器的 `place_block`**（设计者新要求，§1.33）：一层可以在它说的位置放一块指定的东西，并且一开始就装着
  指定的物品——`place_block:: <名>:: kind:"warehouse" content:"stone" layer:1 x:4 y:8 subobject:: container::
  items:["stone",100]`。`kind`/`content`/`layer` 与 `scatter` 同一套字段，`x` 与 `y` 两个都要写（一格有两个坐标）；
  `subobject::` 是引擎的词，今天只有 `container::`（别的名字直接报错），`items` 是"名字, 数量"成对的正整数数组
  （奇数个、数量 ≤ 0 都在读文件时报错）。它是第三个创建器：**地板 → 放置 → 散点**，占住的那一格散点不会再落上去。
  物品名字在世界建层时才对注册表解析：查不到、容器装不下、格子在地图外、瓦片层不存在，都在构建报告里成句说明
  （`LayerBuildReport::refuse`），而不是让地图悄悄少一块。实测：一个 20×12 的层 240 块地板 + 1 块放上去的仓库
  （`241 plot(s)`，0 错误），双击它显示 `STONE WAREHOUSE   100 / 100` + `STONE   x100`。`test_layer_rules` 23 →
  **25 用例 / 807 → 828 断言**、`test_world` 13 → **15 用例 / 146 → 153 断言**；套件 **31 个测试**全绿。设计者随后
  给了第一层的内容：地图正中（`x:50 y:50`）一座装着 10 块石头的石头仓库，落在 `content/layers.ecfg` 里；设计者
  随后纠正"仓库作为一个建筑应该在地板层之上"，于是这一层改成三层瓦片层（0 地板、1 矿、2 建筑），仓库在 2 上 |
| M2.18 | **`.ecfg` 的 `__include: #<路径>`**（设计者新要求，§1.32）：一行 `__include` 被那个文件的内容**替换**
  掉，然后才解析——展开在解析之前，所以 include 出来的内容与写在那儿完全一样。路径相对**写它的那个文件**
  （与美术资源同一条规则），被包含的文件顶格写、落进来时缩进到 `__include` 那一行的缩进，于是同一份片段
  能放进顶层或任何表里；`<< ... >>` 文本块的内容原样搬。读不到 / 成环 / 嵌套超过 16 层 / `#` 后没路径都是
  错误，报**文件 + 行号**；被包含文件里的语法错误也指回它自己。`EcfgDocument::load` 与新的重载
  `parse(text, base_directory, error)` 会展开，纯文本 `parse(text)` 拒绝 include 并说清原因。公开面 83 →
  **84**（A 层 38 → 39）。片段的名字以 `_` 开头（包扫描跳过它，见 `docs/MODS.md` §0），否则同一份内容会被
  注册两次。片段也可以写 `__not_main` 声明自己：`"skip"` 跳过（不报错）、`"true"` 拒绝（报错）、`"false"`
  普通；别的值是错误。
  `test_ecfg` 12 → **29 用例 / 128 → 180 断言**、`test_content_pack` **18 用例 /
  261 断言**；套件 **31 个测试**全绿 |
| M2.17 | **双击选中带容器的地块，内容显示在界面最上方居中**（设计者新要求，§1.31）：① `SceneTile` 多了
  `container()`（默认 nullptr，仓库覆盖它）——"带容器的地块"是可问的属性，不是"仓库"这个名字，将来的
  机器输入侧与需求提交箱只要有容器就自动能被选中。② `mine/double_click.h`：同格、两次按下、0.4 秒之内
  算双击（窗口是常量，由帧时间推进；按到别的格子重新计数），单测 **8 用例 / 28 断言**。③ 一次手势只显示
  一处（`types/click.h` 的规则）：双击的第一次按下仍是单击（右下角面板），第二次按下**选中**并关掉右下角的
  面板，之后任何一次单击都把显示让回给右下角；选中记住的是**格子**，换层 / 重载 / 地块没了就自动清掉。
  ④ `container_panel()` 一次算出标题、每行的本地化名字与面板大小，`place_panel_at()` 与
  `place_panel_top_centre()` 只决定它放在哪里——字在 overlay 趟、贴图在自己的图片趟，两趟同源。
  ⑤ 设计者的三条补充：**沙盒的试玩**也要（编辑状态不要；试玩按那一格的内容用 `make_tile` 现建地块，面板
  因此说"现在是空的"——沙盒没有存储；为此仓库成了**可放置内容**）、面板只说**装了什么**、**地图上的方框
  高亮**（占地大小的 3 像素强调色方框 + 27% 的强调色填充，世界视图与试玩都画）。⑥ 顺带把试玩的指针框、
  选中框与面板移到**内容贴图之后**画（`draw_playtest_over_art`）：试玩的格子满格不内缩，之前它们会被贴图盖住。
  实测（真机无头 1280×720，48 像素/格）：拖一件进仓库再双击，界面上方出现 `STONE WAREHOUSE   1 / 100` +
  一行 `[chunk 的贴图] chunk   x1`，面板上沿 y=16、x 525..754、**中心 639.5**（屏幕中心 640），简体宽 142、
  中心同样 639.5；试玩里同一套面板写着 `STONE WAREHOUSE   0 / 100` + `EMPTY`，方框落在那一格上。
  `test_warehouses` 7 → **8 用例 / 114 → 119 断言**（仓库与地板对 `container()` 的两种回答）、
  `test_sandbox` 718 → **719 断言**（仓库可放置）；套件 **31 个测试**全绿；本体表 822 → **857 节 /
  2602 → 2673 符号 / 9928 → 10132 重定位 / 1.29 MiB**（指纹不变，头文件 90 → 91）|
| M2.16 | **本地化名称（界面各处）+ 相机缩放 40–100 像素/格**（设计者新要求，§1.29、§1.30）：① 界面上显示内容
  名字的地方全部改走 `content_label()`——世界视图 HUD 的格子那一行、内容列表、沙盒调色板、入库消息、
  沙盒状态栏的格子读数与格子标签（仓库面板 M2.15 已经是），游戏里的入口只有 `MineApp::content_name(种类, id)`
  一个；没写名字的内容照旧显示 id，**种类自己的词**（`ore`、`warehouse`…）是引擎词汇、不跟语言走。② `mine/view_limits.h` 的
  `kMinViewZoom = 40` / `kMaxViewZoom = 100` 在 `MineApp` 构造时交给世界相机，于是启动取景、进层取景、
  `+`/`-`、滚轮全部落在这一对数字里。实测（真机无头 1280×720）：连按 12 次 `-` 停在
  **`40.00 PX/CELL   32x18`**（木箱上的灰叉 31 → 19 像素），连按 12 次 `+` 停在 **`100.00 PX/CELL   14x8`**
  （48 像素），`--view 10,6,5` 开机就是 40；100×100 的故事层"整图入框"要约 12 像素/格，取景只能到 40——
  **装不下时限制赢**。沙盒相机是调试工具，仍是 0.05–512 像素/格（同一屏写着 `VIEW 20.00 PX/CELL`）。
  `test_world` 12 → **13 用例 / 130 → 146 断言**、`test_text` 363 → **367 断言**（三语言两条新名字）；
  套件 30 个测试全绿；本体表 818 → **822 节 / 2585 → 2602 符号 / 9891 → 9928 重定位 / 1.27 MiB**
  （指纹不变，头文件 89 → 90）。另外按设计者的两条答复收尾：种类词不跟语言走、40/100 就是代码里的常量
  （都不做成数据）；`ore::InputState::mouse_pressed` 进公开面 `engine.api`（引擎那 83 个符号从此全部在清单里，
  启动器报告 0 个越界，B 层自此 45 个）。这一轮同时把（五）–（十二）八轮的记录补进本表（下面八行）|
| M2.15 | **石头仓库，与"[贴图][名称][数量]"**（设计者新要求，§1.28）：① 本体内容多了 `content/warehouses.ecfg`
  的 `warehouse:: stone::`——贴图是设计者自己放进本体包的那张 `art/capacity_stone_warehouse.png`（128×128
  的木箱），**容量 100**；`.kra` 源文件留在内容目录里，引擎只读 `.ecfg` 与它点名的图，既不影响加载也不影响打包。
  ② 面板每一行变成 **[贴图][本地化名称][数量]**：名称走新的 `mine/content_name.h` 的 `content_label()`——
  `content.name.<种类>.<名字>`，其次 `content.name.<名字>`，都没有就用注册表里的 id（内容没了就是 `#<id>`），
  面板标题也是仓库自己的名字（没写才退回种类词）。③ 字在 overlay、图在自己的图片趟，两趟问同一个
  `warehouse_panel_layout()`。实测（真机无头 1280×720，夹具层 20×12）：拖一件进去，英文
  `STONE WAREHOUSE   1 / 100` + `[chunk 的贴图] chunk   x1`、简体 `石头仓库   1 / 100`，HUD 同时写着
  `STORED drop #1 chunk`。`test_warehouses` 6 → **7 用例 / 106 → 114 断言**、`test_content_pack` 239 →
  **245 断言**、`test_text` 357 → **363 断言**；套件 30 个测试全绿 |
| M2.14 | **仓库——容器、拖入、点击**（设计者新要求，§1.27）：① `mine::types::Warehouse`（`types/warehouse.h`）
  是**场景地块**——不跑、不自动更新（单测钉住 `ticking_count() == 0`，跑一百秒仍是 0），有人对它做什么才发生
  什么。② 三个子对象各管一件事、都能单独用：`container`（容量、里面有什么、按**到达顺序**列出、`add`/`take`）、
  `draginto`（接收掉落物，装不下就拒绝、拒绝时什么都不变）、`click`（接收点击信息）。③ 定义器给 `capacity`：
  必须是**大于零的整数**，否则在文件处被拒绝；不写就是装不下任何东西的仓库。④ 面板画在**地块右下角**。
  新增 `test_warehouses` **6 用例 / 106 断言**、`test_text` 347 → **357 断言**；套件 **30 个测试**全绿 |
| M2.13 | **钻头——实体地块，按"硬度 ÷ 能力"出料**（设计者新要求，§1.26）：① `mine::types::Drill`
  （`types/drill.h`）继承 `EntityTile`（会跑的功能地块），它站在矿**上面**那一层（一个格子每层只放一个地块）；
  一个出料周期 = 矿的 `hardness` ÷ 钻头的 `dig_power`，到点往外丢一个那条矿对应的 `drop::`。② 追加
  `ContentKind::Drill`（追加在类别表末尾，旧存档表照旧读得出），地块定义器加了三个按类别读的字段——不写、
  写 0、写负数、写了没注册的名字都被**拒绝**。③ 建层时 `configure_drill` 把"名字 → id"与设计者的数字一次
  定下来。④ 顺带把 `drop::` 的定义器接进真正的加载路径。新增 `test_drills` **4 用例 / 58 断言**；套件
  **29 个测试**全绿 |
| M2.12 | **掉落物与指针拖动**（设计者新要求，§1.25）：① `mine::types::Drop`（`types/drop.h`）是实体的一种：
  位置自由、进四叉树、能被查到，`auto_update()` **天生为假**（"它是什么"，不是条目里的字段）、`draggable()`
  为真（普通实体为假）。② `drop::` 定义器只读 `image`；为此追加 `ContentKind::Drop`。③ `mine/pointer_drag.h`：
  按下左键取**最近**的一个可拖物（`kGrabRadius` 0.75 格）、保留抓取偏移、夹在地图内、松手不动、并列取小 serial、
  被销毁时松手。实测：脚本隔着调试输入服务器把 32 像素/格一屏里的掉落物从 `(635.1, 352.1)` 拖到
  `(923.2, 448.8)` = **9.00 / 3.02 格**（指针走多少，它走多少）；新增 `test_drops` **4 用例 / 72 断言**、
  `test_text` 345 → **347 断言**；套件 **28 个测试**全绿 |
| M2.11 | **实体与它的四叉树**（设计者新要求，§1.24）：① `mine::types::Entity`（`types/entity.h`）——**一个点**，
  **不**与瓦片地图对齐（3.5、2.25 就是一个位置）、会动、能交互，不继承 `Tile`；身份仍是"类别 + 注册表发出去
  的 id + 名字"。② `UpdateCadence`：默认每 tick 更新，可以声明更新间隔或**不自动更新**。③ 为保证性能，一个层
  运行时**所有实体编入一张四叉树**（`mine/quadtree.h`）：`entities_within(点, 半径)` / `for_each_entity_within`
  按出生顺序回答"这附近有什么"；`spawn` / `adopt` / `destroy` 是它们的一生。新增 `test_entities`
  **8 用例 / 129 断言**；套件 **27 个测试**全绿 |
| M2.10 | **第一件物品——石头**（设计者新要求，§1.23）：本体内容第一次有物品——`content/items.ecfg` 声明
  `item:: stone::`，贴图 `content/art/item_stone.png`（64×64，**逐字节**拷进本体包）。本体包按路径排序加载
  （floors → items → layers → ores），所以它注册成 `item #1 stone`。**同名不是冲突**：注册表**按种类发号**，
  地图上那一格（`ore #1 stone`）与能被搬走的那个（`item #1 stone`）是两条互不干扰的内容——这就是
  `ContentDefinitions` 把查找拆成 `find_tile()` / `find_item()` 的原因。实测 `4 registered, 2 plot
  definition(s), 1 item definition(s), 1 story layer(s)`；物品**进不了地图**（一格放得下地块、放不下物品）
  但**画得出来**（贴图与地块走同一条路）。`test_content_pack` 231 → **239 断言**、`test_layer_rules`
  797 → **807 断言** |
| M2.9 | **物品类与 `item::` 定义器**（设计者新要求，§1.22）：① `mine::types::Item`（`types/item.h`）——
  **不在图上**的内容（机器产出、配方进出、需求点名、玩家携带的都是它）：没有地块、没有占地、没有层，所以
  **不继承 `Tile`**（共用基类等于说两者是同一种东西）。身份与地块同一套：类别 + 注册表发出去的 id，名字永远在
  注册表里；`Item::valid(registry)` 回答"它背后的内容还在不在"——重载把内容拿走后，物品保留自己的 id 并
  **说出来**，而不是悄悄变成占了这个数字的另一条内容；默认构造的是**空槽**。② `item::` 定义器
  （`types/item_definition.h`）：引擎为它读的字段只有 `image`。`test_mine_types` 14 用例 / 187 →
  **15 用例 / 211 断言**、`test_content_pack` 198 → **231 断言**；套件 26 个测试全绿 |
| M2.8 | **故事模式的第一层与石头**（设计者新要求，§1.21）：① 本体内容第一次有层与矿物——`content/layers.ecfg`
  写 `size::` 100×100、2 个瓦片层、`floor:: full_flash:"dirt"`（把每个格子铺成本体自己的泥地），
  `content/ores.ecfg` 声明 `ore:: stone::`（设计者给的 `art/ore_stone.png`，128×128，一格一张图、不进图集），
  `scatter:: stone::` 撒 **20–35** 块（`density:0.003`、`floor:"dirt"`、撒在瓦片层 1）。② `layer::` 的
  书写顺序**就是挖下去的顺序**，`entrance` 因此正是玩家看到的第 1 层。③ 仓库里那份故事夹具的层名改成
  `fixture_shallow` / `fixture_deep`，让位给本体内容。实测（无头 1280×720）：`4 registered, 2 plot
  definition(s), 1 story layer(s), 0 error(s)`、`layer 0 is 100x100 with 2 tile layer(s): 10020 plot(s)`。
  `test_layer_rules` 23 用例 / 725 → **797 断言**、`test_content_pack` 198 → **215 断言**、`test_text`
  343 → **345 断言**；套件 26 个测试全绿 |
| M2.7 | **左上角的层数**（设计者新要求，§1.20）：世界视图左上角显示 `层1/2`——**从 1 开始数**
  （玩家数的第一层是第 1 层），斜杠后面是**故事描述的层数**；故事没有描述这一层（走到故事之外）或
  无尽模式时只写当前层——**没有总数可说时不编一个**（一条"HUD 说 6/3"的规则比不显示总数更难解释）。
  判断是纯逻辑：`layer_depth(规则, 层号)` 返回 `LayerDepth{number, total}`（`mine/layer_rules.h`），
  文案是三语言的 `world.depth` / `world.depth.endless`（`层{}/{}` / `层{}`，英文 `LAYER`、
  繁体 `層`）。它画在**图层之上**（与底部状态栏同一条规则——M2.6 修的那条），自带小面板，
  压在贴图上也能读；底部那行仍是**引擎的**编号（从 0 开始，与 `--mine-layer` 一致）——两个读者，
  两套编号。`test_layer_rules` 22 → **23 用例 / 725 断言**（从 1 开始、故事内给总数、故事外不给、
  无尽不给、负数层号读成第一层）、`test_text` 339 → **343 断言**（三语言字符串表）；套件仍是 26 个测试；
  真机无头 1280×720 实测第一层 `层1/2`、第二层 `层2/2`，世界视图截图全部重出 |
| M2.6 | **单矿物与散点生成器**（设计者新要求，§1.19）：① **`ContentKind::Ore`**——**追加**在类别表
  末尾（不动旧值），`content_kind_name` 给 "ore"；`ContentTable::deserialize` 现在接受**更少的类别段**
  （追加类别之前的存档表读出来就是"这一类一条内容都没有"），多于本版本知道的类别仍然拒绝。
  ② **`mine::types::SingleOre`**（`types/single_ore.h`）：`SceneTile` 的子类，只多一个 `is_ore()`
  标记（"这里有没有东西可以挖"）；一格一块——散点一格放一个，所以"哪一格有矿"与"哪块地块是那个矿"是
  同一个问题。定义器：`ore` → `SingleOre`，`kind_is_a_tile(Ore)` 为真。③ **散点生成器**：
  `layer::` 的 `scatter::`，一个条目一个（`read_scatter_rule` / `ScatterRule`），属性
  `kind` / `content`（撒什么）、`layer`（撒在哪个瓦片层）、`min` / `max`（最小/最大生成数量）、
  `density`（平均密度：每个可用格子以它为概率被选中，期望 `density × 可用格子数`）、`floor`（地板限制：
  只落在**地板创建器那一层**上地板是这个名字的格子里）。创建器**地板先铺、散点后撒**，可用格子 = 在图内 +
  这一层还没有东西 + 满足地板限制，数量夹到 `[min, max]` 再夹到可用格子数——**可用格子不够时地图赢**，
  差多少**说出来**。④ **新的报告通道**：`LayerSpec::problems`——生成器说得出它做不到什么（地板/散点
  落在这一层没有的瓦片层上、限制让可用格子少于 min），`MineWorld::enter` 把它并进建层报告，
  日志与画面都看得见；`LayerBuildReport::refuse()` 现在**同样的原因只留一条**、最多 16 条并计数
  （实测：地板名写错时 `192 placement(s) refused in all, 1 reason(s) listed above`）。
  ⑤ **修掉一个只有真机截图才看得见的渲染 bug**：世界视图把"没有贴图的内容"画在所有贴图之前，于是上一层
  没有图的矿被下一层地板的贴图盖住（撒了 13 块，一块也看不见）；现在**一层一层画**（每层先颜色后贴图），
  并且把 HUD 与指针移到图层**之后**——放大到 48 像素/格时贴图曾经盖住状态栏（旧截图里就有）。
  三趟：`draw_world_screen`（底）/ `draw_world_layer`（层）/ `draw_world_overlay`（界面）。
  **世界视图的五张截图都按新顺序重出了**（`world_empty` / `world_scatter` / `world_mirror` /
  `world_layer1` / `world_zh_hans`）——它们此前拍的正是那个被盖住的状态栏。
  ⑥ **验证**：`test_mine_types` 13 → **14 用例 / 187 断言**、`test_layer_rules` 14 → **22 用例 /
  712 断言**（每一条拒绝、数量公式、地板限制、两层不互相压、同种子同布局、超出瓦片层数说出来）；
  套件仍是 **26 个测试**（debug / release / asan / tsan / server-only 26/26、no-renderer 11/11、
  Ore 13/13）；真机无头 1280×720 得到 `world: layer 0 is 48x32 with 2 tile layer(s): 1549 plot(s)`
  = 1536 个地板 + 13 块矿；本体表 18 个对象 / 843 节 / 2627 符号。**没有往本体内容里加任何东西**：
  矿物与散点只在测试替身 `games/mine/tests/data/story_content/` 里。（**后来变了**：本体有了第一层与石头，见（五）。）文档：`docs/MODS.md` §0
  （散点生成器的属性表 + 两张新截图）、`docs/TYPES.md` §4/§11/§13、`packs/template/content.ecfg`
  （`ore::` 与 `scatter::` 示例）、本文档 §1/§2/§4/§6/§7/§8/§11 |
| M2.5 | **故事模式的层规则：层从数据里来**（设计者新要求）：① **`mine/layer_rules.h`**——`layer::` 下一个
  条目一层，**书写顺序 = 矿场顺序**（与注册表发号同序，第 n 层的内容 id 是 n+1，存档按名字对得上）；
  `read_layer_rule()` / `layer_rules()` / `LayerRules`（同名先声明者保留）与
  `story_layer_generator(rules, 世界形状)`（**不看种子**：预设就是每个世界一样）。② **两张引擎读的表**：
  `size::`（`width` / `height` 1..4096、`tile_layers` 1..32，缺省用会话/命令行的尺寸）与 `floor::`
  （地板创建器：`layer` 选瓦片层 + 规则 `full_flash:"<地板名>"` 把**每个格子**设成那个地板——一格一个
  地块，所以每格能单独换、`random_reverse` 才有意义）。条目下其余字段仍是设计者的；`size::` / `floor::`
  里的字段是引擎的，写错名字**指名报告**（`size has no field 'widht'`），`size:[40,24]`、`full_flash:3`、
  `floor.layer` 超出瓦片层数等一律**带文件名报告**且该层不进故事（包照常加载，列表显示 PARTIAL）。
  ③ **规则跟着包走**：管线从本体、内容包、模组包三处一起读（`ContentPipelineReport::layers`），
  模组加一层与本体加一层没有区别。④ **拒绝要有节制**：地板名不存在时层照建，每个格子被拒一次，但报告
  **只留一条原因**并计数（`LayerBuildReport::refuse()`：同样的原因去重、最多 16 条，
  `192 placement(s) refused in all, 1 reason(s) listed above`），画面中央写明原因（空层三种解释：
  构建拒绝 → 故事没描述这一层 → 调试填充提示；三语言新增 `world.story.none`）。
  ⑤ **实测**：`full_flash` 铺 48×32 = 1536 个地块 / 769 个翻转 / **0.7 ms**，200×200 = 40000 个 / 23.6 ms，
  512×512 = 262144 个 / **154.6 ms**（解析 → 规则 → 生成器 → 建层）；真机无头 1280×720 得到
  `world: layer 0 is 48x32 with 2 tile layer(s): 1536 plot(s), 0 ticking, 769 mirrored, 1536 cell(s)`。
  单测 `test_layer_rules` **14 用例 / 330 断言**；Tile2D 套件 25 → **26 个测试**全绿
  （debug / release / asan / tsan 26/26、no-renderer 11/11、server-only 26/26）；本体表 18 个对象 /
  824 节 / 2596 符号。**没有往本体内容里加任何东西**——层是设计者的数据（§7.3 / §7.8 / §7.10 仍在等），
  仓库里只有一份测试替身 `games/mine/tests/data/story_content/`。（**后来设计者给了第一层**，见（五）。）文档：`docs/MODS.md` §0（新小节
  "故事模式的层"）、`packs/template/content.ecfg`（`size::` / `floor::` 示例）、本文档 §4 / §7 / §8 / §11 |
| M2.4 | **代码表：让 C++ 模组能改本体**（`docs/TABLES.md`、`docs/ENGINE_API.md`）：① **表与工具**——
  `t2d/core/object_file.h` 读 ELF64 目标文件（含 COMDAT 组），`t2d/core/code_table.h` 是表格式 + `CodeImage`
  （放置、合并、重定位、跑 `.init_array`），`tools/codetab` 提供 `build` / `pack` / `dump` / `api` / `dumphead`。
  ② **整块本体进表**：`mine.codetab`（release 818 节 / 2585 符号 / 9891 重定位 / 1.26 MiB；debug 6011 / 20457 /
  27140 / 3.80 MiB），由 `codetab build` 编、带构建记录；`mine_game` 变成**启动器**——收集本体表 + `--table` + `packs/*.codetab`、合并、调用入口
  符号 `mine_game_main`；引擎留在可执行文件里，`--whole-archive` 链接并导出自己的符号。③ **公开面与版本规则**：
  `engine.api`（82 个符号：A 层 38 / B 层 44）是"模组能碰什么"，`api_verdict` 是"差多远还能用"——清单内跨整个
  major、清单外同版本静默 / ±1 minor 警告后加载 / 再远拒绝、major 不同一律拒绝；三处执行：构建期 `--api`、
  `codetab api`、启动器加载期。④ **打包**：`mine_package` 出发布包（strip 后约 0.9 MiB），`builddev` 出开发包
  （头文件含生成的 `config.h` + `engine.api` + 本体表 + `codetab` + 模板 + 文档），两个包都在只有解压目录的环境里
  实跑过（`0 error(s)`）。⑤ **修 bug**：同一份 vague linkage 定义被 GCC 吐成两份不同机器码（253 / 744 字节）时，
  旧的按"组内位置"去重会把一份的重定位写进另一份——Release 包启动即报 "a relocation runs past the section"；
  现在按**组签名 + 节名 + 字节**认同一份定义，被丢掉的拷贝连同重定位一起丢，越界重定位直接让**构建失败**。
  ⑦ **一个程序只有一份（本轮的修复）**：`codetab build` 在打包前先做一次部分链接（`<compiler> -r`）——一次构建
  是**一个程序**，链接器留下先到的那份。本体表里 9 个函数的 **55 份死拷贝**不再进表（845 → 686 节，
  2634 → 2190 符号，1.13 → 1.07 MiB），启动日志不再刷一页 "both define … and the two bodies differ"；
  同一场景新旧两张表渲染**逐像素相同**（`compare -metric AE` = 0）。部分链接留下的 `R_X86_64_NONE`（76 条）
  是"没有重定位"，运行时跳过它，而不是去解析它指的 0 号空符号。
  ⑥ **界面文本跟着包走**：`assets/text/ui.ecfg` 优先从可执行文件旁边读。单测 `test_code_table` 10 → **13 → 31 → 33 用例 /
  333 断言**、`test_mine_table`（3 用例 / 17 断言）；Tile2D 套件 23 → **25 个测试**全绿（debug/release/asan/tsan
  25/25、no-renderer 11/11、Ore 13/13）；演示模组 `mods/demo_mod/mod.codetab` 顶掉本体一个函数，输出从
  `Mine, unmodified` 变成 `Mine, modded` |
| M2.3 | **内容包是一个目录**（设计者新要求）+ **本体内容按同一条规则加载**：① **一个内容包 = 一个目录**
  （若干 `.ecfg` 内容文件 + 资源），`pack.ecfg`（可选）用**顶层键** id / name / version / requires
  说明这个包是谁——与模组的 `mod.ecfg` 同一套；没有它时目录名就是 id。旧写法（一个 `.ecfg` 文件就是一个包）
  被**报告**而不是静默忽略，内容文件里残留的 `pack::` 表也被指名（"header 现在在 `pack.ecfg` 里"）。
  ② **发现规则**：给一个目录，它本身是包就用它，否则它里面的每个包目录都是包（工作区）；工作区顶层散落的
  `.ecfg` 文件报告为"loose file"；带 `mod.ecfg` 的目录仍然归模组宿主，**不会**被当成内容包扫描。
  ③ **本体内容包**（`games/mine/content/`）走同一条规则：可执行文件旁边的 `content/`（`content_beside()`）
  优先，源码树兜底（开发时跑构建目录里的游戏）；它是加载顺序第一段，`--content <目录>` 在它之后追加
  （同一段，所以本体 id 仍然不会变）。④ `--pack <file>` 取消（`--packs <dir>` 覆盖两种用法：
  指一个包或指一个工作区）。⑤ **PARTIAL 与 FAILED 的界线**：包读到了但丢了东西（重名、贴图缺失、
  字段读不懂）是 PARTIAL，只有读不出来的包才是 FAILED。单测 `test_content_pack` 11 → **13 用例 /
  196 断言**、`test_content_search` 4 → **5 用例 / 41 断言**（含"一个 `packs/` 里同时放内容包与模组包、
  两者都加载且无冲突"、"本体内容包就在游戏旁边被找到"、"多文件包 + 相对各文件的贴图路径"）；
  截图全部按新形态重生成（内容列表里的来源现在是一行一个**包目录**，本体内容显示为 `FILE mine`）|
| M2.2 | **游戏自己找内容**（设计者新要求）：① `t2d/core/executable.h`——`executable_path()` /
  `executable_directory()` / `parent_directory_of()`，纯字符串的目录规则可脱离文件系统测试；
  ② `mine/content_search.h`——默认内容目录：**可执行文件旁边的 `packs/`** 第一顺位，
  工作目录下的 `packs/` 第二顺位，同一目录只算一次，只有存在的才进列表（缺省不是承诺：不存在不报错）；
  ③ **一个 `packs/` 放两种东西**：`*.ecfg` 是内容包，带 `mod.ecfg` 的子目录是模组包；
  `ContentPack::scan_directory` 不再递归进模组包目录（否则模组的内容文件会被当成包再注册一次，
  报成"已注册、未替换"）；④ `main.cpp` 里包与模组**各自独立**套用默认目录（只写 `--packs` 时模组仍自动找），
  并在启动日志里说明这次看了哪些目录。真机验证：把包与模组放进 `build/mine/debug/games/mine/packs/`，
  **从 `/tmp` 启动**仍然加载（1 包 + 1 模组 + 本体 = 3 项内容，0 错误；内容列表 3 个来源全 OK）。
  单测 `test_executable`（2 用例 / 18 断言）、`test_content_search`（5 用例 / 41 断言）；
  Tile2D 套件 21 → **23 个测试**（no-renderer 9 → 10）全绿；文档 `docs/MODS.md` §0、
  `packs/README.md`、`docs/SANDBOX.md` §2、`tile2d/README.md` 同步 |
| M2.1 | **世界（M2 第一段）**：① **`mine/world.h`**——`MineLayer`（地图格 + 地块 + 32×32 块索引 + 层自己的 `Rng`）与
  `MineWorld`（种子 + 层形状 + `LayerGenerator`，**只有被进入的那一层在内存里**，`enter(层号)` 现建现用，
  同一 `(seed, 层号)` 再进来是同一个矿场）。② **建层**：`place()` 走定义器造地块、**掷一次翻转骰子**、
  把占地写进每一格、进块索引；放不下 / 同层重叠 / 注册表没有这条内容 → **拒绝并说明**，不半途放下。
  ③ **两条推进路径**：`refresh()` 走过全部地块只为脏的付钱、`tick(dt)` 只走"会跑的"（创建时分会列表，
  不在运行时判类型）。④ **查询**：`ref_at` / `plot_at` / `top_plot_at` / `blocks(掩码, 格)` /
  `for_each_plot_in(矩形)`（跨块只访问一次）。⑤ **定义留下来**：`ContentDefinitions` 把管线本来就会读的
  `image`/`random_reverse` 留下并合进报告，建层不再猜。⑥ **世界视图**（会话 `Enter` / `--world-view 1`）：
  按游戏的方式画一层（瓦片层自下而上、地块画满占地、`mirrored` 翻 u 轴、无网格线标签），输入只有相机与指针，
  HUD 报层、地块、占地、翻转与两条路径这一帧做了什么；`[ ]` 换层、`F5` 重载并重建、`F6` 内容列表；
  `--layer-fill bands|scatter` 是调试填充（不点名内容，只铺注册表）。⑦ **修 bug**：重载内容替换纹理前先
  `wait_idle()`——销毁在用的纹理会 `VK_ERROR_DEVICE_LOST`（两版都复现，修后干净退出）。
  单测 `test_world`（12 用例 / 130 断言）；Tile2D 套件 20 → **21 个测试**全绿；文档补 §2/§3/§4/§8/§9/§11
  与 `docs/TYPES.md`、`tile2d/README.md` |
| M1 | 初版。仅记录设计者已确认的九条需求与工程约束；删除此前草稿中自行预设的资源、结构、配方、建筑、剧情与数值内容 |
| M1.18 | **美术资源规则落地**（设计者新增 §1.18，即 §7.13 的答案）：① **一块内容一张图、不进大图集**——
  沙盒的图片通道从"所有贴图打进一张 1024×1024 图集（统一格子、超出即拒绝）"改成**每份内容一张纹理**
  （`context().create_texture`），绘制时**按内容分组**：一个批次绑定一张纹理，所以屏幕上出现几种图就是
  几个批次（实测：只有泥地 2 个 draw call，加上仓库里 4 张内容贴图 5 个；此前恒为 2）。
  顺带修掉一个统计错误：帧计数器原来读的是"最后一个批次"的数字，多批次后必须累加（`ImagePassCost`）。
  ② **尺寸随意**（一格通常 128/256 像素，其它值也行）：不再有"图片大于格子就拒绝"这条路，也不缩放。
  ③ **命名不限，官方内容用蛇形命名**；泥地的 `random_reverse` 置为 **true**（§1.18）。
  `docs/MODS.md` §0 新增"美术资源的规则"，§7.13 标记为已确认 |
| M1.17 | **地板与第一份本体内容**（设计者新增 §1.15–§1.17）：① **`Floor`**（`types/floor.h`）继承
  `SceneTile`，**只多一个 `is_floor()` 标记**（基类默认假）——"是不是地板"是东西的**种类**而不是数据里的
  开关，所以机器问脚下、寻路问前面时不需要知道任何一块地板的名字。② **`ContentKind::Floor`** 追加在类别表
  末尾（类别值进地图格与存档，插中间等于重编号），`floor::` 表就是它的 **`.ecfg` 定义器**；
  沙盒把 `floor` 也算作占格子的类别，所以泥地可以直接铺出来看。③ **引擎会读的字段变成两个**：
  `image` 与 **`random_reverse`**（§1.15：由内容作者定义；`mirrored` 由存档保存，§1.46）；读不懂的字段**报告**
  （`random_reverse:1` 不当成假），本体内容/内容包/模组三处都在加载时读一遍。④ **定义器**
  （`types/tile_definition.h`）：`read_tile_definition`（读引擎字段）→ `tile_definitions`（走一份
  `.ecfg`，只收占格子的类别）→ `make_tile`（按类别造对象：floor→`Floor`、machine→`EntityTile`、
  structure→`SceneTile`），纯逻辑、可测。⑤ **第一份本体内容：泥地**
  （`games/mine/content/floors.ecfg` + `art/floor_dirt.png`）——**本体内容是第一段加载顺序，无需参数**
  （`--content` 在其后追加）。为此补的工程：**图片对所有来源一视同仁**（此前只有内容包解析图片，
  现在本体内容与模组内容文件也按"相对声明它的那个文件"解析、校验、进图集），
  **图集格子按实际贴图尺寸决定**（256×256 不会被拒绝也不会被缩放）。单测：`test_mine_types` 11 → **13 用例
  / 167 断言**（地板标记、定义器读字段与拒绝坏值、`make_tile` 的类别映射），`test_content_pack` 10 → **11
  用例 / 155 断言**（本体内容自带贴图、坏字段被报告），三语言界面与文档同步 |
| M1.16 | **地块继承树 + 渲染翻转**（设计者新增 §1.14）：① `EntityTile` 改为**继承 `SceneTile`**——
  实体地块**是**场景地块（世界变化时的按需刷新、脏标记它一样有），在此之上才加自己的节奏；因此
  "要不要 tick"不能靠运行时判类型，**层在创建时就把要 tick 的地块放进自己的列表**（刷新那一遍走过
  全部地块、只为脏的付钱；tick 那一遍只走机器），这正是省下来的东西。② 地块基类新增 **`random_reverse`**
  开关与 **`mirrored()`** 结果，`randomise_mirror(rng)` 在**地图初始化**时掷一次：为真则 50% 左右翻转渲染，
  掷的是**层自己的 `t2d::Rng`**（种子来自世界 seed，同种子同结果），**开关为假的地块不消耗随机数**
  （改一块内容不会把后面地块的骰子整体挪位），并且**它只关于渲染**——地块做什么从不被镜像；
  手工指定走 `set_mirrored()`。`test_mine_types` 9 → **11 用例 / 126 断言**（新增"机器既是场景地块
  又有节奏、两条路径互不代替"与"翻转掷骰的 50%、同种子可复现、开关为假不动随机数"）。`docs/TYPES.md`
  §3/§4 同步 |
| M1.15 | **内容逻辑层：`mine::types` + 地块基类**（设计者新增 §1.12、§1.13）：① 定义是数据、**逻辑是 C++**，
  后者住进 `mine::types`（`docs/TYPES.md`），这个命名空间是两半之间的契约，**里面不出现任何内容名字**。
  ② **地块基类** `types/tile.h`：占据格子的固定物体（地板、矿物、机器），身份是 kind + id（名字永远问
  注册表，地块不存名字；内容消失时保留 id 与位置、回来按名字修好），**占地是一个格子矩形**——锚点 = 左上角，
  `covers`/`cell_count`/`within`/`overlaps`，于是 **2×2、3×3、2×3 是同一个矩形而不是特例**；
  基类不可直接构造：地块只可能是下面两类之一。③ **两类地块是两个类**：`SceneTile`（场景/矿物/地板，
  **没有每帧路径**：脏标记 + `refresh()`，调用方只为"改过的东西"付钱）与 `EntityTile`（机器等功能地块，
  **自己带节奏**：`period_seconds()` 0 = 每 tick、`advance(dt)` 到点才跑；**按时间不按 tick 计数**，
  余数留下所以一秒的周期不漂移，**长于一个周期的一帧只跑一次**并把整段时间交给 `on_update(elapsed)`——
  地块不能补跑错过的 tick，否则产出会取决于帧是怎么掉的）。纯逻辑、无 Ore 依赖，单测 `test_mine_types`
  9 用例 / 103 断言。还没有用户：M2 的模拟是第一个使用者，"机器具体做什么"是设计者的内容（§7.3/§7.4/§7.7）；
  地块与地图的桥（把 3×3 写进 `ContentGrid`、锚点如何随存档往返）与模拟一起做 |
| M1.14 | **内容列表 + 调试输入服务器**：① **内容列表**（开始界面 `CONTENT` 行 / 沙盒 `F6` / `--content-list 1`）——
一次加载摊成一张表：一行一个来源（本体文件 → 内容包 → 模组包，按加载顺序），**没加载成功的也在表里**，
每行给出 id、版本、注册的内容数与贴图数、`NATIVE` 与状态 `OK`/`PARTIAL`/`FAILED`（`PARTIAL` = 加载了但丢了东西，
例如名字被先注册者占用）；`回车` 展开看它注册的每一条内容与 id，`F5` 当场重载，下方 `MESSAGES` 放这次加载
自己、不属于任何一行的问题（某行自己的错误不重复）。数据侧：`ContentPipelineReport::sources`（`ContentPipeline`
逐来源记录），`ModHost` 把**被拒绝的清单/重复 id** 也记进报告，"这个包在这儿、它没加载"因此看得见；
`mine/content_list.h` 是纯逻辑模型（选择、展开、滚动、消息去重），单测 `test_content_list` 9 用例 / 238 断言。
② **调试输入服务器**（`ore/debug/input_server.h`、`--input-server <port>`）：loopback TCP，一行一条命令
（`key`/`mouse`/`scroll`/`text`/`shot`/`quit`），喂给窗口层填的**同一个 `InputState`**；`ok` = 帧循环已应用
（读到 ok 再截图就是那条命令之后的那一帧），`timeout` = 该命令作废。它解决的是"窗口敲不进去"：Wayland 会话
自己决定键盘归属、嵌套合成器先截走事件、无头运行没有窗口——脚本化验证因此不再依赖合成器、焦点与指针位置，
**无头运行第一次可以被按键驱动**（配套：无窗口时帧循环也 `begin_frame()`，mine 的输入处理器改用
`Application::input()`）。框架另加 `--platform wayland|x11|null` 指定窗口系统。单测 `test_debug_input`
6 用例 / 103 断言（命令解析、错误信息、真实 socket 往返、按住 vs 点一下、双服务器）。三语言界面新增
`content.*` 与 `row.content` 字符串；`docs/MODS.md` §5、`docs/SANDBOX.md` §10、Ore README 同步；
本文档所有截图重出（内容列表三张 + 展开一张 + 真实窗口两张）。③ 顺带修掉：脚本化运行的 `--pointer`
在第一帧就被"没有鼠标"覆盖（无鼠标时指针位置是 (0,0)，居中后的地图那里在图外，于是试玩截图里
指针消失）——现在"指针跟随鼠标"从**真的出现过指针**开始（`mouse_seen_`：指针进入过窗口，或有位移）；
另修掉文档里 18 个指向不存在路径的截图链接（`docs/images/` → `../games/mine/docs/images/`） |
| M1.13 | **沙盒试玩（引擎）**：沙盒新增**试玩**状态——按 `P` 在“编辑 / 试玩”之间切换（`--playtest 1` 直接进入），
同一层、同一份内容、**同一个相机**（切换只换视口，不重置视角）。试玩按**游戏的方式画**：所有瓦片层自下而上、
不压暗、贴图按格子铺满，没有网格线、标签、内容面板与状态栏；按**游戏的方式操作**（§1.11、§3）：输入只有
**相机**与**指针**——方向键/WASD 连续平移（按住，不是一格一跳）、滚轮或 `+`/`-` 缩放、中键拖动、`C` 复位；
指针指着哪一格就在哪一格画框，底部一行 HUD 说出那一格是什么（层号/kind/id/名字，整叠自上而下，与状态栏
共用同一个 `cell_text()`）。**它不是玩法**：没有模拟、没有需求、没有推进、点击不做任何事（动作表属 §7.14），
也没有玩家角色——它验的是引擎这一半，并且是 M2 世界视图的第一个使用者。纯逻辑侧新增 `point_at()`/
`hovered()`/`point_at_cell()`/`set_viewport()`，`test_sandbox` 26 → **28 用例 / 716 断言**（指针在格内/格外/
图外、相机移动后同一屏幕点指向的格子随之改变、指针不是光标、视口变化不移动视角中心）；命令行新增
`--playtest` 与 `--pointer x,y`（脚本化运行没有鼠标，而试玩的截图少了指针就不算试玩）；顺带把“窗口尺寸/帧缓冲
尺寸变化”与“启动时缩放的 framebuffer 还没到”这件事说清楚：`Window` 在缩放因子真的变化时补一条日志
（缩放显示器上启动时那一行是未缩放的），`on_resize` 一律重新入框（首次 resize 正是缩放到达的那一次）。
截图与说明：`docs/SANDBOX.md` §9 |
| M1.12 | **修掉界面高亮与文字不重合（框架）**：排版实现把 pen 当**基线**用（`TextRenderer::draw()` 的文档却写着“pen 是左上角”），
于是每一行都被画在调用者为它预留的盒子**上方一个 ascent**：开始界面选中行的高亮条落在文字下面并压住下一行，
标题跑到面板外，沙盒格子的标签挂在格子顶端之上。修法是让实现与文档一致——**pen 是第一行行盒的左上角**：
新增 `t2d::line_box(fonts, style)`（`ascent` = 最高字面的 hhea ascent，`descent` = 其 descent，
`height` = `max(字号 × line_spacing, ascent + descent)`），`layout_text()` 把基线放在 pen 下方一个 ascent，
`measure()` 返回的盒子就是 `draw()` 填充的盒子。排版整段从 `render/text_renderer.cpp` 拆进 `t2d::text` 的
`text/text_layout.cpp`（无 GPU 也能排版，服务器可用），渲染器只剩“字形 → 图集 → 四边形”。`test_text` 新增
28 断言（同尺寸栅格化后的 ink 必须落在 `[0, height]` 内、换行、行距下限、空字体集），离屏像素测试新增
`text_is_drawn_inside_the_box_its_pen_describes`（旧行为下报 “the ink starts 8 px above the pen”）。界面侧行高
统一由 `line_for(size)` 给出（字体行盒与 1.45×字号取大），开始/会话面板改为**按内容定高**（原固定高度是照着错的
基线调的），高亮条就是行盒本身；沙盒色块改成两遍共用的正方形。三语言截图全部重出（`docs/TEXT.md` 新增 “Where a line sits”） |
| M1.1 | 新增 §6：内容注册与存档 id 策略（注册按名字、存档存数字 id、每存档自带 name→id 表、缺失内容报告而非重映射）；里程碑与术语顺延 |
| M1.2 | 新增 `.ecfg` 配置读取器（格式由仓库根 `example.ecfg` 定义）与内容加载器（配置文件 → 注册表）；§6 与 §9 相应更新 |
| M1.3 | 新增字体引擎（TrueType + CFF 轮廓、解析式抗锯齿、字形图集、UTF-8 排版）与多语言界面（`en / zh-Hans / zh-Hant`，运行时切换，语言决定 CJK 字面）；界面文案全部走字符串表，代码中无硬编码文案 |
| M1.11 | **修掉缩放显示器上的指针偏移（框架）**：窗口系统报告的指针位置是 *screen coordinates*（窗口内容区大小），而绘制与命中测试用的是 *framebuffer pixels*——1.6667 倍缩放的 GNOME/Wayland 会话里是 2133×1200 对 3555×2000，于是指针被当成帧缓冲像素用，界面越往右下偏得越多。修法是在平台边界换算一次：新增 `ore::PixelScale`（逐轴 `帧缓冲尺寸 / 窗口内容尺寸`，窗口尺寸为 0 时退化为 1.0）与 `InputState::add_pointer_event()`（位置与增量都存帧缓冲像素，指针进入窗口后的第一个事件不带增量），`Window` 在窗口尺寸/帧缓冲尺寸变化时重算，并把因子打进启动日志；`Window::pixel_scale()` 供自己读 GLFW 指针的应用使用。单测 `test_input_map` 7 用例 / 66 断言（含 2 倍、1.6667 倍与退化尺寸）。真机验证：scale 2 的嵌套合成器里合成器把指针放在逻辑 (400,300)，引擎报告 (800,600)，沙盒选中并高亮的那一格正好包含该像素 |
| M1.10 | **大图与相机（引擎）**：框架新增 `t2d::Camera2D`（世界↔屏幕、锚点缩放、`fit`/`clamp_to`/`visible_cells`，纯数学，`test_camera2d` 7 用例 / 1986 断言）；游戏新增 `mine::ContentGrid`（每格 4 字节、按层惰性分配、O(1) 计数，`test_content_grid` 5 用例 / 105 断言），沙盒整体改用它，**存储从 37 字节/格降到 4 字节/格**（1024×1024×8 层：414.6 MB → 116.6 MB，5.30 s → 1.23 s）；绘制只走可见格子，超过四边形预算时按块采样（`draw_step_for`），低缩放自动关网格线与标签，状态栏新增 `VIEW`/`STORAGE` 行（含丢帧警告）；沙盒新增 `--view x,y[,zoom]`；修掉两个框架缺陷：退出顺序（`wait_idle()` 必须在 `on_shutdown()` 之前，否则无头运行 100% `VK_ERROR_DEVICE_LOST`）与 `AppConfig::upload_segment_size`（ring 段不足时 sprite batch 整批丢弃、整帧空白）；布局格式 `MSB3`。§2/§3/§8/§9 同步更新，`docs/SANDBOX.md` §7 记录大图与相机的真机数字 |
| M1.9 | **内容包项目 + 两条新需求**：新增 `tile2d/packs/` 内容包工作区（游戏运行时自动加载 `./packs`）与 `packs/template/` 模板包项目；包目录改为**递归**扫描（一个工作区可放多个包项目，跳过 `.` 开头的项），并有测试保证模板永远可加载且**注册 0 项内容**。需求侧记录设计者新确认的两条：**贴图采用多边形风格**（§1.10；经设计者澄清：多边形是**美术风格**，仍然使用**图片资源**——§2 据此定下"内容包带图片文件 + 内容用相对路径引用 + 引擎解析校验"的约束，§7.13 改为问图片规则）与**没有玩家角色、所有玩家上帝视角操作**（§1.11 → §2/§3 改为相机 + 指针，无角色碰撞，玩家位置不进快照）。内容包加载现在会解析并校验 `image` 字段 |
| M1.8 | **纯 ecfg 内容包**：一个 `.ecfg` 文件即一个包（可选 `pack::` 头：id/name/version/requires），`--pack` 与 `--packs`（目录扫描 + 依赖排序），缺省自动加载工作目录下的 `packs/`；新增 `ContentPipeline` 把**本体内容 → 内容包 → 模组包**三个来源装进同一个注册表、同一份报告，游戏本体（会话界面）与沙盒都用它，F5 全部重载；单测 `test_content_pack`（7 用例 / 85 断言） |
| M1.7 | **模组包**：内容（定义与逻辑）从外部包加载——`mod.ecfg` 清单、依赖排序与校验、同名冲突报告而非合并、可选的 C++ 模块（`dlopen` + 版本化 C ABI `mine/mod_api.h`，`on_load`/`on_unload`、按 `struct_size` 只追加地演进）；框架侧 `t2d/core/module.h`；沙盒 `--mods` 与 F5 重载、状态栏 MODS 行；文档 `docs/MODS.md` |
| M1.6 | **删除横版演示**（设计者确认它不是项目内容）：平台跳跃 `World`、快照/命令、客户端预测/和解/插值、`ServerHost`/`LocalClient`、三个演示程序、内置平台 tileset 与程序化 tileset 图集、演示关卡与截图。保留内容无关的传输层（`ILink`/共享内存/KCP/分帧/握手/地图分块）并继续由 `test_kcp`、`test_protocol` 覆盖；`TilemapRenderer` 去掉玩家/拾取物绘制与内置图集依赖（图集网格改由 `Tileset::set_atlas_grid` 声明），`Tileset` 去掉内置 tileset，`TileMap` 去掉内置 ASCII 图例。测试套件 17 → 13（删掉 `test_snapshot`/`test_atlas`/`test_integration_*`），预设 `server-only` 改名 `no-renderer` |
| M1.5 | **多层瓦片地图**：`TileMap` 支持 1..32 层（默认 1，既有调用不变）、层掩码查询、逐层填充/计数/ASCII、序列化 v2、校验和含层数；渲染器按层自下而上；沙盒可分层绘制与编辑（`--tile-layers / --layer / --fill-layer`，`[ ]` 切层，布局 magic `MSB2`）。三层布局的真机往返：699 格 / 438 个 id 位移后仍逐格对上，删掉内容后 140 格在三层上被标为缺失 |
| M1.4 | 新增**单层沙盒**（内容调试工具）：`--world sandbox` 与 `--content / --grid / --fill / --layout / --save-layout / --dump-layer`；F5 按名字重载、F2/F3 布局往返、F4 文字导出；界面三语言。修掉 `SpriteBatch::draw_rect` 的 uv 区间采样 bug（矩形变渐变）并加离屏回归测试。文档 `docs/SANDBOX.md` |
