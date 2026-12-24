"""Collect Android adapters from the trusted source tree, never installed plugin ZIPs."""
import re
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ANDROID = 'http://schemas.android.com/apk/res/android'
ET.register_namespace('android', ANDROID)


def generate(root, out):
    manifest = ET.parse(root / 'android/app/src/main/AndroidManifest.xml')
    app = manifest.find('application')
    classes = {node.get(f'{{{ANDROID}}}name') for node in app.findall('activity')}
    providers = set()
    lines = ['package dev.ocha;', '', 'final class BundledPlayers {',
             '    static void register(PlayerRegistry registry) {']
    for file in sorted((root / 'plugins').glob('*/android/player.xml')):
        descriptor = ET.parse(file).getroot()
        registrar = descriptor.get('registrar', '')
        if (descriptor.tag != 'player' or not re.fullmatch('[A-Za-z][A-Za-z0-9_]*', registrar)
                or registrar in providers
                or not (file.parent / 'java/dev/ocha' / (registrar + '.java')).is_file()):
            raise ValueError(f'Invalid Android player registration in {file}')
        providers.add(registrar)
        lines.append(f'        {registrar}.registerPlayers(registry);')
        for node in descriptor:
            name = node.get(f'{{{ANDROID}}}name', '')
            if (node.tag != 'activity' or node.get(f'{{{ANDROID}}}exported') != 'false'
                    or not re.fullmatch(r'dev\.ocha\.[A-Za-z][A-Za-z0-9_]*', name)
                    or name in classes or list(node)):
                raise ValueError(f'Expected a unique private activity in {file}')
            classes.add(name)
            app.append(node)
    lines.extend(['    }', '}', ''])
    java = out / 'java/dev/ocha/BundledPlayers.java'
    java.parent.mkdir(parents=True, exist_ok=True)
    java.write_text('\n'.join(lines), encoding='utf8', newline='\n')
    ET.indent(manifest)
    manifest.write(out / 'AndroidManifest.xml', encoding='utf-8')


if __name__ == '__main__':
    generate(ROOT, ROOT / 'build/android-players')
