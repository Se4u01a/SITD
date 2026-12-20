set_xmakever("3.0.8")
set_languages("c++23")
set_defaultplat("windows")
set_defaultarchs("x64")
set_allowedplats("windows")
set_allowedarchs("x64")
set_defaultmode("releasedbg")
add_rules("mode.debug", "mode.releasedbg", "mode.release")
add_rules("plugin.compile_commands.autoupdate", {outputdir = ".vscode"})
set_policy("package.requires_lock", true)

option("commonlib")
    set_default(os.getenv("SITD_COMMONLIB") or os.getenv("SOF9_COMMONLIB") or os.getenv("CommonLibSSE-NG") or "D:/projects/CommonLibSSE-NG")
    set_description("CommonLibSSE-NG source checkout")
option_end()

includes(get_config("commonlib"))
set_project("ShadowsInTheDarkness")
set_version("0.1.0")
set_config("skyrim_se", true)
set_config("skyrim_ae", true)
set_config("skyrim_vr", false)

target("ShadowsInTheDarkness")
    add_rules("commonlibsse-ng.plugin", {
        name = "ShadowsInTheDarkness",
        author = "Sequoia",
        description = "PoE2-style open stealth with enemy detection circles, alert cones, and extensible ambush system built on SOF9"
    })
    add_includedirs("src", "include")
    set_pcxxheader("src/PCH.h")
    add_files("src/*.cpp", "src/domain/*.cpp")
    if #os.files("src/engine/*.cpp") > 0 then
        add_files("src/engine/*.cpp")
    end
    add_headerfiles("include/*.h", "src/*.h", "src/domain/*.h")
    if #os.files("src/engine/*.h") > 0 then
        add_headerfiles("src/engine/*.h")
    end
    add_cxxflags("/utf-8", "/Zc:preprocessor", "/W4", "/WX", {tools = "cl"})
    on_load(function (target)
        target:add("files", path.join(target:autogendir(), "commonlib-plugin.rc"), {always_added = true})
        target:add("files", path.join(target:autogendir(), "commonlibsse-ng-plugin.cpp"), {always_added = true})
    end)

target("ShadowsInTheDarkness.Tests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src", "include")
    add_files("src/domain/*.cpp", "tests/*.cpp")
    add_headerfiles("src/domain/*.h", "include/ShadowsInTheDarknessAPI.h")
    add_cxxflags("/utf-8", "/Zc:preprocessor", "/W4", "/WX", {tools = "cl"})

-- Standalone SDK header verification (zero CommonLibSSE / internal src dependencies).
target("ShadowsInTheDarkness.SDKCheck")
    set_kind("object")
    set_default(false)
    add_includedirs("include")
    add_files("examples/NativeConsumer.cpp")
    add_headerfiles("include/ShadowsInTheDarknessAPI.h", "include/SOF9API.h")
    add_cxxflags("/utf-8", "/Zc:preprocessor", "/W4", "/WX", {tools = "cl"})
