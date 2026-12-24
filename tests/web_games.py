"""Exercise pinned exports in an isolated desktop Chromium renderer, with no external requests."""
import argparse
import mimetypes
import re
import tempfile
from functools import cache
from pathlib import Path
from urllib.parse import unquote, urlsplit

from playwright.sync_api import Error as PlaywrightError
from playwright.sync_api import sync_playwright
from public_games import BASE, BUILD, public_cases


@cache
def policy():
    source = (BASE / 'android/app/src/main/java/dev/ocha/LocalGameBrowser.java').read_text(encoding='utf8')
    return ''.join(re.findall(r'"([^"]*)"', source.split('String POLICY =')[1].split('private static')[0]))


def exercise(context, name, engine, entry, root):
    origin = name + '.invalid'
    base = (root / name / 'data' / Path(entry).parent).resolve()
    errors, missing = [], []
    page = context.new_page()

    def serve(route):
        url = urlsplit(route.request.url)
        if url.scheme != 'https' or url.netloc != origin:
            route.abort()
            return
        path = (base / unquote(url.path[1:])).resolve()
        if not path.is_relative_to(base) or not path.is_file():
            missing.append(url.path)
            route.fulfill(status=404, body='Missing')
            return
        mime = 'text/javascript' if path.suffix == '.js' else mimetypes.guess_type(path)[0]
        route.fulfill(status=200, path=path, content_type=mime or 'application/octet-stream',
                      headers={'Content-Security-Policy': policy(), 'Cache-Control': 'no-store'})

    page.route('**/*', serve)
    page.on('pageerror', lambda e: errors.append(str(e)[:120]))
    page.set_default_timeout(9000)
    try:
        page.goto(f'https://{origin}/{Path(entry).name}', wait_until='domcontentloaded')
        if engine == 'twine':
            passage = page.locator('tw-passage:visible, .passage:visible').last
            before = passage.inner_text()
            page.locator('tw-link:visible, .passage a:visible, .passage button:visible').first.click()
            page.wait_for_function("""old=>{let p=[...document.querySelectorAll('tw-passage,.passage')].pop();
                                    return p?.innerText.length>0 && p.innerText!==old}""", arg=before)
            summary = 'choice changed passage'
        elif engine == 'ink':
            choice = page.locator('p.choice a:visible').first
            choice.wait_for()
            before = page.locator('#story').inner_text()
            choice.click()
            page.wait_for_function("old=>document.querySelector('#story').innerText!==old", arg=before)
            summary = 'choice changed story'
        elif engine == 'nwjs':
            page.keyboard.press('Space')
            page.wait_for_timeout(1300)
            page.keyboard.press('Space')
            page.locator('[ui-sref="newgame"]:visible').first.press('Enter')
            page.locator('[ui-sref="board"]:visible').first.click()
            page.wait_for_url('**/board/**')
            page.locator('#winAnim').wait_for(state='attached')
            summary = 'new game opened the board'
        elif engine == 'electron':
            canvas = page.locator('canvas#game')
            canvas.wait_for()
            page.wait_for_timeout(200)
            before = canvas.screenshot()
            page.keyboard.press('ArrowDown')
            page.wait_for_timeout(270)
            if before == canvas.screenshot():
                raise ValueError('No game frame change')
            summary = 'canvas updated after direction input'
        elif engine == 'bitsy':
            page.wait_for_function("""()=>{let c=document.querySelector('canvas'); if(!c||!c.width)return false;
                let a=new Uint32Array(c.getContext('2d').getImageData(0,0,c.width,c.height).data.buffer);
                return a.some(v=>v!==a[0])}""")
            canvas = page.locator('canvas').first
            page.wait_for_timeout(1100)
            before = canvas.screenshot()
            page.keyboard.down('ArrowRight')
            page.wait_for_timeout(220)
            page.keyboard.up('ArrowRight')
            page.wait_for_timeout(550)
            if before == canvas.screenshot():
                raise ValueError('No frame change after input')
            summary = 'non-uniform pixels and changed frame after key'
        else:
            page.locator('[data-action="start"]:visible').first.click()
            text = page.locator('text-box:visible, #text:visible, [data-component="text-box"]:visible, .text-box:visible, #game p:visible').first
            text.wait_for()
            page.wait_for_function("el=>el.innerText.trim().length>1", arg=text.element_handle())
            summary = 'start button reached visible text'
        print('PASS', name, engine, summary, 'page errors', errors[:3], 'missing', missing[:4], flush=True)
        return True
    except (PlaywrightError, ValueError, OSError) as exc:
        print('FAIL', name, engine, str(exc)[:150], errors[:3], missing[:4],
              page.evaluate("""()=>[document.body.innerText.length,[...document.querySelectorAll('body *')]
              .filter(e=>e.offsetWidth).slice(-14).map(e=>e.tagName+'#'+e.id)]"""), flush=True)
        return False
    finally:
        page.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--offline', action='store_true')
    parser.add_argument('--browser', default='chrome')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp, sync_playwright() as p:
        root = Path(tmp)
        cases = public_cases(root, args.offline)
        browser = p.chromium.launch(channel=args.browser, headless=True, chromium_sandbox=True,
                                    args=['--autoplay-policy=no-user-gesture-required'])
        results = []
        for name, engine, entry in cases:
            if engine in ('bitsy', 'twine', 'monogatari', 'ink', 'electron', 'nwjs') and entry.endswith('.html'):
                context = browser.new_context(service_workers='block', viewport={'width': 1280, 'height': 720})
                results.append(exercise(context, name, engine, entry, root))
                context.close()
        browser.close()
        if not all(results):
            raise SystemExit(1)
