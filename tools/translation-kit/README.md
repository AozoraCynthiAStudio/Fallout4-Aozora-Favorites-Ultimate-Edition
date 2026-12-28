# Aozora Favorites Ultimate Edition · Translation Kit
## 1.1.0

Copy AozoraFavorites_en.txt to translated.txt. Keep the original template intact.
复制 AozoraFavorites_en.txt，另存为 translated.txt，保留原模板供校验。

Translate only the text after the single tab. Keep all 63 keys, one per line. Key-Reference.csv shows the English, Simplified Chinese and UI context for each key.
只翻译每行制表符后的文字，保留全部 63 个键，每行一条。Key-Reference.csv 提供中英对照和显示位置。

Save as UTF-8 or UTF-16 LE with BOM. Run these commands from the extracted kit folder using Node.js 22.2 or later.
源文件可保存为 UTF-8 或带 BOM 的 UTF-16 LE。在解压后的工具包目录使用 Node.js 22.2 或更高版本运行以下命令。

    node check.cjs en translated.txt
    node check.cjs en translated.txt "My Translation.zip"

The first command validates the file. The second creates an MO2 patch. Existing ZIP files are never overwritten.
第一条命令校验译文，第二条生成 MO2 覆盖包。已有同名 ZIP 时会停止。

Use the game language suffix as the first argument. Read Language-Guide.md before using a suffix other than en.
第一个参数是游戏语言后缀。使用 en 以外的后缀前，请阅读 Language-Guide.md。

Install the English main file first. Let one translation win conflicts. Restart the game and check MCM, category tabs, a long item name, the footer and Pip-Boy HUD messages.
先安装英文本体，只启用一个翻译包并让它覆盖本体。重启游戏后检查 MCM、分类栏、长物品名、底部操作提示和哔哔小子 HUD 通知。

This kit is for translators. Players only need the main file and their preferred translation.
此工具包供译者使用。玩家只需要本体和所选语言的覆盖包。
