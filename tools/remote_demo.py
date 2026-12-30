#!/usr/bin/env python3
"""The remote screen's demo: its data, and the one-file page (docs/remote.md, "The demo").

  python3 tools/remote_demo.py capture http://127.0.0.1:8080
      Asks a running GigRig (Remote screen switched on, or started with GIGRIG_REMOTE=8080) for
      its state with each song loaded in turn, and writes remote/demo-data.js. Run it on a
      machine that has the songs and presets the demo should show. It loads every song, so
      never run it against a rig that is in use.

  python3 tools/remote_demo.py top-up http://127.0.0.1:8080
      For when RemoteApi::state gains a part and the self-test says the demo lacks it, and the
      machine at hand does not have Tom's songs: keeps everything remote/demo-data.js has and
      adds only the parts it lacks, from a running GigRig (any one, a fresh install will do).
      It also adds the description of every effect "Add effect" offers, by adding each to
      the first chain for a moment, so never run it against a rig that is in use. And where the
      app now describes an effect differently (a setting gained, renamed, a range widened), the
      demo's description of it is replaced, as are the names of the record points.

  python3 tools/remote_demo.py build out.html
      Joins remote/index.html and its files into one file with no outside links, set to run
      as the demo only: the page to publish or to open straight from a disk.

  python3 tools/remote_demo.py board out.html
      The same demo inside a frame the size of the board's 8 inch screen, shrunk to fit, with a
      pretend Adjust knob under it: the board screen demo, for looking at the layout on a phone.

  Either of the last two takes one more word, the path of a "Gear names.txt" (docs/remote.md, "Real names on the
  faces"): the page then prints those names on the gear, as the rig does from Tom's own file, and draws the makers'
  logos from a folder "Gear logos" beside it (src/GearNames.h). Only ever for a page Tom publishes for himself: the
  names and logos are never written into the repository.

Only Python's own library is used.
"""
import base64, json, pathlib, re, sys, urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent / "remote"


