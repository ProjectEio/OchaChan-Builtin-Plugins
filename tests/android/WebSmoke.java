package dev.ocha;

import android.app.Activity;
import android.net.Uri;
import android.os.Bundle;
import android.webkit.WebResourceResponse;
import android.view.KeyEvent;
import java.io.*;
import java.util.*;
import java.util.zip.*;

/** Temporary, test-only Activity. No Internet or storage permission. */
public final class WebSmoke extends Activity {
    final Queue<String> queue = new ArrayDeque<>();
    LocalGameBrowser browser;
    String name, type;
    int retries, phase;
    String previous;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        try (BufferedReader entries = new BufferedReader(new InputStreamReader(getAssets().open("entries")))) {
            for (String line; (line = entries.readLine()) != null;) queue.add(line);
            next();
        } catch (Exception e) { log("FAIL " + e); log("DONE"); }
    }

    void log(String line) {
        try (PrintWriter out = new PrintWriter(openFileOutput("checks", MODE_APPEND))) {
            out.println(line);
        } catch (IOException error) { throw new RuntimeException(error); }
    }

    void next() {
        if (browser != null) {
            setContentView(new android.view.View(this));
            browser.destroy();
            browser = null;
        }
        if (queue.isEmpty()) { log("DONE"); finish(); return; }
        String[] row = queue.remove().split("\t");
        name = row[0];
        type = row[1];
        retries = phase = 0;
        try {
            File base = new File(getFilesDir(), "library/" + name + "/data");
            try (ZipInputStream zip = new ZipInputStream(getAssets().open(name + ".zip"))) {
                for (ZipEntry item; (item = zip.getNextEntry()) != null;) {
                    File target = new File(base, item.getName()).getCanonicalFile();
                    if (!target.getPath().startsWith(base.getCanonicalPath() + "/")) throw new IOException();
                    target.getParentFile().mkdirs();
                    try (OutputStream stream = new FileOutputStream(target)) { zip.transferTo(stream); }
                }
            }
            browser = new LocalGameBrowser(this, name, row[2], error -> log("ERROR " + name + " " + error));
            String url = "https://" + name + ".invalid/";
            for (String bad : new String[]{"file:///etc/hosts", "https://g-999.invalid/", url + "%2e%2e/private",
                                         url + "a%5c..%5cprivate", "content://local/asset"}) {
                if (browser.serve(Uri.parse(bad), "GET", null).getStatusCode() < 400)
                    throw new Exception("invalid origin or path");
            }
            WebResourceResponse part = browser.serve(Uri.parse(url + new File(row[2]).getName()), "GET", "bytes=2-6");
            if (part.getStatusCode() != 206 || part.getData().readAllBytes().length != 5)
                throw new Exception("bad byte range");
            part.getData().close();
            setContentView(browser);
            browser.start();
            later();
        } catch (Exception e) {
            log("FAIL " + name + " " + e);
            next();
        }
    }

    void later() { browser.postDelayed(this::checkPage, 380); }

    void checkPage() {
        // Check rendered content. A script tag or page-load callback alone is insufficient.
        String js = switch (type) {
            case "bitsy" -> """
                let c=document.querySelector('canvas'); if(!c || !c.width) return 0;
                let p=c.getContext('2d').getImageData(0,0,c.width,c.height).data;
                let a=new Uint32Array(p.buffer), h=0, visible=false;
                for(let i=0;i<a.length;i+=3){h=(h*31+a[i])|0; if(a[i]!=a[0]) visible=true}
                return visible ? h : 0;
                """;
            case "twine" -> """
                let p=document.querySelector('tw-passage, .passage');
                if(!p || !p.innerText.trim()) return 0;
                let text=p.innerText;
                let link=p.querySelector('tw-link,a,button');
                if(!window._tapped){if(!link) return 0; window._tapped=true;link.click()}
                return text.length;
                """;
            case "storage" -> "return window.check || 0;";
            case "ink" -> """
                let story = document.querySelector('#story'), link=story?.querySelector('p.choice a');
                if (!story) return 0;
                let len=story.innerText.length;
                if(!window._tapped){if(!link) return 0; window._tapped=true;link.click()}
                return len;
                """;
            default -> """
                let start=[...document.querySelectorAll('[data-action="start"]')].find(el=>el.offsetWidth);
                if(!window._tapped){if(!start) return 0; window._tapped=true; start.click(); return 1}
                let el=document.querySelector('text-box, #text, [data-component="text-box"], .text-box, #game p');
                let len=el?.innerText.trim().length;
                return len>1 ? len : 0;
                """;
        };
        browser.evaluateJavascript("(()=>{" + js + "})()", result -> {
            if (result != null && !result.equals("null") && !result.equals("0")) {
                if (phase == 0) {
                    phase = 1;
                    previous = result;
                    if (type.equals("bitsy")) {
                        browser.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER));
                        browser.postDelayed(() -> browser.dispatchKeyEvent(
                            new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_ENTER)), 120);
                    }
                    if (type.equals("storage")) browser.reload();
                } else if (!previous.equals(result)) {
                    log("PASS " + name + " " + type + " " + previous + " -> " + result);
                    next();
                    return;
                }
            }
            if (++retries < 38) later();
            else browser.evaluateJavascript("JSON.stringify([document.readyState,document.body.innerText.length,"
                + "[...document.querySelectorAll('body *')].filter(e=>e.offsetWidth).slice(-12)"
                + ".map(e=>e.tagName+'#'+e.id)])", info -> {
                    log("FAIL " + name + " " + type + " phase=" + phase + " " + info);
                    next();
                });
        });
    }
}
