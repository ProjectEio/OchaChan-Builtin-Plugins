# Ocha Chan 官方插件

101 个官方引擎插件（Android 14+ ARM64，ABI 8），支持范围见各目录 `ocha.ini`。

- [发行包](https://github.com/ProjectEio/OchaChan-Builtin-Plugins/releases/latest)
- [插件商店](https://github.com/ProjectEio/OchanChan-Plugin/releases/latest)
- [宿主](https://github.com/ProjectEio/OchaChan)

## 本地构建

```powershell
$env:ANDROID_HOME = 'E:/APPD/SDK'
python -B tools/build.py --plugin <id>   # 或 --plugin all
```

## 签名与发布

需 JDK 21、Python 3.14 及对应 NDK。`official.cert` 为公开证书，私钥仅在本机使用。

```powershell
git clone --branch v1.0.2 --depth 1 https://github.com/ProjectEio/OchaChan.git host
python -m pip install cryptography==50.0.2
$env:OCHA_SIGNING_DIR = Join-Path $HOME '.ocha-chan/release'
python tools/packages.py dist/v1.0.1 --build
python tools/publish.py v1.0.1 --publish dist/v1.0.1
```

发布自动打包 `builtin-plugins.zip` 供宿主 Release 内置。已有 ZIP 时可将 `--build` 改为 `--sign <ZIP目录>`；仅验签：`python tools/packages.py dist/v1.0.1`。
