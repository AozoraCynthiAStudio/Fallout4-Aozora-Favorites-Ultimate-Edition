# 1.1.0  核心重构与性能提升 · Core rewrite and performance improvements

## 升级前必读 · Before upgrading

- 1.1.0 采用新的收藏记录格式，可以继续使用原角色，但不会导入 1.0.x 或 1.1.0 Test 1–11 的青空收藏、键位和使用次数。<br>
  You can keep your character, but the new 1.1.0 save format does not import Aozora favorites, bindings or usage counts from 1.0.x or 1.1.0 Tests 1–11.
- 请先备份存档和同名的 .f4se 文件，升级后重新收藏并分配快捷键。<br>
  Back up each save and its matching .f4se file, then rebuild your favorites and hotkeys after upgrading.

## 核心重构与性能 · Core rewrite and performance

- 重写收藏管理、装备识别和哔哔小子交互逻辑，保留原有侧边栏布局。<br>
  Rewrote favorites management, equipment matching and Pip-Boy controls while keeping the familiar sidebar layout.
- 优化收藏查找和菜单刷新，本轮实机测试中菜单响应速度大幅提升，连续切换物品更加流畅。<br>
  Optimized favorite lookups and menu refreshes, making the menu feel much more responsive and item selection smoother in playtesting.
- 动态图标优先使用缓存，生成完成后只更新对应行，减少整表重绘。<br>
  Dynamic icons reuse cached artwork and update individual rows as rendering finishes, reducing full list redraws.

## 收藏与装备 · Favorites and equipment

- 每份存档独立保存收藏、快捷键、分组信息和使用次数。<br>
  Each save tracks its own favorites, hotkeys, groups and usage counts.
- 改进同型号武器、不同改件、传奇装备和堆叠物品的识别，无法确认目标时会给出提示。<br>
  Improved matching for weapons of the same model, different attachments, legendary gear and stacked items, with a warning when the target is ambiguous.
- 改进工作台对单件武器的跟踪，能确认原武器时会尝试保留收藏和快捷键。<br>
  Improved workbench tracking to preserve favorites and hotkeys when the original weapon can be identified reliably.
- 从一组相同武器中改造一把后，原组保留绑定，新武器可单独收藏。<br>
  When one weapon is modified out of a group, the original group keeps its binding and the new weapon can be favorited separately.
- 物品用完或装备离开背包时，收藏行变灰并保留键位，补货或取回匹配装备后恢复可用。<br>
  Depleted items and stored gear keep their hotkeys on dimmed rows and become usable again when restocked or retrieved.

## 哔哔小子与输入 · Pip-Boy and input

- 现在可以在哔哔小子物品页直接按 1–9、0、- 或 = 完成收藏和绑定。<br>
  You can now favorite and bind an item directly in your Pip-Boy with 1–9, 0, - or =.
- 新增星盾、数字盾和符号盾，区分未绑键的收藏与已分配快捷键的物品。<br>
  Added star, number and symbol shields to distinguish unbound favorites from items with assigned hotkeys.
- 在侧栏重复按已绑定的快捷键可以只解绑，灰色条目也支持解绑或移除。<br>
  Press an assigned key again in the sidebar to unbind it without removing the favorite, even on dimmed rows.
- 改善手柄左摇杆连续导航，并减少青空快捷键与 Ctrl、Shift 组合键的冲突。<br>
  Improved continuous left-stick navigation and reduced conflicts with Ctrl and Shift shortcuts.

## 界面兼容与本地化 · UI compatibility and localization

- 新增 Fusion HUD 图库、动态武器剪影和辅助品分类图标支持，无需安装 FIS。<br>
  Added Fusion HUD catalog icons, dynamic weapon silhouettes and Aid category icons without requiring FIS.
- 保留 FallUI、FIS 和内置图标支持，默认自动选择图标来源。<br>
  Retained support for FallUI, FIS and built-in icons with automatic icon selection by default.
- 修复 Fusion HUD 背包中盾牌重复、闪动、异常变白和选中后难以辨认的问题。<br>
  Fixed duplicate, flickering and unexpectedly white shields in Fusion HUD and restored contrast on selected rows.
- 新增 MCM 收藏及快捷键确认提示开关，默认关闭，异常提示仍然显示。<br>
  Added an MCM toggle for favorite and hotkey confirmations, off by default, while keeping warnings visible.
- 更新简体中文补丁，并提供包含 63 个翻译键、中英对照表和校验打包工具的本地化工具包。<br>
  Updated the Simplified Chinese patch and added a translation kit with 63 keys, a bilingual reference and a tool for validating and packaging translations.
