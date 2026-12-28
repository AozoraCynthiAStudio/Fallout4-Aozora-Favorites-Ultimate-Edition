# 本地化 · Localization

英文本体内含侧栏和哔哔小子盾牌两个 SWF，翻译时只需修改语言文件。<br>
The main file includes two SWFs for the sidebar and Pip-Boy shields, and translators only need to edit the language file.

1. 解压 **Translation Kit**，复制 `AozoraFavorites_en.txt` 为 `translated.txt`，保留原模板供校验。<br>
   Extract the **Translation Kit** and copy `AozoraFavorites_en.txt` to `translated.txt`, keeping the original template for validation.
2. 参照 `Key-Reference.csv` 翻译 63 个键的值，保留键名和每行的单个制表符。<br>
   Use `Key-Reference.csv` to translate all 63 values, keeping each key and its single tab intact.
3. 保存为 UTF-8 或带 BOM 的 UTF-16 LE，在工具包目录用 Node.js 22.2 或更高版本运行以下命令。<br>
   Save as UTF-8 or UTF-16 LE with BOM and run these commands in the kit folder using Node.js 22.2 or newer.

```sh
node check.cjs en translated.txt
node check.cjs en translated.txt "My Translation.zip"
```

第一个参数对应游戏的 `sLanguage`，英文环境下的简中补丁使用 `en`。<br>
The first argument matches the game’s `sLanguage` setting, so a Simplified Chinese patch for an English installation uses `en`.

HUD 提示直接读取 `_en.txt`，其他语言环境需要同时提供英文后缀和目标语言后缀的同一份译文。<br>
HUD notifications read `_en.txt` directly, so other language settings need the same translation under both the English and target language suffixes.

例如，使用 `de` 会生成 `_en.txt` 和 `_de.txt`，具体文件名见工具包里的 `Language-Guide.md`。<br>
For example, `de` generates both `_en.txt` and `_de.txt`, as detailed in the kit’s `Language-Guide.md`.

只启用一份翻译覆盖包，重启游戏后检查 MCM、分类标签、底部按键提示和哔哔小子通知。<br>
Enable one translation patch after the main file, restart the game and check MCM, tabs, button hints and Pip-Boy notifications.
