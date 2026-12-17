# 存档：`.t2dsave` 与 `t2d::save`

设计者原话："做存档功能，格式命名为.t2dsave，存档做成单独的模块方便多个游戏，甚至是多个机制不同的游戏复用"。

## 为什么是一个独立模块

存档里有两件事，必须分开：**容器**（一个文件、它的版本、它的校验和、它怎么被读回来）和**内容**
（这个世界存了什么）。容器对所有游戏都一样，内容只有那个游戏知道。`t2d::save` 只做容器：
它把一份存档拆成若干个 **chunk**（四字符 id + 版本 + 字节），从不看任何一个 payload 里面是什么，
也不认识任何游戏的名字、格子、实体或数值。

所以一个回合制战棋、一个物理沙盒、一个和它们机制完全不同的游戏，可以共用同一套读/写/校验代码，
各自决定自己的 chunk id、版本与字段；**读不懂的 chunk 原样留着**（游戏忽略它，存档不丢它），
存档工具与玩家之间的兼容性因此不依赖任何一个游戏的内部结构。

## 文件格式（所有整数小端、无填充、无尾部字节）

| 字段 | 大小 | 说明 |
|---|---|---|
| magic | 4 字节 | `T` `2` `D` `S`（`t2d::save::kMagic`，即 `fourcc('T','2','D','S')`） |
| format version | u16 | 容器格式版本，当前 `1`；不认识就拒绝，绝不猜 |
| game name | u16 + 字节 | UTF-8，1..64 字节；区分两个游戏的存档 |
| game version | u32 | 游戏自己的版本号，容器只负责带上 |
| chunk count | u32 | 0..256 |
| chunk（每个） | | |
| &nbsp;&nbsp;id | u32 | 四字符 id（fourcc），不能是 0 |
| &nbsp;&nbsp;version | u32 | **游戏自己的** chunk 版本；容器只记录、不解释 |
| &nbsp;&nbsp;payload size | u32 | 该 chunk 的字节数，最大 64 MiB |
| &nbsp;&nbsp;crc32 | u32 | payload 的 CRC-32（IEEE 802.3，与 zip/PNG 同一个多项式） |
| &nbsp;&nbsp;payload | 字节 | 游戏自己的数据 |

chunk 的 `version` 是**游戏**的：容器不做版本比较，玩家用旧游戏读新存档时，"这个 chunk 我认不认得/
能不能读"是游戏自己判断的事。容器只保证：同样的字节读出来还是一样的字节。

## 用法

```cpp
#include <t2d/save/archive.h>
namespace save = t2d::save;

save::File file;
file.game = "puzzle";                      // 1..64 字节
file.game_version = 3;

save::Writer writer;                       // 一个 chunk 的 payload
writer.write_u32(7);                       // 第 7 回合
writer.write_string("blue");               // 轮到谁
file.chunks.push_back({save::fourcc('T','U','R','N'), 1, writer.finish()});

std::string error;
const std::vector<u8> bytes = save::encode(file, &error);
if (bytes.empty()) { /* error 里是可读的原因 */ }

const std::optional<save::File> back = save::decode(bytes, &error);
if (!back.has_value()) { /* 坏文件：error 说明哪一步不成立 */ }

if (const save::Chunk* turn = back->find(save::fourcc('T','U','R','N')); turn != nullptr) {
    save::Reader reader(turn->payload);
    u32 round = 0;
    std::string player;
    if (reader.read_u32(round) && reader.read_string(player)) { /* ... */ }
}

save::write_file("campaign.t2dsave", file, &error);
const std::optional<save::File> loaded = save::read_file("campaign.t2dsave", &error);
```

`Writer` / `Reader` 是 **payload** 的工具（u8/u16/u32/u64/i32/f32/bool/string/bytes）：
`i32` 用 zigzag（和引擎的 `ByteWriter` 一致），`f32` 按位写（浮点原样往返），`string` 是 u16 长度 + 字节。
读越界就返回 `false` 并带一句可读的 error，不抛异常、不返回半个结果；写坏了之后 `ok()` 变假、后续写入被忽略。

文件名助手：`save::ends_with_extension(path)`（大小写不敏感）、`save::with_extension(path)`（没有就补
`.t2dsave`）。约定：**所有存档以 `.t2dsave` 结尾**，界面上的 "保存/另存为" 只用这一个扩展名。

## 错误、版本与限制

`decode()` 拒绝一个文件的条件，每一条都给可读的 error：

* magic 不对、`format version` 不认识；
* 截断（在任何字段中间结束）、尾部多余字节；
* `game` 为空或超过 64 字节；chunk 数超过 256；
* chunk id 为 0、payload 超过 64 MiB、同一 id 出现两次；
* payload 与它记录的 CRC-32 不符（翻一位就能抓到）。

