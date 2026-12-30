from arm import *
from playwright.sync_api import sync_playwright

with sync_playwright() as pw:
    br = pw.chromium.launch(executable_path="/usr/bin/chromium", args=["--no-sandbox"])
    page = br.new_page(viewport={"width": 390, "height": 844})
    page.set_default_timeout(3400)
    page.on("pageerror", lambda e: print(e))

    def respond(route):
        req = route.request
        h, b = request(
            req.url.split("http://board")[1],
            req.post_data or ("" if req.method == "POST" else None),
        )
        if b"gzip" in h:
            b = gzip.decompress(b)
        route.fulfill(
            status=int(h.split()[1]),
            body=b,
            content_type="text/html; charset=utf-8"
            if b"html" in h
            else "application/json",
        )

    page.route("http://board/**", respond)
    page.goto("http://board/")
    page.locator(".tile").first.wait_for()
    assert page.locator(".tile").count() == 16
    assert page.locator(".tile:disabled").count() == 2
    page.locator(".tile").first.click()
    page.locator(".live").wait_for()
    assert get("relay_state", 2) == 1
    page.get_by_text("Tout couper").click()
    page.locator(".live").wait_for(state="detached")
    page.locator("nav button").nth(1).click()
    page.locator("#f0").fill("Entrée")
    page.get_by_text("Enregistrer").click()
    page.get_by_text("Enregistré", exact=True).wait_for()
    assert "RAM statique" in page.locator("#monitor").inner_text()
    page.on("dialog", lambda dialog: dialog.accept())
    for n in (7, 8):
        page.locator("#view > select").select_option(str(n))
        assert page.locator("#f1").input_value() == "0"
        page.locator("#f1").select_option("1")
        page.get_by_text("Enregistrer", exact=True).click()
        page.get_by_text("Enregistré", exact=True).wait_for()
        assert page.locator("#f1").input_value() == "1"
    for i in (0, 1, 2, 3, 4):
        page.locator("nav button").nth(i).click()
        print(i, page.evaluate("document.documentElement.scrollWidth"))
    br.close()
