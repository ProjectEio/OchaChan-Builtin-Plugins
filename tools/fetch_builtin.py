"""Fetch and validate builtin-plugins.zip from OchaChan-Builtin-Plugins for APK bundling."""

import argparse
import hashlib
import json
import re
import shutil
import urllib.request
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
REPO = 'ProjectEio/OchaChan-Builtin-Plugins'
ASSET_NAME = 'builtin-plugins.zip'
DEFAULT_OUTPUT = ROOT / 'build/builtin_plugins/builtin_plugins.zip'
ENTRY_RE = re.compile(r'^[a-z][a-z0-9_-]{0,59}\.ocha$')


def validate_bundle(path: Path) -> int:
    count = 0
    seen = set()
    with ZipFile(path) as archive:
        if archive.testzip() is not None:
            raise ValueError('Corrupted builtin plugin bundle')
        for info in archive.infolist():
            if info.is_dir():
                continue
            name = info.filename
            if not ENTRY_RE.fullmatch(name) or name in seen:
                raise ValueError(f'Unexpected entry in builtin plugin bundle: {name}')
            seen.add(name)
            count += 1
    if count == 0:
        raise ValueError('Builtin plugin bundle is empty')
    return count


def sha256_file(path: Path) -> str:
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def fetch_release_bundle(repo: str, tag: str | None, output: Path) -> int:
    endpoint = f'https://api.github.com/repos/{repo}/releases/' + (
        f'tags/{tag}' if tag else 'latest'
    )
    req = urllib.request.Request(endpoint, headers={'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(req, timeout=30) as response:
        release = json.loads(response.read(2 << 20))
    asset = next((a for a in release.get('assets', []) if a.get('name') == ASSET_NAME), None)
    if asset is None:
        raise FileNotFoundError(f'{repo} release {release.get("tag_name")} missing {ASSET_NAME}')
    url = asset['browser_download_url']
    expected_digest = asset.get('digest')
    output.parent.mkdir(parents=True, exist_ok=True)
    tmp = output.with_suffix('.tmp')
    try:
        with urllib.request.urlopen(url, timeout=180) as src, tmp.open('wb') as dst:
            shutil.copyfileobj(src, dst, 1024 * 1024)
        if expected_digest:
            actual = 'sha256:' + sha256_file(tmp)
            if actual != expected_digest:
                raise ValueError(f'Digest mismatch: expected {expected_digest}, got {actual}')
        count = validate_bundle(tmp)
        tmp.replace(output)
        return count
    finally:
        if tmp.exists():
            tmp.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repo', default=REPO)
    parser.add_argument('--tag', help='Specific release tag (defaults to latest)')
    parser.add_argument('--file', type=Path, help='Use a local builtin-plugins.zip instead of downloading')
    parser.add_argument('--output', type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    if args.file:
        count = validate_bundle(args.file)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.file, args.output)
    else:
        count = fetch_release_bundle(args.repo, args.tag, args.output)
    print(f'Staged {args.output} ({count} signed plugins)')


if __name__ == '__main__':
    main()