`encode()` 同样拒绝这些（空/过长 game、>256 chunk、id 0、重复 id、payload 超限），返回空 vector + error：
一个写不出合法格式的编码器不能悄悄写一个坏文件。

容器版本（`format version`）变了就是**不兼容**：旧游戏读新文件会明确拒绝，而不是误读。游戏自己的
`game_version` 与每个 chunk 的 `version` 都由游戏解释——容器只把它们带回来。

## 第二个游戏（机制完全不同）怎么复用它

同一个容器、完全不同的字段。一个物理沙盒：

```cpp
#include <t2d/save/archive.h>
namespace save = t2d::save;

save::File file;
file.game = "sandbox";
file.game_version = 12;

save::Writer bodies;
bodies.write_u8(2);                          // 两个刚体
for (u32 id = 1; id <= 2; ++id) {
    bodies.write_u32(id);
    bodies.write_f32(1.5f);                  // x
    bodies.write_f32(-2.25f);                // y
    bodies.write_bool(false);                // 是否休眠
}
file.chunks.push_back({save::fourcc('B','D','Y','1'), 4, bodies.finish()});

save::Writer clock;
clock.write_u64(123456789ull);
clock.write_bool(true);                      // 暂停中
file.chunks.push_back({save::fourcc('C','L','K','1'), 2, clock.finish()});

const std::vector<u8> bytes = save::encode(file);
```

它和战棋的例子共用同一份 `archive.h`、同一套 CRC 与限制，但两边的 chunk id、版本、字段没有一个字相同；
一个游戏读另一个游戏的存档也不会崩——只是 `find()` 找不到自己的 chunk。`tile2d/tests/test_save.cpp` 里
这两个游戏就是测试用例（`two_games_with_different_mechanics_share_one_archive`）。

## Mine 的存档

`mine` 的存档（`tile2d/games/mine/include/mine/game_save.h`）用同一个容器：`game` = `"mine"`，
`game_version` = 1，每个 chunk 的 `version` 是 1（`kGameSaveChunkVersion`），`TASK` 与 `TUTS` 另有自己的版本（见下）。六个必需 chunk 缺一不可，
RSCH、TASK、TUTS 与 CMPT 可选：

| chunk | 内容 |
|---|---|
| `META` | 会话（模式/角色/种子/端口/连接地址）、世界形状与种子、层的编号/形状/种子、世界时钟、镜头中心与缩放 |
| `CONT` | 写档时的注册表**名字表**（kind + name），读档时按名字把存档的 id 翻成本次构建的 id |
| `UNLK` | 建筑解锁表（`BuildingUnlocks::serialize`：'UNL1' + 版本 + 每行 kind/id/unlocked） |
| `PLOT` | 每块地的 kind/id、所在层、锚点、尺寸、镜像、建造中、计时参数、钻头产量、容器内容；**按放置顺序**。建造中的地块写的是它**将要变成的目标**的身份与状态，`under_construction` 位写 true（见下） |
| `ENTT` | 地上的掉落物：kind/id、位置、数量（堆） |
| `BUIL` | 进行中的建造扫描线（`sys_building` 地块）：地块在 `PLOT` 里的下标、已扫时间、总时间；字节格式与旧版完全相同 |
| `RSCH` | 已研究的科技节点（`ResearchState::serialize`：'RST1' + 版本 + 每行 kind/id/researched）。**可选**：旧存档没有它，读档按无研究处理 |
| `CMPT` | 自定义组件状态。**可选**：没有自定义状态时不写；旧存档没有它，读档按组件自身默认值。格式：count u32，随后每条 plot u32（`PLOT` 下标）+ type_id u64 + schema version u32 + size u32 + bytes |
| `TASK` | 任务方块做到哪一步，以及 rate 步的实时进度（`docs/GAME_DESIGN.md` §1.52–§1.55、§1.59）。**可选**：没有任务方块时不写；旧存档没有它，读档时每个任务方块都从 0 开始。**chunk 版本 3**：count u32，随后每条 plot u32（`PLOT` 下标）+ completed u32 + 当前任务有效 id（字符串：u16 长度 + 字节；已完成/链空写空串）+ held f32 + entries u32（≤ `kMaxTaskWindowEntries`），再随后 entries 条 remaining f32（**剩余秒数**）+ amount u32（只写有 task 组件的地块）。**版本 1**（plot u32 + completed u32）与**版本 2**（无 id 的 plot/completed/held/entries 记录）仍可读 |
| `TUTS` | 教程进度（`docs/GAME_DESIGN.md` §1.59、§1.60、§1.61）。**可选**：没有教程的地块时不写；旧存档没有它，读档时所有教程都从第 0 条开始。container 检测器的观察记忆（`track:"add"`）是临时状态、**不在 `TUTS` 里**（读档后重新取基线；`track:"count"` 按当前库存立即判断）；container 的读取错误分支（`on_error`，§1.62）也只是当前教程变化，按教程 id 照旧存/读；`research` 检测器（§1.63）读的是当前存档的 `RSCH`（`ResearchState`），研究状态不写进 `TUTS`；`dialog` 检测器（§1.64）的当前段进度（`TutorialData.dialog[8]`）同样是临时显示状态、不写进 `TUTS`——`TUTS` 仍版本 2、无新字段，读档/重挂后当前 dialog 教程从第一段重新显示（当前教程 id/锁存/计时/elapsed/变量照旧恢复；完成 dialog 进入下一教程后进度照常保存）。**chunk 版本 2**：count u32，随后每条 plot u32（`PLOT` 下标）+ current u32（当前教程下标）+ 当前教程 id（字符串：u16 长度 + 字节；完成时为空串）+ latched u32（当前教程锁存节点位）+ judging u8（0/1）+ judge_elapsed f32 + elapsed_count u32（当前教程叶子数，完成时 0）+ elapsed f32 × elapsed_count + variable_count u32（已设置变量数，≤ `kMaxTutorialVariables`）+ 每变量 name（字符串，≤ `kMaxTutorialVariableNameBytes`）+ kind u8（1 = position，目前只有这一种）+ x i32 + y i32。建造中的任务方块，状态在其目标上（同 TASK 的“拥有者”）。**版本 1**（没有变量段）仍可读 |

