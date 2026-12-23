# 土豆兄弟 Android ARM64 运行说明

插件面向 Windows x64 版《土豆兄弟》1.2.0.6。APK 和插件包均不附带游戏资源。请使用自己电脑上的原版 `Brotato.pck`，保留文件名。

## 在手机上运行

1. 使用支持 ABI 8 和原生游戏画面的 Android ARM64 版 Ocha。已安装兼容宿主时可直接使用。
2. 在 Ocha 中安装并启用完整的 `dist/engines/brotato.zip`。如果旧版 Godot 插件优先识别了 PCK，将土豆兄弟插件移到它之前。
3. 导入 `Brotato.pck`，启动“土豆兄弟”。菜单直接点按，战斗中从屏幕左下方拖动实现八方向移动，松手停止。系统返回键对应 Esc。

每个容器独立保存进度，存档在容器的 `brotato/user/`。尚未验证完整通关和其他游戏版本。插件不支持 Steam 服务、云存档和创意工坊。

## 加载时机

插件 ZIP 内含入口 `brotato.so`、两个 ARM64 运行库和 Godot 许可文件。安装、预览和导入只需入口模块。宿主按容器的启用列表选择插件，发出启动事件并提供画面后，入口模块才调用 `ocha_lib_open` 加载插件目录中的 `libgodo3_android.so`。它的 `$ORIGIN` 搜索路径指向同目录的 `libbrotato_deps.so`。

暂停时保留会话并暂停音频，恢复时沿用原存档和场景。停止时释放场景、音频和 EGL 对象，关闭动态库。一个进程同时只运行一个土豆兄弟会话。插件复用 Ocha 的画面和输入接口，无需专用 Activity 或额外进程。

## 重编译范围

原版程序的四个函数经 IDA Pro 9.3 和 Hex-Rays x64 导出为 C。工具按 EXE 的 SHA-256 和每份导出的内容校验版本，匹配后转换调用约定和整数类型，用 NDK Clang 编译进 `libbrotato_deps.so`。

| C 导出 | Windows EXE 的 RVA | Android 接口 |
| --- | --- | --- |
| bt_ticks | 0x7DC0 | brotato_ticks_usec |
| bt_delay | 0xB930 | brotato_delay_usec |
| bt_get8 | 0x1C1E0D0 | brotato_get8 |
| bt_read | 0x1C2FB70 | brotato_read |

[依赖库](native/deps.c) 将 Windows 的计时与等待调用转接到 `clock_gettime` 和 `nanosleep`，提供内存复制、日志及两项资源包接口。启动时 `brotato_mount_pack` 只读映射主 PCK，`brotato_pack_data` 供各文件视图共享映射。每个视图单独维护读取位置。映射不可用时仍可通过引擎文件接口读取。

脚本和场景由 `libgodo3_android.so` 直接从原版 PCK 加载。它基于 [Godot 3.7-dev1](https://github.com/godotengine/godot/tree/a117d512b) 构建，通过[原生接口](native/runtime.cpp)接收宿主的绘制、输入和生命周期事件。游戏使用自身的 LocalPlatform。

## 在 Windows 上复现

准备 Python、JDK、Android SDK 和 NDK，设置 `JAVA_HOME` 和 `ANDROID_HOME`。首次构建会下载固定版本的 Godot 源码。只构建本插件时，在仓库根目录运行以下命令。

```powershell
python -m pip install --target build/brotato/vendor SCons==4.9.1
python -B tools/build.py --plugin brotato
```

没有本地导出缓存时，构建脚本会使用可移植 C 实现。可选的导出参数见 `python -B tools/brotato_runtime.py --help`。脚本会校验 EXE 和导出内容，将缓存保存在 `build/brotato/exports/`。

构建后可运行 `python -B tests/brotato.py` 检查 PCK 识别、插件包和运行库链接。加上 `--apk dist/Ocha.apk` 可检查宿主是否误打包了插件运行库。`--require-ida` 校验构建方式，`--device` 使用 ADB 在真机测试依赖库的计时和读取边界。完整会话测试入口为 `tests/brotato_device.dart`，需使用临时包名，并在测试应用的 files 目录放入插件 ZIP 和原版 PCK。
