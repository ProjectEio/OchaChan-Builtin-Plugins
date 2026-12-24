# Ocha Chan 官方插件

101 个官方引擎插件（Android 14+ ARM64），各插件支持范围见对应目录 `ocha.ini`。

- [发行包](https://github.com/ProjectEio/OchaChan-Builtin-Plugins/releases/latest)
- [插件商店](https://github.com/ProjectEio/OchanChan-Plugin/releases/latest)
- [宿主](https://github.com/ProjectEio/OchaChan)

## 构建与签名（Windows）

需 JDK 21、Python 3.14 及宿主指定的 Android NDK / 编译工具。`official.cert` 为公开证书，签名私钥仅在本机使用。

```powershell
git clone --branch v1.0.0 --depth 1 https://github.com/ProjectEio/OchaChan.git host
python -m pip install cryptography==50.0.2
$env:OCHA_SIGNING_DIR = Join-Path $HOME '.ocha-chan/release'
python tools/packages.py dist/v1.0.0 --build
```

已有 ARM64 ZIP 时将 `--build` 改为 `--sign <ZIP目录>`。仅验签：`python tools/packages.py dist/v1.0.0`。

## 发布

```powershell
python tools/publish.py v1.0.0 --publish dist/v1.0.0
```

手动发布 Release 后补交商店 PR：`python tools/publish.py v1.0.0 --submit`。