`PLOT` 的字节布局没有变，但字段来源已经是运行时组件：container 槽位来自 `ContainerData`，ticking
的 period/elapsed 来自 `TickerData`，drill 的 produced 来自 `DrillData`。**建造中的地块**在运行时是
`sys_building`（`docs/GAME_DESIGN.md` §1.57，`docs/RUNTIME.md`）：它站在 `build_target()` 给出的目标
地块的格子上，本身没有 container/ticker/drill，所以 `PLOT` 里那条记录写的是**目标的** kind/id、
ticking、drill、container 及其状态，而 layer/锚点/尺寸/镜像取 `sys_building` 自己的（与目标相同），
`under_construction` 位写 **true**；`BUIL` 里按 `PLOT` 下标写 `sys_building` 的 elapsed 与 seconds。
也就是说，新构建写出的 `PLOT`/`BUIL` 字节与旧构建写出的**一模一样**：旧构建读新档时看到“正在建造的
目标地块 + 一条扫描线记录”，照旧按 `under_construction` 恢复；新构建读旧档时，看到 `under_construction`
为 true 且 `BUIL` 有对应记录，就把它读成 `sys_building` 半建状态，扫完时换成目标。旧构建不认识
`sys_building` 这个名字，但它的存档里从不出现这个名字——这正是这条兼容路径成立的原因。
`tile_type` **不写进存档**：它属于内容定义，读档时按 `CONT` 的名字表找到本次构建的定义，再由
`TileDefinition.tile_type` 在同一套共享 `TileTypeRegistry` 里解析。因此读一份用自定义 tile 的存档，
提供该 tile 类型的 dlopen 模组必须已加载；否则该内容会被当作不可翻译而整档拒绝（与缺任何其它内容
的规则相同）。

CMPT 只写**非内置**组件的状态（内置字段归 PLOT 所有，重复写会被读档拒绝），且只写实现了
save/load 回调、且这次确实返回了字节的组件；它按保存时的 PLOT 下标定位地块。读 CMPT 时，类型
不存在、schema 版本不符、回调拒绝、同一 plot/type 重复、或指向内置组件，都整档拒绝；CMPT 不
存在则正常按默认状态读回。PLOT 的字节布局没有变化，旧存档不需要重写。

**TASK 与 CMPT 的拥有者**：一条记录总是按 `PLOT` 下标写、按同一个下标读，但状态可能属于另一块地
——任务链/自定义组件在 `sys_building` 上时，拥有者是 `build_target()` 的目标（建造中的任务方块
把任务链放在目标上，`sys_building` 自己只有 sys_building 组件、它的内置组件不写 CMPT）。写出时
先看 `PLOT` 自己有没有该组件，没有且它是 `sys_building` 就看目标；读入时同样先找 `PLOT` 自己、
再找目标。读档结束的结算循环对每个地块的拥有者各跑一次，目标也在内。

