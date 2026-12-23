# 植物大战僵尸融合版 4.2

独立插件 ID 为 `pvzfusion`。目标包为带有 PlantsVsZombiesRH.exe 的 Windows x64 版，Unity 2022.3.62f1c1，IL2CPP 元数据版本 31。

**当前插件可导入原包，尚不能启动关卡。** 0.2.0 加入独立的 FEXCore x64 运行路径。正常浏览和导入时不会执行原包代码。只有在隔离测试中显式加载原生 Unity 和兼容层，才能运行下面的验证。

## Android ARM64 的独立 FEX 构建

在仓库根目录运行。首次构建从固定版本的源码包构建 FEXCore，缓存位于 `build/pvzfusion/fex/`。已有缓存时可设置 `OCHA_OFFLINE=1`。使用 Python 3.12 或更高版本、Android NDK 28.2.13676358 和 SDK CMake 3.22.1。

~~~powershell
python -B tools/build.py --plugin pvzfusion
python -B tests/plugin_isolation.py pvzfusion
~~~

输出为 `dist/engines/pvzfusion.zip`。其中包含 `pvzfusion.so`、清单和第三方许可。原版游戏和 Unity Android 模块均不随插件分发。原 `pvz` 的 PE32 加载器、配置和产物不变。

- `fex/image64.hpp` 映射已校验的 Windows x64 GameAssembly.dll，执行 DIR64 重定位，读取导出表、导入表和 TLS 目录。尚未绑定的 227 个 Windows 导入不能调用。未执行 DllMain、TLS 回调或 IL2CPP 初始化。
- `fex/machine64.hpp` 负责 64 位 FEXCore 会话、Win64 参数寄存器、栈和返回值。当前支持单线程、4 KiB 系统页和四个寄存器参数。内存回调使用单独的跳转入口。FEX 在调用进程中执行，仅允许使用可信的原包。
- `fex/runtime.cpp` 提供六个可以实际转发至原版 DLL 的 IL2CPP 接口，涵盖设置内存回调、分配、释放、字符串长度、数组长度和方法参数数量。调用方必须先校验输入快照的 SHA-256，再在同一线程开启和关闭会话。
- 本机测试用同一份插件二进制作为 `libil2cpp.so`，用对应的 Unity Android 加载器按需加载。加载成功只说明库可以共存。仍需处理 Win64 系统运行环境、引擎内部调用、线程、IL2CPP 域初始化和 PC 资源中的 D3D11 着色器。

## 定制 Cpp2IL 离线分析

