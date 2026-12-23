# Ocha Chan 官方插件

[下载已签名的插件](https://github.com/ProjectEio/OchaChan-Builtin-Plugins/releases/latest) · [插件目录](https://github.com/ProjectEio/OchanChan-Plugin/releases/latest) · [宿主](https://github.com/ProjectEio/OchaChan)

首版提供 101 个引擎插件，适用于 Android 14 及以上的 ARM64 设备。建议在应用的插件商店中安装。也可以下载单个 `.ocha` 文件导入。各引擎支持的资源和运行范围可在对应目录的 `ocha.ini` 查看。

## 源码与构建

`plugins/` 存放插件源码、构建配置、必要资源及共享组件。1.0.0 与宿主 v1.0.0 的插件源码树一致。Android 宿主内编译的播放器和系统运行库仍需配套宿主版本。插件商店只接收发行信息，不托管开发者源码。

在本仓根目录使用 Windows、JDK 21、Python 3.14 及宿主要求的 Android NDK 和编译工具。构建器从固定的宿主版本取工具和 SDK，用本仓的插件源码在新的 `build/source` 目录中编译。签名只在本机进行。

```powershell
git clone --branch v1.0.0 --depth 1 https://github.com/ProjectEio/OchaChan.git host
python -m pip install cryptography==50.0.2
$env:OCHA_SIGNING_DIR = Join-Path $HOME '.ocha-chan/release'
python tools/packages.py dist/v1.0.0 --build
```

已有完整的 ARM64 ZIP 时，可将 `--build` 换成 `--sign <ZIP目录>`。单独执行 `python tools/packages.py dist/v1.0.0` 即可验证签名、吊销记录和源码中的插件清单。仓库中的 `official.cert` 是公开的二级证书，私钥不进入仓库和 CI。

## 发布与上架

先提交并推送插件源码。使用已登录且具有两个仓库写权限的 GitHub CLI，在本机执行以下发布命令。

```powershell
python tools/publish.py v1.0.0 --publish dist/v1.0.0
```

命令先验签并上传草稿，核对全部附件摘要后发布正式版。Release 工作流会下载所有插件，逐个核对证书、吊销列表、版本与源码清单，生成 `store-request`。本机发布命令等待工作流通过，取回该请求并自动向商店提交 `releases/official.json` 的 PR。商店独立下载插件，验证后自动合并并发布新的索引 Release。每次更新需要新的 Release 标签，变更内容的插件还需要递增自身版本。

如果是从 GitHub 页面手动发布，可在本机运行 `python tools/publish.py v1.0.0 --submit` 补交 PR。组织限制 Actions 直接创建 PR，因此跨仓投稿由本机 GitHub CLI 完成。
