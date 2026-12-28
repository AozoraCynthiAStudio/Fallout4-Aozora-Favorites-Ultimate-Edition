# Language and file guide · 语言与文件名

Choose the suffix by the game setting sLanguage. For a Chinese translation running on an English installation, use en.
按游戏的 sLanguage 选择后缀。英文游戏环境加载中文翻译时使用 en。

| Game setting | Files under Interface/Translations |
| --- | --- |
| en | AozoraFavorites_en.txt |
| de | AozoraFavorites_en.txt + AozoraFavorites_de.txt |
| fr | AozoraFavorites_en.txt + AozoraFavorites_fr.txt |
| ru | AozoraFavorites_en.txt + AozoraFavorites_ru.txt |

The DLL reads _en.txt directly for HUD messages. For a different game language the tool writes the same translation under both names so the game UI and the HUD can share it. These additional language environments need in-game testing.
DLL 直接读取 _en.txt 显示 HUD 通知。使用其他游戏语言时，工具会把同一译文写入两个文件，分别供游戏界面和 HUD 读取。其他语言环境需要实机验证。

For manual packaging, use UTF-16 LE with BOM, a single tab per row and a final newline. Put Interface at the ZIP root. A language patch needs no ESP, SWF, DLL, scripts or settings.
手工打包请用带 BOM 的 UTF-16 LE，每行只用一个制表符，最后一行也要换行。ZIP 根目录直接放 Interface，不要附带 ESP、SWF、DLL、脚本或设置。

Keep category names and button hints short. Preserve the literal | in the suffix help. Test with a font that covers your language. Shield icons and actual key labels are separate from the translated text.
分类和按钮提示尽量简短。后缀帮助中的竖线 | 请保留。使用覆盖目标语言的字体测试。盾牌图标和实际键帽独立于译文。

The English display name is Aozora Favorites Ultimate Edition. Keep AozoraFavorites intact in filenames, MCM identifiers and paths. The Chinese source filename _cn.txt is for editing only.
英文显示名为 Aozora Favorites Ultimate Edition。文件名、MCM 标识和路径中的 AozoraFavorites 不加空格。中文源文件后缀 _cn.txt 仅用于编辑。