TASK 只写有 task 组件的地块（在 PLOT 里按放置顺序；建造中的任务方块，任务链在它的目标上，见下
面的“拥有者”一段），读档时按同一个下标找回地块的拥有者：下标越界、指向没有 task 的地块、同一地块
出现两次，都整档拒绝。保存的 completed 若比本次构建给这块地的任务数还大
（设计者把任务改短了），**夹到任务总数**并往 `report.warnings` 写一条说明——内容变了不是丢整座矿的
理由（这是 v1/v2 与 v3 找不到 id 时的规则，v3 的按 id 规则见下）。TASK 不存在则每个任务方块都从 0 开始；容器里的物品照旧由 PLOT 恢复，读档结束对每个任务方块
跑一次结算，让容器里已经够数的物品立即成为进度。

TASK **版本 2** 不只存 `completed`：它把 rate 步的**已持续秒数 held** 与**当前窗口的交付记录**也写下来
（§1.55）。窗口记录用的是**剩余秒数** `remaining = window - (now - at)` 加数量，而不是时间戳：读档后
层时钟从 0 开始，剩余寿命与存档时**完全一致**，所以不需要额外存层时钟；读档时恢复成
`at = remaining - window`（窗口在 `at <= now - window` 时丢弃，这个位置正好剩 `remaining` 秒）。
恢复顺序是**容器（PLOT）→ TASK（completed/held/窗口）→ 逐个任务方块结算**：如果存档时 held 刚好
够 `hold`，读档的结算会立即完成这一步并消费容器里的物品，与存档前一刻的表现一致。

**旧档兼容**：TASK **版本 1**（count + plot + completed）照旧可读，读回来 held=0、窗口为空；**版本 2**
（无 id）按保存的 completed 下标恢复，held/窗口照旧，容器物品保留。版本不是 1/2/3 的、越界/重复 plot、
非 task 地块、entries 超限、remaining 非有限或 ≤0、amount=0、尾随字节、id 字段截断/超长都**整档拒绝**。
没有 TASK chunk 的旧档仍按全部从 0 开始。

TASK **版本 3** 在 `completed` 后多一个**当前任务的有效 id**（`docs/GAME_DESIGN.md` §1.59 ⑦）：任务的 `id` 字段写了就用它，没写用条目名（`name`），有效 id 在同一内容内唯一（重复在读内容时拒绝）。写出时若当前步骤存在（`completed < tasks.size()`）写它的有效 id，链已走完或内容没有该下标时写空串。读档时：**id 非空**就在当前内容的 `tasks` 里按有效 id 找下标——找到就把 `completed` 设成新下标（即使与保存的下标不同，不算错）；找不到就按保存的下标夹到 `0..任务数` 并往 `report.warnings` 写一条 `the task '<id>' this save names is not in the content any more; resuming at step N`（此分支不再另写 `clamped`）。**id 为空**（保存时已完成，或 v1/v2 没有 id）沿用原逻辑：`completed` 夹到任务数，保存值超过任务数时写原来的 `... the count is clamped` 警告；保存时已完成而内容追加了任务 → 从旧任务数（新任务）继续。其余 held/窗口的校验、恢复与“读档后逐个任务方块结算”都不变。**版本 1/2 仍可读**：v2 没有 id 字段，按保存的 completed 下标恢复；v1 读起来 held=0、窗口为空。版本不是 1/2/3 的、或新字段截断/超长的整档拒绝（消息含 `TASK` 与版本号）。

**TUTS（教程进度，版本 2）** 保存每个有教程程序的地块（或在建 `sys_building` 的目标）的当前教程与当前教程的实时状态：count u32；每条 plot u32（`PLOT` 下标）、current u32、当前教程 id（字符串，u16 长度 + 字节，≤128 字节；已完成时为空串）、latched u32、judging u8（0/1）、judge_elapsed f32、elapsed_count u32（当前教程叶子数，完成时 0）、elapsed f32 × elapsed_count；**版本 2** 在最后加变量段：`variable_count u32`（只数 `kind != kTutorialValueNone` 的已设置槽，按槽位顺序；`kind` 目前只能是 `1` = Position）随后每变量 `name`（字符串，u16 长度 + 字节，≤32 字节）、`kind u8`、`x i32`、`y i32`。写出时只写 `has_tutorial_program() && tutorial.count() > 0` 的地块（变量属于这个任务方块，教程链已完成也照样写已设置的变量）；没有这样的地块就不写 chunk。它只存**当前**教程的锁存/计时/elapsed 与方块已设置的变量（已完成的教程不保留状态）。读档与 `PLOT` 的重建、`LayerRules`、教程 id 与变量名有关（`docs/GAME_DESIGN.md` §1.59 ⑤、§1.60 ④）；`container` 检测器的观察记忆（`TutorialData.container[8]`：`track:"add"` 上次观察的格、数量与 valid）是运行时临时状态、**不写入 `TUTS`**（`TUTS` 仍版本 2，格式未变）：读档后 `restore` 把它清空，add 叶的下一次有效观察重新取基线，count 叶按当前库存立即判断（见 `docs/GAME_DESIGN.md` §1.61 ②④）。container 的读取错误分支（`TutorialTick::ReadError`，`docs/GAME_DESIGN.md` §1.62）也只把 `current` 换成 `on_error` 目标教程并清空该教程状态（变量保留）：`TUTS` 仍版本 2、无新字段/新状态，当前教程按 id 照旧保存/恢复。`research` 检测器（`op:"research"`，§1.63）读的是当前存档的 `RSCH`（`ResearchState`）与当前注册表，研究状态不写进 `TUTS`：`TUTS` 仍版本 2、无新字段；读档/重载后 research 叶在下次世界界面 tick 按当前 `RSCH` 求值（已被 `TUTS` 恢复锁存位的叶不再调用探针）；`dialog` 检测器（`op:"dialog"`，§1.64）的页进度（每叶当前段）也是运行时临时状态、不写入 `TUTS`（仍版本 2、无新字段/新状态）：读档/重挂后 `restore` 把 `TutorialData.dialog[8]` 清 0，当前 dialog 教程从第一段重新显示；当前教程 id/锁存/计时/elapsed/变量照旧按 `TUTS` 保存恢复；完成 dialog 进入下一教程后，保存的 current/id 是下一教程、页从 0 起，下一教程进度正常存档：

