# 青空收藏菜单终极版 · Aozora Favorites Ultimate Edition

**Fallout 4 · v1.1.0**　[下载 / Releases](https://github.com/AozoraCynthiAStudio/Fallout4-Aozora-Favorites-Ultimate-Edition/releases/tag/v1.1.0) · [更新日志 / Changelog](docs/RELEASE_1.1.0.md) · [翻译 / Localization](docs/LOCALIZATION.md)

**收藏可以超过 12 件，把 12 个快捷键留给最常用的装备和补给。**<br>
**Keep more than 12 favorites and save your 12 hotkeys for the gear and supplies you reach for most.**

在哔哔小子里选中一把枪，按 `1` 就能收藏并绑定，回到游戏按 `1` 即可装备。<br>
Select a weapon in your Pip-Boy and press `1` to favorite and bind it in one step, then press `1` in gameplay to equip it.

按 `F` 打开侧边栏，其他没绑键的收藏也随时可用。<br>
Press `F` to open the sidebar and use any favorite, including those without a hotkey.

<p align="center"><img src="docs/images/pipboy-placement.png" width="864" alt="盾牌位置示意，原版与 FallUI 前置，Fusion HUD 后置 / Shield placement in vanilla, FallUI and Fusion HUD"></p>

*标记位置示意图，选中行的盾牌会随物品名反色。*<br>
*The illustration shows how shields follow the highlight color of the selected item name.*

> [!IMPORTANT]
> **从 1.0.x 升级前，请备份同名的 `.fos` 和 `.f4se` 文件，并记下常用键位。**<br>
> **Before upgrading from 1.0.x, back up each save and its matching `.f4se` file and note your hotkeys.**<br>
> 可以沿用原角色，但 1.1.0 不导入 1.0.x 或 1.1.0 Test 1–11 的青空收藏、快捷键和使用次数。<br>
> You can keep your character, but 1.1.0 does not import Aozora favorites, hotkeys or usage counts from 1.0.x or 1.1.0 Tests 1–11.

## 1.1.0 核心重构 · Rebuilt in 1.1.0

侧边栏的布局沿用了 1.0.x，背后的收藏记录、装备识别和哔哔小子操作流程都已重写。<br>
The sidebar keeps its familiar layout, with a rewritten favorites store, equipment matching system and Pip-Boy controls.

**性能与响应**　这次实机测试中，打开菜单和连续浏览收藏明显更流畅。<br>
**Performance**　Opening the menu and moving through favorites felt noticeably smoother in playtesting.

青空通过索引查找收藏，在可见行之间移动时优先只更新焦点，并跳过内容未变的整表刷新。<br>
Aozora looks up favorites by index, updates just the focus when moving between visible rows where possible, and skips redundant list refreshes.

**每份存档独立保存**　收藏、快捷键、分组和使用次数随当前存档保存，换角色或回读旧进度时会载入对应记录。<br>
**Per-save favorites**　Each save keeps its own favorites, hotkeys, groups and usage counts, so switching characters or loading an earlier save restores the matching list.

**装备识别**　同型号的两把枪可以按改件、传奇效果和名称区分，使用前还会核对背包中的实际装备。<br>
**Equipment matching**　Aozora uses attachments, legendary effects and names to distinguish weapons of the same model and checks your inventory before equipping one.

## 看懂哔哔小子里的盾牌 · Reading Pip-Boy shields

物品图标告诉你这是什么，盾牌告诉你是否收藏、绑定了哪个键。<br>
The item icon identifies the item, while the shield shows its favorite status and hotkey.

![青空盾牌示意图，底部展示星盾和全部十二个快捷键 / Shield guide with all twelve hotkeys](docs/images/pipboy-shields.png)

*盾牌字形示意图，底部一行展示全部 13 种标记。*<br>
*The bottom row of the illustration shows all 13 shield designs.*

| 标记 / Marker | 含义 / Meaning |
| --- | --- |
| 星盾 / Star | 已收藏，未占用快捷键。<br>Favorited with no hotkey assigned. |
| 数字盾 / Number | 已绑定对应的 `1–9` 或 `0`。<br>Bound to the matching key from `1–9` or `0`. |
| 符号盾 / Symbol | 已绑定 `-` 或 `=`。<br>Bound to `-` or `=`. |

原版与 FallUI 的常规行优先把盾牌放在名称前，Fusion HUD 的自定义行把它放在名称和数量后。<br>
Standard vanilla and FallUI rows usually show the shield before the name, while Fusion HUD’s custom rows place it after the name and quantity.

看页首示意图中的 `Combat Knife (2)`，括号里的 `2` 表示有两把刀，盾牌里的 `4` 表示按哪个键使用。<br>
In the example at the top, the `(2)` in `Combat Knife (2)` means you have two knives, and the `4` on the shield tells you which key to press.

## 操作速查 · Default controls

| 场景 / Where | 操作 / Input | 效果 / Action |
| --- | --- | --- |
| 游戏中 / Gameplay | `F` | 打开或关闭侧边栏。<br>Toggle the sidebar. |
| 游戏中 / Gameplay | `1–9` `0` `-` `=` | 使用绑定物品或切换装备。<br>Use the bound item or toggle equipment. |
| 哔哔小子物品页 / Pip-Boy inventory | `Q` / 手柄收藏键（默认 RB） / Favorite (RB by default) | 收藏或取消收藏。<br>Add or remove a favorite. |
| 哔哔小子物品页 / Pip-Boy inventory | `1–9` `0` `-` `=` | 一键收藏并绑定，无需先按 Q。<br>Favorite and bind in one step without pressing Q first. |
| 侧栏 / Sidebar | `W` `S` / ↑ ↓ / 左摇杆或十字键上下 / Left stick or D-pad up and down | 选择物品。<br>Select an item. |
| 侧栏 / Sidebar | `A` `D` / ← → / 左摇杆或十字键左右 / Left stick or D-pad left and right | 切换全部、武器、护甲与服装、辅助品。<br>Switch between All, Weapons, Armor and Apparel, and Aid. |
| 侧栏 / Sidebar | `E` / 手柄 A / Gamepad A | 装备、卸下、使用，或查看不可用原因。<br>Equip, unequip, use or check why an item is unavailable. |
| 侧栏 / Sidebar | `Q` / 手柄 X / Gamepad X | 移除收藏和绑定。<br>Remove the favorite and its binding. |
| 侧栏 / Sidebar | `1–9` `0` `-` `=` | 分配快捷键，再按同一个键只解绑。<br>Assign a hotkey or press the same key again to unbind it. |
| 侧栏 / Sidebar | 鼠标滚轮与左键 / Mouse wheel and left click | 滚动列表，点击分类切页或点击物品使用。<br>Scroll the list, click a tab to switch categories or click an item to use it. |

把已用的键位分给另一件物品时，原物品仍留在收藏列表里。<br>
Reassigning a hotkey leaves its previous item in your favorites.

## 背包变化后 · When your inventory changes

- **用完最后一支治疗针**，该行会变灰并保留键位，补充同种物品后即可继续使用。<br>
  **Use your last Stimpak** and its row dims while the hotkey stays assigned, ready for your next Stimpak.
- **把武器放进箱子**，取回匹配的武器后原绑定恢复可用。<br>
  **Store a weapon in a container** and its binding becomes usable again when you retrieve the matching weapon.
- **背包里有多件相似装备**，如果无法确定哪件是原收藏，青空会提示你重新确认，避免误选。<br>
  **Carry several similar items** and Aozora will warn you if it cannot identify the intended one reliably.
- **在工作台改造武器**，能唯一追踪到原来那把单件武器时，青空会尝试保留绑定。<br>
  **Modify a weapon at a workbench** and Aozora will try to preserve the binding if it can uniquely track that individual weapon.
- **从一组相同武器中改造一把**，原组保留绑定，拆出的新武器需要单独收藏。<br>
  **Modify one weapon from a group of identical weapons** and the original group keeps its binding while the modified weapon needs its own favorite.

灰色条目也可以解绑或移除。<br>
You can still unbind or remove a dimmed entry.

## 图标与界面设置 · Icons and customization

在 MCM 中可按名称或使用频率排序、隐藏名称后缀、切换收藏确认提示，并单独设置十字键四个方向打开青空或沿用原版逻辑。<br>
MCM lets you sort by name or frequency of use, hide name suffixes, toggle confirmations, and assign each D-pad direction to Aozora or the original behavior.

菜单时间倍率默认是 `0`（暂停），设为 `0.5` 是半速，`1` 是正常速度。<br>
Menu time defaults to `0` for pause, with `0.5` for half speed and `1` for normal speed.

配色可以跟随 HUD 或使用六种预设，辐射娘可隐藏，显示时会在五组姿势中随机选取一组。<br>
Follow your HUD color or choose from six presets, and hide the mascot or let the menu pick one of five pose sets each time it opens.

<details>
<summary>展开侧栏实机截图 · In-game sidebar gallery</summary>

![绿色 HUD 下的青空侧边栏与辐射娘 / Aozora sidebar and mascot in the green HUD](docs/images/favorites-green-hud.png)

| 绿色与辐射娘 / Green with mascot | 冷白极简 / White without mascot |
| --- | --- |
| ![绿色侧栏 / Green sidebar](docs/images/sidebar-green-en.png) | ![白色侧栏 / White sidebar](docs/images/sidebar-white.png) |

</details>

**物品图标来源**可在 `MCM/Settings/AozoraFavorites.ini` 的 `[General]` 中调整。<br>
Set the **item icon source** under `[General]` in `MCM/Settings/AozoraFavorites.ini`.

| 设置 / Setting | 行为 / Behavior |
| --- | --- |
| `iIconMode=2` | 默认自动选择，优先使用 Fusion HUD，否则尝试 FIS、兼容的 Fusion Framework 和内置图标。<br>Auto by default, preferring Fusion HUD, then FIS, a compatible Fusion Framework build and built-in icons. |
| `iIconMode=1` | 使用青空内置图标。<br>Use Aozora’s built-in icons. |
| `iIconMode=0` | 使用 FIS，缺图时使用内置图标。<br>Use FIS with built-in fallback icons. |

[Fusion HUD](https://www.nexusmods.com/fallout4/mods/112129) 与 [Fusion Framework](https://www.nexusmods.com/fallout4/mods/111399) 可提供图库图标、带改件的武器剪影和辅助品分类图标，无需安装 FIS。<br>
Fusion HUD and Fusion Framework can supply catalog icons, weapon silhouettes with attachments and Aid category icons without FIS.

首次生成剪影时可能短暂显示内置图，完成后会单独替换该行图标。<br>
A built-in icon may appear briefly on first use while the silhouette renders, then only that row’s icon changes.

## 安装与翻译 · Installation and translation

1. 安装与游戏版本匹配的 [F4SE](https://f4se.silverlock.org/) 和 [Address Library](https://www.nexusmods.com/fallout4/mods/47327)，使用 [MCM](https://www.nexusmods.com/fallout4/mods/21497) 调整游戏内设置。<br>
   Install F4SE and Address Library for your game version and use MCM for in-game settings.
2. 停用旧版、测试版和独立盾牌补丁，安装 **EN MO2** 英文完整包。<br>
   Disable previous builds, test packages and standalone shield patches, then install the **EN MO2** main file.
3. 简中用户再安装 **CHS Patch MO2** 并让它覆盖本体的翻译文件，适用于 `sLanguage=en`。<br>
   For Simplified Chinese on `sLanguage=en`, install **CHS Patch MO2** after the main file and let its translation file win conflicts.
4. 通过 F4SE 启动游戏，升级用户请重新收藏物品并另存进度。<br>
   Launch through F4SE and, if upgrading, rebuild your favorites and save in a new slot.

**Translation Kit** 供译者使用，包含 63 个翻译键、中英对照表和校验打包工具。<br>
The **Translation Kit** includes 63 translation keys, a Chinese–English reference and a validator that builds a translation patch.

## 从源码构建 · Building from source

- 在 PowerShell 7 中运行 `tools/bootstrap-flex.ps1`，再分别运行 `tools/build-swf.ps1` 和 `tools/build-marks.ps1` 构建侧栏与哔哔小子标记。<br>
  In PowerShell 7, run `tools/bootstrap-flex.ps1`, then build the sidebar and Pip-Boy markers with `tools/build-swf.ps1` and `tools/build-marks.ps1`.
- 将 `COMMONLIBF4_PATH` 指向 CommonLibF4 源码目录，在 `src/native` 中用 xmake 构建 `AozoraFavoritesSWF`。<br>
  Set `COMMONLIBF4_PATH` to your CommonLibF4 checkout and build `AozoraFavoritesSWF` with xmake from `src/native`.
- 重新生成立绘和剪影 DDS 资源时，使用 `tools/build-skyui-like-assets.ps1` 和 DirectXTex 的 `texconv`。<br>
  To regenerate mascot and silhouette DDS assets, run `tools/build-skyui-like-assets.ps1` with DirectXTex’s `texconv`.

构建完成后，在仓库根目录使用 Python 3 和 Node.js 22.2 或更高版本运行 `python tools/package-release-1.1.0.py`。<br>
After building, run `python tools/package-release-1.1.0.py` from the repository root with Python 3 and Node.js 22.2 or later installed.

脚本在 `package/formal/1.1.0` 中生成并校验英文本体、简中补丁、本地化工具包和 SHA-256 清单。<br>
The script builds and validates the English main file, Simplified Chinese patch, translation kit and SHA-256 manifest in `package/formal/1.1.0`.
