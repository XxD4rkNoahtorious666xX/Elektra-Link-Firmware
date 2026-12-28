"""Optional browser smoke test: actual embedded HTML/CSS/JS with mock API.
Requires playwright and a local Chromium (or set CHROMIUM path).
No ESP or external network is used.
"""
import copy
import json
import os
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]/"web"
def main():
    from playwright.sync_api import sync_playwright
    config={"schema":2,"name":"E-Link test","hostname":"elink-test","ssid":"Test","hasWifiPassword":True,
        "adminEnabled":False,"hasAdminPassword":False,"elinkId":"ESP-Test","searchPort":25001,"elinkPort":15000,
        "targets":[{"key":"sound","name":"Lyd","transport":"elink","peer":"Sound","hasToken":True},
                   {"key":"light","name":"Lys","transport":"tcp","ip":"192.168.1.3","port":12000}],
        "inputs":[{"name":"Knapp 1","pin":0,"mode":"press","debounce":35,"hold":800,
                   "press":["qlc_input",["/button1",255]],"longPress":None,"targets":["sound"]}]}
    saves=[]
    def route(r):
        nonlocal config
        path=r.request.url.split("http://elink.test",1)[1]
        if path=="/api/config":
            if r.request.method=="POST":
                config=copy.deepcopy(r.request.post_data_json);saves.append(config)
                for t in config["targets"]:t.pop("token",None)
                r.fulfill(json={"ok":True,"restart":False,"hostname":"elink-test"})
            else:r.fulfill(json=config)
        elif path=="/api/status":
            r.fulfill(json={"name":config["name"],"chip":"ESP32","version":"0.4.0","connected":True,
                "ssid":"Test","ip":"192.168.1.10","rssi":-45,"uptime":200,"ap":False,"adminEnabled":False,
                "apName":"E-Link-test","pins":[0,4,13,23],"log":[],
                "inputs":[{"pin":i["pin"],"name":i["name"],"down":False,"targetCount":len(i["targets"])} for i in config["inputs"]],
                "targets":[{"key":t["key"],"name":t["name"],"transport":t["transport"],
                   "destination":t.get("peer",t.get("ip","")+":"+str(t.get("port",12000))),
                   "state":"connected" if t["transport"]=="elink" else "ready",
                   "connected":t["transport"]=="elink"} for t in config["targets"]]})
        elif path=="/api/test":
            r.fulfill(json={"ok":True,"accepted":1,"total":2})
        elif path in ("/","/app.js","/style.css"):
            name="index.html" if path=="/" else path[1:]
            r.fulfill(body=(ROOT/name).read_bytes(),content_type={"index.html":"text/html","app.js":"application/javascript","style.css":"text/css"}[name])
        else:r.fulfill(status=404)
    with sync_playwright() as p:
        browser=p.chromium.launch(executable_path=os.environ.get("CHROMIUM","/usr/bin/chromium"),headless=True,args=["--no-sandbox"])
        page=browser.new_page(viewport={"width":1100,"height":800})
        errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
        page.route("http://elink.test/**",route)
        page.goto("http://elink.test/")
        page.get_by_role("heading",name="Målstatus").wait_for()
        page.get_by_role("button",name="Innganger",exact=True).click()
        pick=page.locator(".targetchoice").filter(has_text="Lys").locator("input")
        pick.check()
        page.get_by_text("2 valgt · samme kommando til alle").wait_for()
        page.get_by_role("button",name="Lagre innstillinger").click()
        page.get_by_text("Innstillingene er lagret på ESP-en.").wait_for()
        assert saves[-1]["inputs"][0]["targets"]==["sound","light"]
        page.get_by_role("button",name="Test lagret kommando").click()
        page.get_by_text("Lagt i kø til 1 av 2 mål.",exact=False).wait_for()
        page.get_by_role("button",name="Mål",exact=True).click()
        page.get_by_role("button",name="+ Legg til mål",exact=True).click()
        page.get_by_label("Navn",exact=True).last.fill("Bar")
        page.get_by_label("Mottakerens E-Link-ID",exact=True).last.fill("Bar-Peer")
        page.get_by_role("button",name="Til innganger").click()
        page.locator(".targetchoice").filter(has_text="Bar").locator("input").check()
        page.get_by_text("3 valgt · samme kommando til alle").wait_for()
        page.get_by_role("button",name="Mål",exact=True).click()
        page.on("dialog",lambda d:d.accept())
        page.locator("article.card").filter(has=page.get_by_role("heading",name="Lys",exact=True)).get_by_role("button",name="Fjern").click()
        page.get_by_role("button",name="Til innganger").click()
        page.get_by_text("2 valgt · samme kommando til alle").wait_for()
        page.get_by_role("button",name="Lagre innstillinger").click()
        page.get_by_text("Innstillingene er lagret på ESP-en.").wait_for()
        assert len(saves[-1]["targets"])==2
        assert len(saves[-1]["inputs"][0]["targets"])==2 and "light" not in saves[-1]["inputs"][0]["targets"]
        assert not errors,errors
        browser.close()
    print("Web UI: mixed targets, add, assign, partial send, remove and save passed.")
if __name__=="__main__":main()