* `load_game_save(file, registry, definitions, report, layers)` 的最后一个参数是**当前内容加载的层规则**（app 传 `&content_.report().layers`；可空）。重建每个 `PLOT` 时，按“瓦片层 + 锚点 + kind + content 名”在 `layers` 的对应层（`META` 的层号就是 `LayerRules` 的顺序）里匹配 `place_block` 的 `tutorial::` 并**重新挂上教程程序**（普通地块与在建 `sys_building` 的目标都挂；发生在 `place`/`place_sys_building` 之前）。`layers == nullptr` 时不重建教程，`TUTS` 记录全部按“内容已移除”警告跳过。
* 读 `TUTS`（在所有地块建好、TASK 结算之后、CMPT 之前）：按 id 在当前教程程序里找 `current`：**找到**就用它的下标，并且当 `elapsed_count` 等于该教程的叶子数时恢复 `latched`/`judging`/`judge_elapsed`/`elapsed`（该教程 `judge <= 0` 时 `judging` 归 0、`judge_elapsed` 归 0，防止无效计时）；叶子数不同 → 该教程状态清零，警告 `the tutorial '<id>' changed shape; its progress restarted`。**找不到 id** → 用保存的 `current` 夹到 `0..教程数`，警告 `the tutorial '<id>' this save names is no longer defined; resuming at step N`；若保存下标超过新教程数，再加一条 `clamped` 警告；状态清零。**id 为空**（保存时全部完成）→ 用保存的 `current`；超过新教程数就夹取并写 `clamped` 警告；新内容在末尾追加了教程时，从新教程（旧总数那一条）开始、状态清零。夹取后等于教程数（全部完成）→ 恢复成完成态（状态全零）。`TUTS` 记录指向的地块没有教程程序（层规则删了 `tutorial::`）→ **跳过该条**并警告 `the TUTS record for plot N names a plot that no longer carries a tutorial; skipped`（不拒绝整档，属内容变更）。
* **版本 2 的变量**：base 状态 `restore` 已把方块变量清空；随后每个保存的变量按**名字**恢复：`view.find_variable(name)` 找到槽就 `set_variable(slot, {kTutorialValuePosition, x, y})`；找不到（新内容删了/改名了 `dump_position` 声明）→ 整条记录仍成功读入、该变量丢弃并往 `report.warnings` 写 `the tutorial variable '<name>' is no longer defined; dropped`（每个变量一条）。变量恢复与教程 id 找不到、叶子数变化、`current` 夹取、全部完成**互相独立**（只要新内容还声明这个名字，变量照样恢复）；TUTS 记录因 owner 没有教程程序被整条跳过时不恢复变量、也不额外加变量警告（已有跳过警告）。**版本 1** 记录没有变量段：变量视为全部未设置；新构建总写版本 2。恢复后的变量（Position）既供描述 `{变量}` 插值、也供 `container` 检测器的 `target` 选块（`target:"crate_at"` 读该变量的 `(x, y)`）；`container` 的 add 观察记忆不存档，读档后重新取基线；container 的读取错误（`on_error`）分支保留变量，读档后目标教程同样可继续用这些变量。
* **container 观察记忆**：`TUTS` 不保存它；`restore` 清空 `TutorialData.container[8]`（与变量清空一起），教程推进/失败 retry/on_fail 的 `reset_state` 也清空它（变量保留）。所以读档后的行为是：`track:"add"` 的第一个有效观察取当前库存作基线（读档前已有的库存不算新增），`track:"count"` 按当前库存立即检查是否 `>= count`；物品 id 与探针在放置/读档时由当前注册表与层重建。
* **畸形 TUTS 整档拒绝**：版本不是 **1/2**（消息 `the TUTS chunk is at version <v>, and this build reads versions 1 and 2`）、count 超过 `PLOT` 数、plot 下标越界、同一 plot 两次、judging 不是 0/1、`judge_elapsed` 非有限或负数、任一 `elapsed` 非有限或负数、`elapsed_count > kMaxTutorialLeaves`（8）、id 字符串超长/截断、`variable_count > kMaxTutorialVariables`（8，消息含变量上限）、变量名非法/空/超 32 字节（消息含 `names variable '<name>'` 与名字规则）、变量 `kind` 不是 1（0 或未知值拒绝，消息含 kind 值）、同一记录内变量名重复（`twice`）、变量段截断（`a TUTS record cannot be read`）、`TUTS` 有尾随字节。错误信息带 `TUTS`。
* 没有 `TUTS` 的旧存档（或没有教程的存档）不受影响：所有教程从第 0 条开始，变量全未设置。`TUTS` 是可选 chunk；新构建写带 `TUTS` 的档时，不认识它的旧构建会忽略它，教程进度只会丢失而不会读错。



