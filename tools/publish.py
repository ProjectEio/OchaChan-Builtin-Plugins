"""Publish a verified bundle from the maintainer's machine and submit its store PR."""

import argparse
import base64
import hashlib
import json
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

REPO = 'ProjectEio/OchaChan-Builtin-Plugins'
STORE = 'ProjectEio/OchanChan-Plugin'
REQUEST = 'releases/official.json'


def gh(*args, data=None):
    value = json.dumps(data).encode() if data else None
    return subprocess.check_output(['gh', *args], input=value).decode().strip()


def api(path, data=None, method='POST'):
    args = ['--method', method, '--input', '-'] if data else []
    return json.loads(gh('api', f'repos/{STORE}/{path}', *args, data=data))


def verified_request(tag, expected):
    """Use the request produced by the release workflow after it has verified all assets."""
    commit = gh('api', f'repos/{REPO}/commits/{tag}', '--jq', '.sha')
    for _ in range(12):
        runs = json.loads(gh('run', 'list', '-R', REPO, '--workflow', 'release.yml',
                             '--event', 'release', '--branch', tag, '--commit', commit,
                             '--json', 'databaseId', '--limit', '1'))
        if runs:
            break
        time.sleep(5)
    else:
        raise RuntimeError('The release verification workflow has not started. Retry with --submit.')
    run = str(runs[0]['databaseId'])
    subprocess.run(['gh', 'run', 'watch', run, '-R', REPO, '--exit-status', '--interval', '5'], check=True)
    with tempfile.TemporaryDirectory() as folder:
        gh('run', 'download', run, '-R', REPO, '--name', 'store-request', '--dir', folder)
        request = json.loads((Path(folder) / 'official.json').read_bytes())
    if request != json.loads(expected):
        raise ValueError('The verified release request does not match the selected tag')
    return json.dumps(request, indent=2) + '\n'


def submit(tag, body):
    branch = 'builtin/' + tag
    head = api('git/ref/heads/main')['object']['sha']
    tree = api(f'git/trees/{head}?recursive=1')
    if tree.get('truncated'):
        raise RuntimeError('Store tree truncated')
    entry = next((f for f in tree['tree'] if f['path'] == REQUEST), None)
    content = {'branch': branch, 'content': base64.b64encode(body.encode()).decode(),
               'message': 'Update official plugins ' + tag}
    if entry:
        content['sha'] = entry['sha']
    api('git/refs', {'ref': 'refs/heads/' + branch, 'sha': head})
    api('contents/' + REQUEST, content, 'PUT')
    print(gh('pr', 'create', '--repo', STORE, '--base', 'main', '--head', branch,
             '--title', '上架官方插件 ' + tag, '--body',
             f'官方插件发行包 https://github.com/{REPO}/releases/tag/{tag}\n\n由上游核对签名、版本与吊销记录后发布。'))


def build_bundle(folder, files):
    """Pack verified .ocha packages into one zip for embedding in host Releases."""
    bundle = folder / 'builtin-plugins.zip'
    with ZipFile(bundle, 'w', ZIP_DEFLATED) as archive:
        for file in files:
            archive.write(file, file.name)
    return bundle


def release(tag, folder):
    if gh('api', f'repos/{REPO}/commits/main', '--jq', '.sha') != git_head():
        raise RuntimeError('Publish from the pushed source commit')
    if subprocess.check_output(['git', 'status', '--porcelain', '--', 'plugins', 'official.cert']):
        raise RuntimeError('Commit the release sources first')
    subprocess.run([sys.executable, '-B', 'tools/packages.py', folder], check=True)
    files = sorted(folder.glob('*.ocha'))
    bundle = build_bundle(folder, files)
    assets = [*files, bundle]
    print(gh('release', 'create', tag, '-R', REPO, '--draft', '--target', git_head(),
             '--title', f'Ocha Chan {tag} · {len(files)} 个官方插件',
             '--notes', f'从 [插件商店](https://github.com/{STORE}) 安装，或下载单个 .ocha 文件导入。'
             f'整合包 `builtin-plugins.zip` 供宿主 Release 内置。'
             '适用于 Android 14 及以上 ARM64 设备，ABI 8。插件不含游戏文件。'))
    gh('release', 'upload', tag, '-R', REPO, *map(str, assets))
    release_id = gh('release', 'view', tag, '-R', REPO, '--json', 'databaseId', '--jq', '.databaseId')
    pages = json.loads(gh('api', '--paginate', '--slurp',
                          f'repos/{REPO}/releases/{release_id}/assets?per_page=100'))
    actual = {a['name']: a['digest'] for page in pages for a in page if a['state'] == 'uploaded'}
    expected = {f.name: 'sha256:' + hashlib.sha256(f.read_bytes()).hexdigest() for f in assets}
    if actual != expected:
        raise RuntimeError('Draft assets differ from the verified packages')
    print(gh('release', 'edit', tag, '-R', REPO, '--draft=false', '--latest'))


def git_head():
    return subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip()


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('tag')
    mode = cli.add_mutually_exclusive_group(required=True)
    mode.add_argument('--publish', type=Path, help='Release local packages, then open a store PR')
    mode.add_argument('--submit', action='store_true', help='Submit an existing release')
    mode.add_argument('--request', action='store_true', help='Only print the request')
    args = cli.parse_args()
    if not re.fullmatch(r'v[0-9]+\.[0-9]+\.[0-9]+', args.tag):
        cli.error('Expected vX.Y.Z')
    request = json.dumps({'id': 'official', 'version': args.tag[1:],
                          'release': f'https://github.com/{REPO}/releases/tag/{args.tag}'}, indent=2) + '\n'
    if args.request:
        print(request, end='')
    else:
        if args.publish:
            release(args.tag, args.publish)
        submit(args.tag, verified_request(args.tag, request))