在仓库根目录运行。需要 Git、Python、.NET 9 SDK，首次运行需联网拉取 [Cpp2IL 固定版本](https://github.com/SamboyCoding/Cpp2IL/tree/aa09dc95ed7f4857b4e59b25835480bb63081cf6) 和 NuGet 依赖。此流程直接读取已校验的 GameAssembly.dll 和 global-metadata.dat，无需预先运行 IDA、Il2CppDumper 或 Android NDK。

~~~powershell
python -B plugins/pvzfusion/tools/all.py "C:\Games\植物大战僵尸融合版4.2.zip" --jobs 6
~~~

默认扫描 Assembly-CSharp、Core 和 NewPVZ 中的全部原始方法。当前完整分析在写出诊断后会以非零状态退出。加 `--smoke` 仅分析 59 个启动、数据、场景和数值方法，成功退出表示分析完成。托管 DLL 仅供离线验证，不能替换 Windows 或安卓的游戏库。FEX 运行原始 x64 方法不依赖这些 DLL。

- `tools/cpp2il/overlay.py` 在构建目录生成 Cpp2IL 源文件的修改版，保持上游工作树不变。处理浮点比较、带符号乘法高位、逻辑右移、Win64 栈帧恢复和按地址传入的值类型。
- `FusionIL` 根据地址、签名、可见性和泛型实参解析调用。`Inlined.cs` 对照原包的方法体或原始指令识别内联的构造、属性访问和集合操作。部分规则使用这个版本的地址和布局，入口会核对 DLL 和元数据的 SHA-256。
- 缺失方法体和未解析的指令单列诊断。三个游戏程序集以外的依赖只提供签名，诊断 DLL 中未恢复的托管方法会直接抛出异常。这些方法不计入通过数，也不会用于打包。
- `il-verified` 表示从输出 DLL 重新读取的方法体通过 Microsoft.ILVerification 的单方法校验。方法的依赖可能仍然不完整。只有少量方法做过输入输出对照。
- 结果在 `build/pvzfusion/cpp2il/all/` 或 `smoke/`。`REPORT.md` 汇总检查结果，`blocked.json` 列出从场景入口沿已知调用追踪到的首个未通过目标，`methods.jsonl` 记录签名和诊断，`trace/` 保存重点方法的中间指令和候选 IL。快速分析的路径只涵盖选中的方法。

单独复测可使用以下命令。测试以 .NET 执行八个隔离的 CIL 方法，重定位所需字段和方法引用，按位比较 Unicorn 执行原 x64 后的结果。每个方法取 128 组输入，浮点用例包括正负零、无穷和 NaN。快速模式产物使用 `--mode smoke`。结果写入 `differential.json`，每次重新生成 DLL 后需重新测试。

另一个测试跟踪 `LoadNormalSkin` 的固定调用段，对照 x64 和托管 IL 传给 `LoadPlant` 的 761 组参数，检查顺序、植物编号、路径和两个后缀。测试在调用边界读取参数，未执行 Unity 资源加载，也不涵盖随后按枚举生成的旅行模式路径。

跨库检查按程序集和方法签名解析调用，将封闭的泛型调用关联到方法定义。测试用实际的植物、旅行模式植物和僵尸枚举调用恢复出的 `Core.Lawnf.GetEnumValues<T>`，核对枚举值及顺序，同时检查材质字典加载方法的局部变量签名。Unity 引擎 API 仍需要实际的 Android Player。

~~~powershell
python -m pip install --target build/pvzfusion/vendor unicorn==2.1.4
python -B tests/pvzfusion_cpp2il.py --mode all
~~~

## 安卓宿主启动测试

使用与 Windows 原包完全匹配的 [Unity 中国 2022.3.62f1c1 Android 支持模块](https://download.unitychina.cn/download_unity/b0109b07edb8/TargetSupportInstaller/UnitySetup-Android-Support-for-Editor-2022.3.62f1c1.exe)。准备好本项目调试签名、host_libs 和 Flutter 离线缓存后执行以下命令。脚本校验安装包与三个文件的摘要，只在临时测试工程编入 Java 入口和 Player，输出 `build/pvzfusion/fex/ocha-local-test.apk`。这是 dev.ocha 的本地调试构建，仅用于空白测试设备，勿覆盖日常使用的宿主。

~~~powershell
python -B tests/pvzfusion_player.py "C:\Tools\UnitySetup-Android-Support-for-Editor-2022.3.62f1c1.exe"
~~~

测试收集加载前后的库映射和官方 NativeLoader 的返回值，再执行插件的验证函数。用 `python -B tests/pvzfusion_fex.py` 核对保存在 `build/pvzfusion/fex/native-player.jsonl` 的日志。参考 DLL 取自上述 Cpp2IL 输入提取步骤，或通过 `plugins/pvzfusion/tools/all.py` 的 `extract` 函数独立提取。验证器用 Unicorn 执行相同的八个原始 x64 方法，逐项比较 128 组输入，另检查两次原生内存回调。输出会单独保留游戏启动结果。

`tests/pvzfusion_device.dart` 是供隔离测试实例使用的 Flutter 入口。用同一套 OchaChan Android 宿主构建，测试安装插件、预览和导入原包，再通过 `Engine.start` 请求原生会话。每次运行使用独立临时目录，结束后保留输入和 `files/pvzfusion-results.jsonl`。只有收到原生会话后才会记录 `session-opened`，还需要在设备上另外验证游戏画面和操作。

在临时安卓实例安装以该入口构建的调试版，首次启动前将插件 ZIP 和未修改的游戏 ZIP 放到应用私有目录 `files/pvzfusion.zip` 和 `files/fusion.zip`。通过 `adb -s <设备序列号> shell run-as dev.ocha cat files/pvzfusion-results.jsonl` 读取结果。当前版本会记录 `playable=no` 和启动错误。

## 可选的 Remill 指令语义流程

在仓库根目录运行。使用本机已有的 Python、Git、.NET、Il2CppDumper 6.7.46 和 Android NDK。首次使用时在本机准备 [Remill](https://github.com/lifting-bits/remill) 源码和 Python 依赖。下列 checkout 仅用于新克隆的工具目录。

~~~powershell
git clone https://github.com/lifting-bits/remill.git build/pvzfusion/remill/upstream
git -C build/pvzfusion/remill/upstream checkout --detach 66c488c9911fd9b368e4d0c9647d74239f8bba8b
python -m pip install --target build/pvzfusion/vendor capstone==5.0.7 unicorn==2.1.4
~~~

按本机实际路径替换参数。默认扫描整个地址表，追加 `--smoke` 可仅编译和测试 20 个函数。追加 `--device` 需要通过 adb 连接 ARM64 Android 设备。

~~~powershell
python -B plugins/pvzfusion/tools/all.py "C:\Games\植物大战僵尸融合版4.2.zip" --backend remill --dumper "C:\Tools\Il2CppDumper\Il2CppDumper.dll" --llvm "E:\APPD\SDK\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin" --jobs 5
~~~

1. 校验压缩包内的原 DLL 和元数据。Il2CppDumper 提供入口地址和方法名。自建的翻译前端用 Capstone 解码 x64 机器指令和直接跳转，调用 Remill 上游的 x86 指令语义。这个流程无需 IDA 或 `remill-lift` 命令。
2. 仅保留支持所有路径且直接调用目标齐全的函数。NDK Clang 生成 LLVM 位码和 ARM64 对象，再严格链接并核对 ELF 函数清单。遇到未解析的元数据、间接调用或原生导入时记录原因。
3. 用 Unicorn 分别执行原 x64 机器码和 ARM64 函数，对照返回值、对象缓冲区、返回地址和栈指针。全量模式额外抽测四个包含跨函数调用的入口。桌面测试直接进入方法，设备测试经由验证库的 `pfz_remill_run` 接口。接口使用进程内的真实地址，仅供受控测试使用。

全量模式在生成验证库、执行抽测和打包插件后仍以非零状态提示游戏启动链未完成。快速测试成功时返回零。可直接复查已经生成的全量验证库。

~~~powershell
python -B tests/pvzfusion_remill.py --mode all
python -B tests/pvzfusion.py --remill all
~~~

第二条命令需要连接设备。Remill 源码及其许可保留在本地工具目录，验证库和游戏数据均不随插件分发。

## 可选的 IDA 旧流程

在仓库根目录运行。需要本机可用的 IDA Pro 9.3 和 Hex-Rays x64、Il2CppDumper 6.7.46、.NET、Python 和 Android NDK。用本机实际路径替换示例参数。

~~~powershell
python -B plugins/pvzfusion/tools/all.py "C:\Games\植物大战僵尸融合版4.2.zip" --backend ida --ida "E:\APPD\IDA9.3\idat.exe" --dumper "C:\Tools\Il2CppDumper\Il2CppDumper.dll" --llvm "E:\APPD\SDK\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin" --jobs 4
~~~

1. 从 ZIP 提取 GameAssembly.dll 和 global-metadata.dat，校验该版本的文件摘要。原包保持不变。
2. Il2CppDumper 提供地址和名称。IDA 给 6 个可独立测试的函数设置原型，然后按地址处理完整的方法表与其他调用入口。相同原生地址只反编译一次，所有别名均保留在方法清单中。
3. 第一轮按 Hex-Rays 的 C++ 类型环境直接编译。第二轮用 NDK 的 C11 前端，附加来自 IDA 的函数声明及外部数据声明。两轮都保留函数原文。编译失败的函数记录在清单中，不生成替代实现。
4. 从已校验的 DLL 读取被引用的数据槽，保留段内偏移、别名和零初始化范围。跳过包含原生指针重定位的数据。元数据槽只恢复初始标记，游戏运行时仍须将其解析成对象。逐段校验 ARM64 目标文件的字节。
5. 在独立的 IDA 数据库副本中给启动、棋盘、植物、僵尸和融合等方法设置原型，再次导出原文。根据 ELF 重定位记录筛选出不依赖缺失符号的函数，严格链接出单独的验证库。不同签名的两批目标文件分开检查，避免误用同名函数。
6. 生成报告和独立插件。完整编译或严格链接未通过时，命令返回非零。验证库可加载只说明它导出的子集能链接。

完成过全量编译且原包、Dumper 输出、NDK 和基础编译配置没有变化时，追加 `--from-objects` 可复用两轮全量目标文件。追加 `--device` 会在返回完整构建状态前运行设备测试，要求已连接 ARM64 Android 设备。测试程序不会安装进宿主。

### 并行处理未链接函数

给上面的命令追加 `--from-objects --accelerate --jobs 4 --device`。每个 IDA 进程使用单独的数据库副本，按函数原文长度分配工作。工具用 DLL 的 x64 异常表确定原生函数边界，按上一轮声明重导，保留编译通过的原文，再执行严格链接。后续批次优先处理已有大部分依赖的函数。新引入的依赖同样计入缺失总数。含有未初始化读取、未还原跳转或不兼容调用的函数保留诊断。

七轮已经跑完时，可单独复查目标文件和汇总结果。以下命令不会重新导出 IDA 数据库。复查成功只表示结果一致，完整链接状态见报告。

~~~powershell
python -B plugins/pvzfusion/tools/accelerate.py --llvm "E:\APPD\SDK\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin" --verify 7
python -B plugins/pvzfusion/tools/report.py --accelerate
~~~

同一版本中断后可重跑该命令。若改动了导出原型、编译配置或 IDA 版本，先把本地工作目录另存到其他位置，再重新生成。请使用自己持有的游戏文件，仅在本机保留导出物。

## 本地产物

所有提取数据和编译中间文件都位于仓库忽略的 build/pvzfusion 下。插件 ZIP 不携带游戏、反编译源码、IDA 数据库或不完整的动态库。

| 相对路径 | 内容 |
| --- | --- |
| cpp2il/all、cpp2il/smoke | 全量与快速模式各自的离线分析结果 |
| cpp2il/all/managed/Assembly-CSharp.dll | 包含部分恢复方法体的托管分析文件 |
| cpp2il/all/REPORT.md、cpp2il/all/summary.json | 覆盖统计、Unity 生命周期方法诊断和直接依赖 |
| cpp2il/all/methods.jsonl、cpp2il/all/focus.txt | 原始方法地址、校验状态、调用关系与重点 IL 指令 |
| cpp2il/all/differential.json | 单独执行桌面对照测试后生成的结果 |
| dump/script.json | 原始方法名与相对虚拟地址 |
| remill/all、remill/smoke | 全量扫描与快速测试分别存放的生成代码、位码、对象及 libpvzfusion_remill.so |
| remill/all/summary.json、remill/all/differential.json | 链接统计和桌面抽测结果 |
| remill/all/methods.tsv、remill/all/calls.tsv | 按地址列出处理结果和调用关系，调用表末列为 1 表示调用方已链接 |
| full/source、invokers/source | 按批次保存的 IDA 函数原文 |
| libpvzfusion_direct.so | 首轮能够独立链接的原生函数子集，仅供验证 |
| resolved/source、resolved/headers | 全量直编输入和对应外部声明 |
| resolved/arm64 | 通过编译的原文、目标文件和分组诊断 |
| resolved/GameAssembly.arm64.o | 可重定位目标文件，不能作为 SO 加载 |
| resolved/REPORT.md | 编译统计和关键方法状态 |
| resolved/methods.tsv、resolved/results.tsv | 按名称和地址检索的结果 |
| resolved/link.log、resolved/undefined.txt | 数据绑定前的链接诊断与目标文件外部引用 |
| mapped/data.tsv、mapped/missing-symbols.txt | 已绑定的原始数据和绑定后缺失的符号 |
| accelerated/verified.json、accelerated/outstanding.tsv | 各轮核验计数及当前未解析符号的来源和诊断 |
| accelerated/wave7/expanded/link.log | 跑满七轮后的严格链接日志 |
| typed/methods.tsv、typed/startup.tsv | 按签名重新编译的结果及启动路径中可见的外部调用 |
| typed/mapped/link.log | 按签名编译的那批目标文件单独链接的诊断 |
| libpvzfusion_native.so、native-symbols.txt | 可独立链接的验证库及实际导出清单 |

## 验证

~~~powershell
python -B tools/build.py --plugin pvzfusion
python -B tests/plugin_isolation.py pvzfusion
python -B tests/pvzfusion.py --device --mix
~~~

最后一条命令需要完整解压目录 build/pvzfusion/fixture/data、上述本地产物和一台已连接的 ARM64 Android 设备。只检查包识别时可省略两个选项。

- `--device` 加载两轮生成的验证库，在真机上检查 GridManager、Zombie、Brain、Plant 和 Board 共 20 个函数。
- `--mix` 将 IDA 导出的融合函数和原始数据槽链接到独立测试程序。测试代码在空集合中提供字典、集合、元数据槽和静态字段，调用六组原版注册函数，再验证有序查询、逆序查询和反向查表。预期值仅从本地导出物提取。这里没有执行完整的类构造、Unity 场景初始化或关卡循环，集合内容不能用作完整的游戏配方表。

测试后会删除设备上的临时程序和库。测试使用的集合与元数据适配代码仅存在于 tests，插件包和两份验证库均不包含这些实现。