读档是**要么整座矿、要么什么都没有**（`load_game_save`）：

* 六个必需 chunk 必须都在、版本都是 1；认不得的 chunk 被忽略而不是报错（新存档旧游戏仍能读）。
* `TASK`/`TUTS`（可选）存在时按上面的版本与记录规则校验并恢复（`TASK` 读 1/2/3，`TUTS` 读 1/2）；`TUTS` 需要可空的 `LayerRules` 参数，按当前内容的层规则重建教程程序，变量按名恢复（恢复的变量同时供描述插值与 container `target` 选块；container 观察记忆不存档、读档后重新取基线）。
* `CONT` 的名字表必须能**完整**翻译：存档里有、本次构建没有的内容，整档拒绝（并报出缺了哪些）。
* 地块按存档顺序经 `MineLayer::place`（普通地块）或 `MineLayer::place_sys_building`（`BUIL` 里有的
  地块，按保存的 seconds 建 `sys_building`，目标按保存的 kind/id 经 `CONT` 翻译）重新放置，所以放置
  规则（层、格子、钻头底下要有矿）第二次也照样生效；一块放不下、或容器装不下存档里的东西，整档拒绝。
* `BUIL` 与 `PLOT` 的“建造中”必须一致，而且这是**先配对、再重建**的：先读 `BUIL` 并预校验下标在
  范围内、同一块地不出现两次（越界报“has N plots”，重复报“twice”）。有 `BUIL` 的地块必须是
  `under_construction` 的（否则报“not under construction”），`seconds` 必须有限且 > 0、`elapsed`
  有限且 ≥ 0 且 < `seconds`（否则报“cannot be restored”），然后才按 `sys_building` 重建，并把保存的
  mirrored 同步到 `sys_building` 与目标、把 elapsed 设回扫线、把保存的 ticking/drill/container 状态
  与校验恢复到目标（与目标实际有没有该组件核对，不一致整档拒绝；容器放不下也拒绝）。没有 `BUIL` 的
  地块若 `under_construction` 为 true 就拒绝（“is under construction, and the save has no build for
  it”），为 false 才是普通地块。读回的世界里，`sys_building` 地块的扫线会继续走，扫完时换成目标
  并发出 `build.completed`。
* 掉落物用 `adopt` 原样放回，不再合并：堆的大小和位置与存档一致。
* 已销毁但还没被 tick 扫掉的掉落物**不写进存档**（只写 `alive()` 的），否则它会在读档时复活。
* 镜像计数在全部地块放好之后用 `MineLayer::recount_mirrored()` 重新统计：放置时按层 RNG 掷的骰子不是存档里的那个。
* `RSCH` 在 **RSCH chunk 存在** 时才应用（版本必须是 1）：没有它的旧存档按“什么都没研究”读，节点表由本次构建的内容数据重建；
  有它但读不完整则整档拒绝。
* `TUTS` 记录与当前内容的教程程序匹配：按 id 恢复、结构变化/被删时按上面的规则清零或跳过并写 `report.warnings`，畸形整档拒绝。

