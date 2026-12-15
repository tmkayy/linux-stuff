#!/usr/bin/env python3
"""Build Look Builder presets (.ecpreset) for EffectCraft and render a preview of each.

usage: make_presets.py <look_builder.wasm> <out-dir> [preview-image]
Each look is saved as "Look Builder - <name>.ecpreset" in <out-dir>; the preset holds a whole
Look Builder effect with the look's settings, renamed to the look's name.
"""
import json, os, subprocess, sys

LOOKS = {
    "Teal & Orange": dict(sh_amount=70, hl_amount=60, contrast=20, saturation=110, film_shoulder=30),
    "Golden Hour": dict(wb_temp=45, wb_tint=8, hl_color=[1, 0.75, 0.35, 1], hl_amount=50, diff_amount=20,
                        diff_size=6, film_shoulder=40, saturation=110),
    "Blue Night": dict(exp_stops=-0.6, wb_temp=-55, sh_color=[0.2, 0.35, 0.8, 1], sh_amount=60, contrast=25,
                       saturation=80, vig_amount=45),
    "Silver Wash": dict(saturation=45, contrast=45, film_shoulder=35, cv_shadow=-10, grain_amount=15),
    "Faded Film": dict(cv_black=30, cv_white=-10, saturation=85, film_shoulder=50, grain_amount=30,
                       sh_color=[0.35, 0.5, 0.55, 1], sh_amount=30, hl_color=[1, 0.85, 0.65, 1], hl_amount=30),
    "Soft Dream": dict(diff_amount=60, diff_size=9, diff_hl=30, exp_stops=0.2, contrast=-15,
                       hl_color=[1, 0.8, 0.85, 1], hl_amount=35, saturation=105),
    "Noir": dict(saturation=0, contrast=60, vig_amount=60, grain_amount=35, cv_shadow=-15),
    "Old Print": dict(saturation=0, mid_color=[1, 0.78, 0.5, 1], mid_amount=60, sh_color=[0.5, 0.32, 0.2, 1],
                      sh_amount=50, hl_color=[1, 0.92, 0.78, 1], hl_amount=40, cv_black=15, vig_amount=50,
                      grain_amount=40, film_shoulder=40),
    "Neon Night": dict(saturation=150, vibrance=40, contrast=35, sh_color=[0.6, 0.2, 0.9, 1], sh_amount=60,
                       hl_color=[0.3, 0.9, 1, 1], hl_amount=50, diff_amount=30, ca_amount=2),
    "Digital Green": dict(saturation=40, wb_tint=-70, mid_color=[0.45, 1, 0.5, 1], mid_amount=80, contrast=40,
                          sh_color=[0.1, 0.45, 0.25, 1], sh_amount=70, hl_color=[0.75, 1, 0.75, 1], hl_amount=50,
                          grain_amount=20),
    "Anime Pop": dict(saturation=125, vibrance=30, contrast=15, cv_mid=15, diff_amount=15, diff_size=4,
                      hl_color=[1, 0.9, 0.8, 1], hl_amount=20),
    "Manga Cinematic": dict(sh_amount=50, hl_amount=40, contrast=20, diff_amount=25, diff_size=5, vig_amount=35,
                            ca_amount=1.5, film_shoulder=40),
    "Pastel Wash": dict(exp_stops=0.3, cv_black=30, contrast=-25, saturation=75, hl_color=[1, 0.85, 0.9, 1],
                        hl_amount=25),
    "Sunset Sky": dict(grad_color=[1, 0.55, 0.3, 1], grad_exp=-0.4, grad_pos=10, grad_soft=60, wb_temp=25,
                       hl_amount=40, vig_amount=30),
}


def cli(*args):
    r = subprocess.run(["effectcraft-cli", "--empty", "run", *args], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"effectcraft-cli failed:\n{r.stdout[-2000:]}\n{r.stderr[-2000:]}")
    return r.stdout


def main():
    wasm, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    preview = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else None
    os.makedirs(out, exist_ok=True)
    load = ["effect.plugins.load", json.dumps({"path": wasm})]
    for name, vals in LOOKS.items():
        path = os.path.join(out, f"Look Builder - {name}.ecpreset")
        args = load + ["comp.new", json.dumps({"name": "T", "width": 320, "height": 180, "frameRate": 24,
                                               "duration": 1, "open": True}),
                       "layer.newAdjustment", json.dumps({"name": "G"}),
                       "effect.apply", json.dumps({"effect": "org.local.look-builder", "layers": ["G"]})]
        for k, v in vals.items():
            args += ["prop.set", json.dumps({"layer": "G", "path": f"effects/#1/{k}", "value": v})]
        # select the whole effect (its group uid) and save it
        args += ["layer.tree", json.dumps({"layer": "G"})]
        out_tree = cli(*args)
        uid = find_effect_uid(out_tree)
        args = args[:-2] + ["prop.select", json.dumps({"layer": "G", "prop": uid}),
                            "anim.savePreset", json.dumps({"path": path, "name": f"Look Builder - {name}"})]
        cli(*args)
        with open(path) as f:
            preset = json.load(f)
        assert len(preset["effects"]) == 1, path
        preset["effects"][0]["name"] = f"Look Builder ({name})"
        with open(path, "w") as f:
            json.dump(preset, f, indent=1)
        print("saved", os.path.basename(path))
        if preview:
            img = os.path.join(out, "previews", f"{name}.png")
            os.makedirs(os.path.dirname(img), exist_ok=True)
            cli(*load, "file.import", json.dumps({"paths": [preview], "newComp": True}),
                "layer.newAdjustment", json.dumps({"name": "G"}),
                "anim.applyPreset", json.dumps({"path": path, "layers": ["G"]}),
                "comp.saveFrameAs", json.dumps({"path": img, "transparent": False}))


def find_effect_uid(text):
    """The uid of the Look Builder group in the last JSON object that layer.tree printed."""
    dec = json.JSONDecoder()
    objs, i = [], 0
    while True:
        j = text.find("{", i)
        if j < 0:
            break
        try:
            o, end = dec.raw_decode(text, j)
            objs.append(o)
            i = end
        except ValueError:
            i = j + 1

    def walk(o):
        if isinstance(o, dict):
            if o.get("match") == "org.local.look-builder" or o.get("matchName") == "org.local.look-builder":
                return o.get("uid")
            for v in o.values():
                u = walk(v)
                if u is not None:
                    return u
        elif isinstance(o, list):
            for v in o:
                u = walk(v)
                if u is not None:
                    return u
        return None

    for o in reversed(objs):
        u = walk(o)
        if u is not None:
            return u
    sys.exit("could not find the effect uid in layer.tree output")


if __name__ == "__main__":
    main()
