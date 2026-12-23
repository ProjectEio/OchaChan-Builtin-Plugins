# SRPG Studio

0.9.0 在插件自己的 Duktape 堆里执行原工程脚本。已用两个 1.216 编辑器工程验证从标题到局内操作的路径。导入时的可运行标记只表示引擎已完成初始化并绘出首帧，不能证明后续所有分支都能运行。

## 导入和操作

选择包含一个主 `.srpgs` 文件的工程目录。保留原有的 `Script`、`Plugin`、`Graphics`、`UI`、`Material` 目录和工程内使用的文本文件。需要 `Script/executive/executive-scriptcall.js`。允许同名的 `_ver数字.srpgs` 历史版本，插件会核对工程标识和版本号。

方向键移动，Enter 确认，Escape 取消。点击映射为鼠标左键。F5 快存，F9 在新实例里重放输入。脚本发起的中断存档单独保存。每份记录最多两小时或 8192 段连续输入，回放超时保留当前实例。只适用于确定性脚本，无法读取原软件的存档。

## 实际验证

| 原始工程 | 已验证的路径 |
| --- | --- |
| Minesweeper | 查看排行榜并返回，New Game 进入 Easy，移动到可操作的格子，出现 Reveal 和 Flag，快存、关闭菜单、快读，执行 Reveal |
| Reversi | Single Player 显示四个离线选项，进入 Easy，移动到可落子位置，打开 Put，快存、取消、快读、落子，写入中断存档，继续运行 210 个逻辑帧 |

`tests/reference_scenarios.py` 校验检出目录内脚本、工程文件、图片、文本的组合摘要。上面两例不替换原工程的 JS 文件。安卓端使用 AImageReader 对比操作前后所选格子的内部像素。两个带 reference 后缀的脚本调度测试另外使用测试场景管理器。自制的九宫格通关测试位于 `tests/srpgstudio.hpp`。

在已有对应插件构建产物的仓库根目录运行下面的命令。检出目录中需要保留 Git 的原始文件字节。安卓测试在相同命令后追加 `--serial <设备序列号>`。

```powershell
python -B tests/reference_scenarios.py --srpg-projects <Scripts-for-SPRG-Studios检出目录>
```

## 实现范围

- `project.hpp` 按 `Script/info.ini` 的 RuntimeOrder 加载脚本，再按目录顺序加载其余脚本。工程只可读取导入清单中的相对路径资源。文件对象支持查询本游戏存档目录和读取小型 TXT。禁止写入原文件、启动进程、调用系统 COM 或联网。
- `config.hpp` 支持 1.214–1.216 及 1.313–1.316 的部分配置。只有 1.21 系列接入本次地图队伍和事件记录。部分数据库区段靠字段结构定位，未知版本和其他工程布局仍可能无法加载。
- `database.hpp`、`session.hpp` 和 `scene.inc` 接入命令布局、难度、开关、职业、单位、地形、地图双层图块和部分单页事件。回合和落子规则由工程脚本执行。复杂条件、装备和技能、战斗、增援、部分事件指令、图鉴和商店尚不完整。
- `machine.hpp` 与 `image.hpp` 提供固定 640 × 480 画面、60 Hz 更新、矩形、文本、BMP、PNG、JPEG、裁剪、缩放和缓存绘制。文字通过宿主叠加，字体和层级有差异。触屏上另有指针提示。缺少外部运行库时，其素材不会显示。音频接口只维护播放状态，尚无实际出声。
- 未验证两款完整通关。联网模式、原生榜单写回、发行版封装资源和全套动画尚未支持。未实现的地图和指令会在对应路径报错。脚本在导入时执行，请仅导入可信工程。

## 来源

* [黑白棋原始工程](https://github.com/piketrcechillas/Scripts-for-SPRG-Studios/tree/4d052d8f36a8ec1454b87f0c781a7b99267091c0/Reversi/Project1)
* [地图、职业、地形和事件格式参考](https://github.com/xmoezzz/CrySirror/tree/b234056f3b9777c3437fcf8754c36b6d9270124f/crates/crysirror-srpgstudio/src)
* [公开的扫雷工程及脚本](https://github.com/piketrcechillas/Scripts-for-SPRG-Studios/tree/4d052d8f36a8ec1454b87f0c781a7b99267091c0/Minesweeper/Project1)
* [SRPG Chess 工程](https://github.com/Goinza/SRPG-Chess/tree/3cb62e162e1ab5b5e5d48024794dba893d221b1b)
* [工程配置字段参考](https://github.com/xmoezzz/CrySirror/blob/b234056f3b9777c3437fcf8754c36b6d9270124f/crates/crysirror-srpgstudio/src/project.rs)
* [Duktape 2.7.0](https://duktape.org/duktape-2.7.0.tar.xz) 的合并版源文件位于 `vendor/duktape`。MIT 许可随模块打包，执行超时配置位于 `src/interpreter.c`。