**保存了**：会话、世界/层的种子与形状、层的编号、全部地块与容器、掉落物、进行中的建造、建筑解锁、已研究的科技节点、
任务方块的任务进度（TASK）、教程进度（TUTS：当前教程 id 与当前教程的锁存/计时/elapsed，以及该任务方块已设置的 dump_position 变量——这些变量供描述插值与 container 的 target 选块使用；container 的 add 观察记忆不存档）、世界时钟、镜头位置与缩放。

**没有保存**：钻头的 RNG 流（读档后按内容 id/锚点重新播种，之后的产出序列不保证逐位相同）、界面状态
（选中的地块、双击计时、拖在指针上的掉落物、建造栏是否打开）、内容包/模组的加载列表本身（存档只记内容的
**名字**，读档用的是当前进程加载的那一套；名字对不上就拒绝，而不是退回本次构建里 id 相同的别的东西）、教程程序（来自当前内容的 `LayerRules`，读档时按层规则重新匹配；层规则删了或改了教程时，TUTS 按 id 恢复、清零或跳过并警告）。

### 入口与按键

* **F7 保存、F8 读取**。文件默认是当前工作目录的 `save.t2dsave`，路径用 `--save <path>` 指定；没写扩展名时由
  `t2d::save::with_extension` 补上。F8 读的就是 F7 写的那个文件。
* `--load <path>` 在启动时直接读档并进入世界视图（跳过开始/会话界面）；失败时回到开始界面并报错。写哪个文件由
  `save_file_path()` 决定：`--save` > 本局槽位（active，见下面“菜单里的存档”）> `--load` > 默认 `save.t2dsave`——
  读档后按 F7 是把这座矿存回它来的那个文件，不是另起一个名字。
* **自动存档**：在世界视图里每 5 分钟自动存一次（`--autosave-seconds <秒>` 改周期，0 关闭）；只算世界视图里的时间，
  F7、每次成功存档、读档与进入世界都会重新计时。成功与手动保存一样在状态行显示，失败走 `world.save.failed`。
* **退出即存**：点窗口的叉或 quit 时，只要世界里还有层（开始界面没有）就存一次——会话/内容界面也会存，因为矿还在内存里；
  存档在释放渲染资源之前完成，失败只 warn、不阻止退出。
* **headless 默认不写**：自动存档与退出存档只在显式给了 `--save` 或 `--load` 时才写（截图/脚本不该覆盖玩家的存档）；
  窗口模式始终写。手动 F7 不受限制。
* 世界视图底部提示行有 `F7 SAVE F8 LOAD`；状态行用 `world.save.ok` / `world.save.failed` / `world.save.no_layer`、
  `world.load.ok` / `world.load.failed` / `world.load.no_file` 文案（`assets/text/ui.ecfg`，三种语言）。
* 读档失败**不会动当前正在玩的矿**：`load_game_save` 先完整读、完整校验，全部成功才替换世界；也正因如此，
  替换时先 `building_.clear()`（旧地块还活着）、丢掉指针上拖着的掉落物，再换世界、恢复会话/解锁/时钟/镜头，
  重建建造栏并清掉选中与双击。
* 模型层测试：`tile2d/games/mine/tests/test_game_save.cpp`（9 例 / 152 断言）；容器本身在
  `tile2d/tests/test_save.cpp`（11 例 / 158 断言）。

### 菜单里的存档（槽位）

开始菜单的 **Start Game** 是一个子菜单：**New Game** / **Load Autosave** / **Save List** / **Back**。它把存档组织成
**槽位**（`mine/save_library.h`）：

    saves/<名称>/auto.t2dsave

