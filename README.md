# 猫咪存储 · CatStorage

**Stec · v0.5.1 · Mewgenics 非官方家园模组**

家里住不下了，又舍不得送走哪只猫？把暂时不上场的猫存起来，需要时再接回家。召回使用原来的猫咪编号，不生成替代猫。模组会记录冷冻日期，在解冻时尝试补偿这段时间的年龄增长。

![猫咪存储预览](mod/preview.png)

## 安装与第一次使用

适配目标：Windows x64、Steam 正式版 **Build 25143593**。需要 [Mewjector](https://github.com/githubuser508/mewjector) API v3 和开启 DLL 支持的 [Mewtator](https://github.com/dancomstock/mewtator)。其他版本未确认兼容，游戏更新后请先核实版本。

1. 退出游戏，备份游戏存档和已有的 `Mewtator/CatStorage/`。升级用户先停用旧版，包括游戏根目录 `mods/` 中的直装版，不要同时加载两份。
2. 从本仓库 **Releases** 下载 `CatStorage-0.5.1.zip`，不要下载 GitHub 自动生成的 Source code。
3. 解压到游戏目录的 `Mewtator/mods/`，确认路径为 `Mewtator/mods/CatStorage/description.json`，不要多套一层文件夹。
4. 在管理器中启用「猫咪存储」，通过管理器启动游戏。进入家园，点击冰箱图标打开双栏面板。
5. 左栏勾选家园猫并冷冻，右栏勾选已存储的猫并解冻。支持搜索、批量选择、按属性排序和右键查看资料。首次使用建议先用一只猫试存、召回并重读确认。

## 存档与卸载

**存储箱不是独立存档。** 猫咪档案仍在游戏存档里，模组另按 Steam 账号和档位记录编号、位置及日期。备份、迁移或恢复时，请让游戏存档与台账来自同一时间点。

| 游戏目录下的路径 | 用途 |
| --- | --- |
| `Mewtator/mods/CatStorage/` | 模组程序，升级时替换 |
| `Mewtator/CatStorage/` | 玩家数据，不要随程序一起删除或上传 |

卸载前先解冻全部猫咪，保存并重进确认，再退出游戏、停用模组。若批量操作中断或数量异常，请停止操作，保留恢复文件和备份，不要直接清空数据目录。

反馈问题时请提供游戏 Build、模组版本、复现步骤和脱敏日志。不要公开上传完整存档或 Steam ID。

## 从源码构建

在 Windows x64 上使用 PowerShell 与 Zig 0.13.0。将 Zig 加入 PATH，另行取得 Mewjector API v3 的 `mewjector.h`，放入仓库根目录的 `vendor/`。构建脚本核对的 SHA-256 为 `2181E1D7A3AF82C4369D77A9FCED63304D421D422D5FBCF807AF167CA3B668E4`。若上游更新导致摘要不同，请先核对接口，不要直接跳过检查。

```powershell
# 仅编译主库
.\build.ps1
# 另行提供 64 位 SQLite 动态库，生成可安装的 ZIP（本地构建使用 SQLite 3.50.4）
.\build.ps1 -SQLite 'C:\deps\sqlite3.dll'
```

可用 `-Header` 和 `-Zig` 指定依赖路径。输出位于 `build/`。自绘图标已生成，普通编译无需 Python；修改图标时在 `src/` 下使用安装了 Pillow 的 Python 运行 `art.py`。

源码入口为 [CatStorage.c](src/CatStorage.c)，[session.h](src/session.h) 处理档位和家园状态，[batch.h](src/batch.h) 管理批量提交与恢复，[cryo_ui.h](src/cryo_ui.h) 绘制面板。

## 许可与依赖

Stec 的原创部分采用 [MIT 许可证](LICENSE)。Mewgenics 及其游戏资源归相应权利人所有，不随源码提供。Mewjector、Mewtator 和 [SQLite](https://sqlite.org/copyright.html) 不属于本项目的 MIT 授权范围；请分别遵守上游条款。源码包不含第三方头文件、动态库、游戏文件或玩家数据。
