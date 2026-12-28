set_xmakever("3.0.0")

set_version("1.1.0")
set_arch("x64")
set_languages("c++23")
set_warnings("allextra")
set_encodings("utf-8")

add_rules("mode.debug", "mode.releasedbg")

local commonlib_path = os.getenv("COMMONLIBF4_PATH")
if commonlib_path == nil or commonlib_path == "" then
    commonlib_path = "Y:/Games/MODCreation/Workspace/_upstream/commonlibf4-dear-latest"
end

includes(commonlib_path)
set_project("Aozora Favorites Ultimate Edition")

target("AozoraFavoritesSWF", function()
    add_rules("commonlibf4.plugin", {
        name = "AozoraFavoritesSWF",
        description = "Aozora Favorites Ultimate Edition",
        author = "Aozora",
        plugin_template = "commonlibf4-plugin.cpp.in"
    })

    add_files("src/**.cpp")
    add_includedirs("include")
end)

-- Standalone observer, intentionally outside the favorites target's src glob.
target("AozoraStackProbe", function()
    set_default(false)
    add_rules("commonlibf4.plugin", {
        name = "AozoraStackProbe",
        author = "Aozora",
        plugin_template = "commonlibf4-plugin.cpp.in"
    })
    add_files("probe/StackProbe.cpp")
end)