* 存档根目录是**当前工作目录下的 saves/**（app 用 `current_path()/saves` 构造 `SaveLibrary`，测试用临时目录）。
* 每个槽位是一个目录，目录名就是玩家输入的名字；里面固定一个 `auto.t2dsave`——**最近一次自动存档**，不存历史。
* **名称规则**（`save_name_error_id`，失败返回 locale id）：非空、合法 UTF-8、最多 48 个字符且最多 128 字节；不允许
  `/ \ : * ? " < > |` 与控制字符（tab 除外：它是名字的一个字符，见下）；不允许前后空格、结尾点、`.` / `..`、Windows 保留名
  CON/PRN/AUX/NUL/COM1..9/LPT1..9（大小写不敏感，比较首个点前的部分，所以 `con.txt` 也拒绝）；CJK 合法；已存在目录算重名。
* **New Game**：输入名称（CJK、四字节 emoji、退格、Delete、Left/Right/Home/End；**Up/Down 在 Input / Create / Back 之间
  环走焦点**；**Tab 在输入框有焦点时插入一个制表符**，Create/Back 焦点下不插入；模型里存真实的 tab，输入框画成空隙；其它
  C0 控制字符、换行与 DEL 仍拒绝）；Enter 在输入框或 Create 上都创建，Back/Esc 返回。创建成功后以该槽位的 `auto.t2dsave`
  为 active 路径，进入世界并立刻写一份初始自动存档。
* **Load Autosave**：取所有槽位里 mtime 最新的 `auto.t2dsave`（空槽不参与）；没有时状态行显示 `save.load_autosave.none`。
* **Esc 离开矿场**：世界视图里按 Esc **先存档一次**（有层时；失败只在开始界面的状态行报错，不阻止离开），然后回到这个
  存档子菜单——不再经过会话屏。
* **窗口平台与输入法（fcitx5）**：默认 `WindowPlatform::Auto`（Linux 上 Wayland 优先）。GLFW 的 Wayland 后端没有
  text-input，所以 Ore 自己在窗口层接了 `zwp_text_input_v3`：名称框聚焦时 enable，commit 的文本进 `InputState::add_text`，
  preedit 单独给界面显示（见 `src/platform/wayland_text_input.h`）；compositor 不支持时只是 no-op。`--platform x11` 仍可
  兜底，X11 的输入法走 GLFW 的 XIM/char callback。
* **Save List**：每个槽位一行；有自动存档的槽位可以展开出"最近的自动存档"子行。上/下移动，Right 或 Enter 在头行
  展开/收起，Left 折叠，子行 Enter 读取，Esc 回子菜单；空列表显示 `save.list.empty`。
* **active 路径与覆盖**：New Game / Load Autosave / Save List 读取成功都把该槽位的 `auto.t2dsave` 记为 active；
  `save_file_path()` 的优先级是 `--save` > active > `--load` > 默认 `save.t2dsave`，所以 F7/F8、自动存档与退出存档都写同
  一个文件。Host/Join 开始新会话时清掉 active。
* 这三个模型在 `games/mine/tests/test_text_input.cpp`（7/81）、`test_save_library.cpp`（8/92）、
  `test_save_list.cpp`（8/66）。

### 科技树与研究

内容条目可以用 `research::` 声明自己是科技树的一个节点（`docs/GAME_DESIGN.md` §1.50）：

    research::
        cost:["stone",20]      # 研究消耗：从**选中的仓库**里扣，和建造价一样
        parent:["a","b"]       # 前置节点名，可以多个；根节点不写
        is_root:true           # 根节点：一开始就可见
        tree:"intro"           # 分类；界面左侧按它分组
        min_layer:1            # 最小第几层允许研究（engine 层号，0 表示任意层）

* 节点名就是**内容名**，一个构建里必须唯一；`parent` 必须存在，根节点不能有 parent，非根至少一个，不能成环。
* 树的位置**由程序算**：`column = depth`（根为 0），同列的节点按出现顺序排行；界面用 `kResearchColumnStep` /
  `kResearchRowStep` 乘自己的节点尺寸，视图由 WASD 平移。
* 可见性：根、已研究、或任一 parent 已研究的节点才显示；连线只画两端都可见的 parent→child。
* 研究条件：可见、未研究、所有 parent 已研究、`world_.layer().index() >= min_layer`；成功后记入 `ResearchState`（`RSCH` 随存档保存；教程 `op:"research"` 检测器直接读它——`research_researched` 只查注册表与 `RSCH`，不需要 `ResearchTree` 已构建；研究状态不写入 `TUTS`，`TUTS` 仍版本 2 无新字段；读档后 research 叶在下次世界界面 tick 按当前 `RSCH` 求值，`TUTS` 已恢复其锁存位则不再探针），
  同一内容在 `BuildingUnlocks` 里解锁（石头仓库研究后进建造栏），并立刻 `save_game()` 一次。
* 状态写进 `RSCH` chunk；没有这一块的旧存档读成“什么都没研究”。界面入口是建造侧边栏的 **TECH** 按钮：左侧分类、
  右侧节点图、鼠标点分类/节点/RESEARCH，键盘 Up/Down 选节点、Left/Right 切分类、Enter 研究、Esc 返回。
## header-only 的取舍

这个模块**只有头文件**（`include/t2d/save/archive.h`），CMake 里是一个 `INTERFACE` target（`t2d::save`）：

* **好处**：引擎的公开接口面（`engine.api`）不因为一个只有游戏用的格式而扩大；游戏把实现直接编进自己的
  程序或代码表（mixin/模组都用同一个头），launcher 不需要为它加任何东西；任何游戏只要 include 这个头就能用。
* **代价**：每个游戏拿到自己的一份 inline 函数（几 KiB 代码），没有一处共享的 "存档助手" 可以修一次全体受益——
  升级时各游戏重新编译自己的那份；格式本身由 `format version` 兜底。

对一个"方便多个游戏复用"的格式，这个取舍是故意的：**格式在框架里，数据在游戏里，ABI 面不扩大**。