def ask(base, path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(urllib.request.Request(base + path, data=data), timeout=20) as r:
        return json.loads(r.read().decode())


def capture(base):
    first = ask(base, "/api/state")["s"]
    songs, fx_sets = [], []
    types = dict(first["types"])

    def fx_index(effects):
        text = json.dumps(effects, sort_keys=True)
        if text not in fx_sets:
            fx_sets.append(text)
        return fx_sets.index(text)

    for i, song in enumerate(first["songs"]):
        answer = ask(base, "/api/cmd", {"op": "song.load", "index": i})
        if not answer.get("ok"):
            sys.exit(f"The rig would not load song {i}: {answer}")
        s = ask(base, "/api/state")["s"]
        types.update(s["types"])
        songs.append({"layout": s["layout"], "layoutOwn": s["layoutOwn"], "layoutWords": s["layoutWords"], "songStatus": s["songStatus"],
                      "songProblems": s["songProblems"], "switches": s["switches"], "fx": fx_index(s["effects"])})

    start = next((i for i, s in enumerate(first["songs"]) if s["name"] == "Wicked Game"), 0)
    ask(base, "/api/cmd", {"op": "song.load", "index": start})
    state = ask(base, "/api/state")["s"]
    state["types"] = types
    state["songNote"] = ""
    state["gearNames"] = []         # Tom's own names and logos stay out of the repository's demo data (src/GearNames.h)
    state["gearLogos"] = []
    data = {"state": state, "songs": songs, "fxSets": [json.loads(t) for t in fx_sets]}
    text = json.dumps(data, separators=(",", ":"), ensure_ascii=False)
    (ROOT / "demo-data.js").write_text(
        "/* The demo's copy of a real rig's state. MADE BY tools/remote_demo.py capture: do not edit by hand. */\n"
        "window.GIGRIG_DEMO = " + text + ";\n"
        "window.GIGRIG_DEMO.songs.forEach(function (s) { s.effects = window.GIGRIG_DEMO.fxSets[s.fx]; });\n", encoding="utf-8")
    print(f"Wrote remote/demo-data.js: {len(first['songs'])} songs, {len(fx_sets)} different sets of sounds, {len(text) // 1024} KB")


HEAD = "/* The demo's copy of a real rig's state. MADE BY tools/remote_demo.py capture: do not edit by hand. */\n"
TAIL = "window.GIGRIG_DEMO.songs.forEach(function (s) { s.effects = window.GIGRIG_DEMO.fxSets[s.fx]; });\n"


# Lists that grow when the app gains one more of something (a mixer channel, an output). Only these
# are lengthened by top-up; other lists (songs, chains) are Tom's own and stay as captured.
GROWING = {"mixer.channels", "mixer.outputs", "switches"}     # switches: the board's own six (2 Dec 2026)


def top_up(base):
    path = ROOT / "demo-data.js"
    text = path.read_text(encoding="utf-8")
    data = json.loads(text.split("window.GIGRIG_DEMO = ", 1)[1].rsplit(";\nwindow.GIGRIG_DEMO.songs", 1)[0])
    real = ask(base, "/api/state")["s"]
    added = []

    def fill(have, new, where):
        for key, value in new.items():
            if key in ("v", "t"):
                continue        # an effect's settings, keyed by ids that differ from effect to effect
            if key not in have:
                have[key] = value
                added.append(where + key)
            elif isinstance(value, dict) and isinstance(have[key], dict) and where + key != "types":
                fill(have[key], value, where + key + ".")
            elif isinstance(value, list) and value and isinstance(value[0], dict) and isinstance(have[key], list):
                for i, item in enumerate(have[key]):
                    if isinstance(item, dict):
                        fill(item, value[i] if i < len(value) and isinstance(value[i], dict) else value[0], where + key + "[].")
                # The mixer gained a channel and outputs (29 Nov 2026): the demo takes the new ones as the app has them.
                if where + key in GROWING and len(value) > len(have[key]):
                    have[key].extend(value[len(have[key]):])
                    added.append(where + key + " (more of them)")

    fill(data["state"], real, "")

    # Every effect that can be added needs its description (its name and settings) in "types".
    types, described = data["state"]["types"], 0
    for entry in real.get("fxCatalogue", []):
        was = types.get(entry["id"])
        before = len(ask(base, "/api/state")["s"]["effects"]["chains"][0]["slots"])
        if not ask(base, "/api/cmd", {"op": "fx.add", "chain": 0, "type": entry["id"]}).get("ok"):
            sys.exit(f"The rig would not add {entry['id']} to describe it.")
        seen = ask(base, "/api/state")["s"]["types"]
        ask(base, "/api/cmd", {"op": "fx.remove", "chain": 0, "slot": before})
        if entry["id"] in seen and seen[entry["id"]] != was:
            types[entry["id"]] = seen[entry["id"]]
            described += 1

    # The recording mix's master chain is the app's own fixed row of blocks, not Tom's set-up (28 Dec 2026): when the app's
    # row is not the demo's (a block added), the demo takes the app's chain and its order whole, with every description.
    try:
        rec, real_rec = data["state"]["mixer"]["rec"], real["mixer"]["rec"]
        if [b["type"] for b in rec["chain"]] != [b["type"] for b in real_rec["chain"]]:
            for key in ("chain", "order", "orderStd"):
                if key in real_rec:
                    rec[key] = real_rec[key]
            added.append("mixer.rec.chain (the master chain as the app has it)")
        for b in real_rec["chain"]:
            if b["type"] in real["types"] and types.get(b["type"]) != real["types"][b["type"]]:
                types[b["type"]] = real["types"][b["type"]]
                described += 1
    except KeyError:
        pass

    # Word lists that are the app's own and not Tom's set-up follow the app (the record points' names).
    try:
        if data["state"]["mixer"]["rec"]["points"] != real["mixer"]["rec"]["points"]:
            data["state"]["mixer"]["rec"]["points"] = real["mixer"]["rec"]["points"]
            added.append("mixer.rec.points (reworded)")
    except KeyError:
        pass

    # A block the app has swapped in an output's chain (28 Dec 2026: the tape machine became the saturator) follows the
    # app: same place in the chain, the app's own starting settings.
    try:
        for have, new in zip(data["state"]["mixer"]["outputs"], real["mixer"]["outputs"]):
            for i, block in enumerate(new["chain"]):
                if i < len(have["chain"]) and have["chain"][i]["type"] != block["type"]:
                    added.append(f"mixer output block {have['chain'][i]['type']} -> {block['type']}")
                    have["chain"][i] = block
    except KeyError:
        pass

    # The same for a channel's strip (28 Dec 2026: warmth became the saturator, off).
    try:
        for have, new in zip(data["state"]["mixer"]["channels"], real["mixer"]["channels"]):
            for i, block in enumerate(new["strip"]):
                if i < len(have["strip"]) and have["strip"][i]["type"] != block["type"]:
                    added.append(f"mixer channel block {have['strip'][i]['type']} -> {block['type']}")
                    have["strip"][i] = block
    except KeyError:
        pass

    # What can be added, and what a mixer effect slot offers, is the app's own list and not Tom's set-up: it follows the
    # app whole (28 Dec 2026: the demo still offered the first, simple plate and none of that week's studio units).
    if real.get("fxCatalogue") and data["state"].get("fxCatalogue") != real["fxCatalogue"]:
        data["state"]["fxCatalogue"] = real["fxCatalogue"]
        added.append("fxCatalogue (the app's list)")

    # A mixer effect slot that holds the first, simple plate opens with the steel plate in the app, and one that holds the
    # simple room or hall with the classic digital reverb (28 Dec 2026), so the demo's does too: the app's own unit as a
    # fresh rig has it.
    try:
        for old, new in (("plate", "steelplate"), ("room", "classicverb"), ("hall", "classicverb")):
            unit = next((block for fx in real["mixer"]["fx"] for block in fx["effect"] if block["type"] == new), None)
            for fx in data["state"]["mixer"]["fx"]:
                for i, block in enumerate(fx["effect"]):
                    if block["type"] == old and unit is not None:
                        fx["effect"][i] = json.loads(json.dumps(unit))
                        added.append(f"mixer effect slot: {old} -> {new}")
    except KeyError:
        pass

    # An in-ear channel's own reverb is the steel plate too (28 Dec 2026): its two figures are now the plate's Mix
    # (0 to 100) and its time in seconds, so a demo channel still on the first plate's scale (a decay of 0 to 10 with an
    # amount of 10 or less) takes the app's.
    try:
        for have, new in zip(data["state"]["mixer"]["channels"], real["mixer"]["channels"]):
            old, now = have.get("iemVerb"), new.get("iemVerb")
            if old and now and old.get("amount", 0) <= 10 and (old.get("amount"), old.get("decay")) != (now["amount"], now["decay"]):
                old["amount"], old["decay"] = now["amount"], now["decay"]
                added.append("in-ear reverb on the steel plate's scale")
    except KeyError:
        pass

    # An effect whose description changed in the app (a setting gained, a range widened) is described afresh.
    refreshed = []
    for kind, facts in ask(base, "/api/state")["s"]["types"].items():
        if kind in types and types[kind] != facts:
            types[kind] = facts
            refreshed.append(kind)

    out = json.dumps(data, separators=(",", ":"), ensure_ascii=False)
    path.write_text(HEAD + "window.GIGRIG_DEMO = " + out + ";\n" + TAIL, encoding="utf-8")
    print(f"Topped up remote/demo-data.js: added {sorted(set(added)) or 'nothing'}, described {described} more effects, "
          f"described afresh {sorted(refreshed) or 'none'}, {len(out) // 1024} KB")


def gear_names(path):
    """Reads a "Gear names.txt" the way src/GearNames.h does: id = name | small line | maker's line | look (an amp capture's)."""
    names = {}
    for line in pathlib.Path(path).read_text(encoding="utf-8").splitlines():
        line = line.split("#")[0].strip()
        if "=" not in line:
            continue
        key, rest = line.split("=", 1)
        parts = [p.strip()[:40] for p in rest.split("|")] + ["", "", "", ""]
        if key.strip() and parts[0]:
            names[key.strip()] = {"id": key.strip(), "name": parts[0], "sub": parts[1], "brand": parts[2]}
            if parts[3]:
                names[key.strip()]["look"] = parts[3].lower()[:20]
    return list(names.values())


def gear_logos(names_path):
    """The makers' logos in the folder "Gear logos" beside a "Gear names.txt", read the way src/GearNames.h reads them:
    the viewBox, each path's d (numbers and path letters only) and its fill when that is a plain colour."""
    folder = pathlib.Path(names_path).parent / "Gear logos"
    logos = []
    for f in sorted(folder.glob("*.svg")) if folder.is_dir() else []:
        text = f.read_text(encoding="utf-8", errors="replace")
        box = re.search(r'<svg[^>]*\sviewBox="([0-9.+\-eE ,]+)"', text)
        if not box or len(re.split(r"[ ,]+", box.group(1).strip())) != 4:
            continue
        ds, fills = [], []
        for tag in re.findall(r"<path[^>]*>", text):
            d = re.search(r'\sd="([^"]*)"', tag)
            if d and d.group(1) and re.fullmatch(r"[0-9.,+\- eEMmLlHhVvCcSsQqTtAaZz\s]+", d.group(1)):
                fill = re.search(r'\sfill="(#[0-9a-fA-F]{3}(?:[0-9a-fA-F]{3})?)"', tag)
                ds.append(" ".join(d.group(1).split()))
                fills.append(fill.group(1) if fill else "")
        if ds:
            logos.append({"brand": f.stem[:40], "box": box.group(1).strip(), "d": ds, "fill": fills})
    return logos[:24]


def build(out, board=False, names=None, logos=None):
    page = (ROOT / "index.html").read_text(encoding="utf-8")
    body = re.search(r"<body>(.*)</body>", page, re.S).group(1)
    title = re.search(r"<title>.*?</title>", page, re.S).group(0)

    def script(m):
        code = (ROOT / m.group(1)).read_text(encoding="utf-8").replace("</script", "<\\/script")
        return "<script>\n" + code + "\n</script>"

    body = re.sub(r'<script src="([^"]+)"></script>', script, body)
    # The loading screen's logo goes in whole, as the demo is one file.
    body = body.replace('src="logo.png"', 'src="data:image/png;base64,' + base64.b64encode((ROOT / "logo.png").read_bytes()).decode() + '"')
    body = body.replace("<script>GR.start();</script>", "<script>window.GIGRIG_DEMO_ONLY = true;"
                        + (" window.GIGRIG_BOARD = true;" if board else "")
                        + (" window.GIGRIG_GEAR_NAMES = " + json.dumps(names).replace("</", "<\\/") + ";" if names else "")
                        + (" window.GIGRIG_GEAR_LOGOS = " + json.dumps(logos).replace("</", "<\\/") + ";" if logos else "") + " GR.start();</script>")
    css = "".join((ROOT / name).read_text(encoding="utf-8") for name in re.findall(r'<link rel="stylesheet" href="([^"]+)">', page))
    html = title + '\n<meta name="claude:viewport-fit-sides" content="cover">\n<style>\n' + css + "\n</style>\n" + body.strip() + "\n"
    if board:
        return html
    pathlib.Path(out).write_text(html, encoding="utf-8")
    print(f"Wrote {out}: {len(html) // 1024} KB")


def build_board(out, names=None, logos=None):
    """The demo inside a frame the size of the board's 8 inch screen (1024 x 640 points, as linux/board-screen.sh
    shows it), shrunk to fit whatever opens it, with a pretend Adjust knob underneath: for looking at the board's
    layout on a phone. The page inside is exactly the demo, so it lays itself out as it would on the board."""
    inner = build(None, board=True, names=names, logos=logos)
    inner = "<!doctype html><html lang='en'><head><meta charset='utf-8'><meta name='viewport' content='width=1024'>" + inner + "</html>"
    escaped = inner.replace("&", "&amp;").replace('"', "&quot;")
    html = """<title>Board screen demo</title>
<meta name="claude:viewport-fit-sides" content="cover">
<style>
:root { color-scheme: dark; --bg: #0b0e12; --fg: #e8edf2; --muted: #95a1af; --line: #2a333e; --accent: #f2a93b; }
html, body { margin: 0; height: 100%; background: var(--bg); color: var(--fg); font: 14px/1.4 system-ui, sans-serif; }
body { display: flex; flex-direction: column; align-items: center; gap: 10px; padding-block: 10px; padding-left: max(16px, env(safe-area-inset-left, 0px));
       padding-right: max(16px, env(safe-area-inset-right, 0px)); box-sizing: border-box; }
.bezel { background: #050607; border: 1px solid var(--line); border-radius: 14px; padding: 10px; box-shadow: 0 10px 30px #000a; }
.fit { position: relative; overflow: hidden; }
iframe { position: absolute; left: 0; top: 0; width: 1024px; height: 640px; border: 0; transform-origin: 0 0; background: #11151a; }
.knob { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; justify-content: center; }
.knob button { min-width: 64px; min-height: 48px; border-radius: 999px; border: 1px solid var(--line); background: #1e252e; color: var(--fg); font: 600 15px system-ui; }
.knob button:active { background: var(--accent); color: #1a1203; }
.knob span { color: var(--muted); font-weight: 700; letter-spacing: .05em; text-transform: uppercase; font-size: 12px; }
p { margin: 0; color: var(--muted); max-width: 640px; text-align: center; }
@media (orientation: landscape) and (max-height: 560px) {
  body { flex-direction: row; justify-content: center; padding-block: 6px; }
  .knob { flex-direction: column; flex-wrap: nowrap; } p { display: none; } .bezel { padding: 6px; }
}
</style>
<div class="bezel"><div class="fit" id="fit"><iframe id="screen" title="The board's screen" srcdoc="__INNER__"></iframe></div></div>
<div class="knob"><button data-adj="-1" aria-label="Adjust anticlockwise">&#x21BA;</button><span>Adjust</span><button data-adj="1" aria-label="Adjust clockwise">&#x21BB;</button><button data-push="1">Push</button></div>
<p>The board's 8 inch screen, drawn to scale (1024 x 640 points). Turn a phone on its side for a bigger view. Tap a fader or a setting, then turn Adjust. This is the demo: nothing reaches a rig.</p>
<script>
const frame = document.getElementById ('screen'), fit = document.getElementById ('fit');
function size() {
  const side = window.innerWidth > window.innerHeight && window.innerHeight <= 560;
  const room = side ? Math.min (window.innerWidth - 120, (window.innerHeight - 26) * 1.6) : Math.min (window.innerWidth - 52, (window.innerHeight - 150) * 1.6);
  const s = Math.max (0.25, Math.min (1.25, room / 1024));
  frame.style.transform = 'scale(' + s + ')';
  fit.style.width = Math.round (1024 * s) + 'px'; fit.style.height = Math.round (640 * s) + 'px';
}
window.addEventListener ('resize', size); size();
document.querySelectorAll ('[data-adj]').forEach ((b) => b.addEventListener ('click', () => frame.contentWindow.postMessage ({ adjust: Number (b.dataset.adj) }, '*')));
document.querySelector ('[data-push]').addEventListener ('click', () => frame.contentWindow.postMessage ({ push: true }, '*'));
</script>
""".replace("__INNER__", escaped)
    pathlib.Path(out).write_text(html, encoding="utf-8")
    print(f"Wrote {out}: {len(html) // 1024} KB")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "capture":
        capture(sys.argv[2].rstrip("/"))
    elif len(sys.argv) == 3 and sys.argv[1] == "top-up":
        top_up(sys.argv[2].rstrip("/"))
    elif len(sys.argv) in (3, 4) and sys.argv[1] == "build":
        build(sys.argv[2], names=gear_names(sys.argv[3]) if len(sys.argv) == 4 else None,
              logos=gear_logos(sys.argv[3]) if len(sys.argv) == 4 else None)
    elif len(sys.argv) in (3, 4) and sys.argv[1] == "board":
        build_board(sys.argv[2], names=gear_names(sys.argv[3]) if len(sys.argv) == 4 else None,
                    logos=gear_logos(sys.argv[3]) if len(sys.argv) == 4 else None)
    else:
        sys.exit(__doc__)
