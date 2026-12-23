# FEX 直通运行路径

Android 端只发布 `pvz.zip`，内含 `pvz.so`、清单和第三方许可。插件使用静态链接的 FEXCore 2611.1，无需额外的 Linux 根文件系统或 Wine。

## 加载与绘制

- `image.hpp` 只在加载时读取 PE32 的 x86 节区、入口、资源与导入表。主程序需要可用的固定基址，不支持 TLS 目录、延迟导入和 CLR。可以直接加载 OCHA386 映像。遇到未覆盖的调用时，日志记录实际缺少的入口。
- `tools/pvz_fex.py` 调整 FEX 的 x86 前端、IR 和 ARM64 后端。同步调用转入 C++ 垫片，交帧和等待通过 `OchaYield` 返回事件循环。Win32 线程共用一个宿主线程，按等待、消息和交帧事件协作调度，分别保存 CPU 状态、栈和 TLS。
- 普通 Win32 DLL 的受支持接口由内置表解析。英文试玩版仍需同目录的 `DynamicContentLib.dll` 和 `XLayout.dll`，由 FEX 以 x86 模块执行。保留启动器的校验、挂起创建、恢复和退出流程。只有在本次会话中由启动器写入指定存档路径的 `popcapgame1.exe` 可以作为子进程运行。父子使用各自的 FEX 上下文和堆，在让出执行权时切换固定基址映像。这会产生内存复制开销。
- DirectDraw 主表面为 800 × 600。软件绘制上传主表面，D3D7 则按原顺序录制绘制命令，在主表面 Blt 或 Flip 时交给 GLES。两种路径均等比居中。GDI42 和 GDI32 共用 FreeType 字形缓存，按字符和字号缓存覆盖率，每次绘制仍使用当前颜色与裁剪区。触控、键盘、窗口回调按窗口句柄分派。
- 每个程序有 192 MiB 的 x86 堆。只读文件优先从容器存档读取，再查找安装数据，写入目标限定在容器存档。注册表只在会话内保留。BASS 和 DirectSound 暂无声音输出。WinINet 和套接字接口按离线状态处理。
- 仅用于可信游戏。FEX 在宿主进程内执行，路径检查不能提供进程隔离。更多实测结果见[游戏说明](../README.md)。

## 泳池场景调试

以下环境变量要在启动测试进程前设置，默认均关闭。可以逐一启用，比较同一存档下的画面和帧间隔。

- `OCHA_PVZ_X87_80=1` 恢复 FEX 的 80 位 x87 运算。默认走 ARM64 双精度路径，减少水面和精灵变换中的软件浮点调用。
- `OCHA_PVZ_FORCE_READBACK=1` 强制执行渲染目标读回。默认仅对已识别的只读 Lock 后立即对同一表面 Unlock 的指令序列跳过读回。未识别的调用和实际读取像素的锁仍走原路径。停止时 `fex.log` 中的 `present_fences` 统计跳过的同步锁，`readbacks` 统计请求读回的次数。

## 构建与验证

Windows 构建需要 Python 3.12 或更高版本、Android NDK 28.2.13676358、SDK CMake 3.22.1、Clang、LLD 和 Windows SDK。首次构建下载并校验固定版本源码。缓存齐全后也可使用 `python -B tools/pvz_fex.py --offline`。

```powershell
python -B tools/build.py --plugin pvz
python -B tests/pvz_fex.py --device
```

设备测试从发布包提取插件，用同一份自制 x86 程序依次测试预转换映像和原始 PE32。通过 Android ImageReader 读回 EGL 像素，覆盖 DirectDraw、2048 个 D3D7 四边形、索引三角扇和纹理寻址切换。同一帧先发出同步锁，再实际读取像素，检查两条路径各执行一次。测试还验证线程局部存储、错误码、十万次调用、暂停恢复、触控和存档。测试结束后清理临时目录。

`tests/pvz_fex_device.dart` 是一次性 Android 测试应用入口。其私有目录需要 `files/pvz.zip` 以及 `files/game.zip`（可信的 Windows 游戏）或 `files/fex-test.zip`（自制测试程序）。真实样本默认运行 60 秒，可通过 `--dart-define=PVZ_TEST_SECONDS=90` 调整测试时长。查看 `files/fex-results` 和容器里的 `fex.log`。日志中的 OPEN 表示已打开纹理，确认实际绘制还要检查帧输出。

`tools/pvz_image.py` 是可选的离线转换工具。它会严格拒绝含未知静态导入的映像。直接导入游戏 ZIP 无需执行该工具。

## 字体许可

Portions of this software are copyright © 2024 The FreeType Project (www.freetype.org). All rights reserved. 许可全文随插件提供，路径为 `assets/licenses/External/freetype/LICENSE`。
