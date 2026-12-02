#!/usr/bin/env python3
import base64
import glob
import json
import os
import re
import shutil
import signal
import subprocess
import sys

CONFIG_DIR = os.path.expanduser("~/.config/we-scene-engine")


def find_engine_bin() -> str:
    env_bin = os.environ.get("WE_SCENE_ENGINE_BIN", "").strip()
    if env_bin:
        return os.path.expanduser(env_bin)
    in_path = shutil.which("we-scene-engine")
    if in_path:
        return in_path
    for cand in (
        "~/.local/bin/we-scene-engine",
        "/usr/local/bin/we-scene-engine",
        "/usr/bin/we-scene-engine",
        "~/workspace/we-scene-engine/build/we-scene-engine",
    ):
        p = os.path.expanduser(cand)
        if os.path.isfile(p) and os.access(p, os.X_OK):
            return p
    return "we-scene-engine"


def strip_html(text: str) -> str:
    return re.sub(r"<[^>]+>", "", str(text or "")).strip()


def find_preview(folder: str) -> str:
    for name in ("preview.jpg", "preview.png", "preview.gif"):
        p = os.path.join(folder, name)
        if os.path.exists(p):
            return p
    return ""


def cmd_list(workshop_dir: str):
    workshop_dir = os.path.expanduser(workshop_dir or "").strip()
    if not workshop_dir:
        for cand in (
            "~/.local/share/Steam/steamapps/workshop/content/431960",
            "~/.steam/steam/steamapps/workshop/content/431960",
            "~/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/workshop/content/431960",
        ):
            expanded = os.path.expanduser(cand)
            if os.path.isdir(expanded):
                workshop_dir = expanded
                break
    items = []
    if os.path.isdir(workshop_dir):
        for d in sorted(glob.glob(os.path.join(workshop_dir, "*"))):
            if not os.path.isdir(d):
                continue
            pj = os.path.join(d, "project.json")
            if not os.path.exists(pj):
                continue
            try:
                j = json.load(open(pj, encoding="utf-8", errors="ignore"))
            except Exception:
                continue
            wtype = str(j.get("type", "")).lower()
            if wtype != "scene":
                continue
            if not (os.path.exists(os.path.join(d, "scene.pkg")) or os.path.exists(os.path.join(d, "scene.json"))):
                continue
            items.append({
                "id": os.path.basename(d),
                "title": j.get("title", os.path.basename(d)),
                "path": d,
                "preview": find_preview(d),
            })
    print(json.dumps(items, ensure_ascii=False))


def saved_props_path(wallpaper_path: str) -> str:
    wallpaper_path = os.path.expanduser(wallpaper_path or "")
    folder = wallpaper_path if os.path.isdir(wallpaper_path) else os.path.dirname(wallpaper_path)
    wid = re.sub(r"[^A-Za-z0-9_-]", "_", os.path.basename(folder.rstrip("/")) or "default")
    d = os.path.join(CONFIG_DIR, "saved_props")
    os.makedirs(d, exist_ok=True)
    return os.path.join(d, f"{wid}.json")


def cmd_save_props(wallpaper_path: str, props_b64: str):
    if not wallpaper_path:
        return
    try:
        raw = base64.b64decode(props_b64).decode("utf-8") if props_b64 else "{}"
        obj = json.loads(raw)
        if not isinstance(obj, dict):
            obj = {}
    except Exception:
        obj = {}
    sp = saved_props_path(wallpaper_path)
    with open(sp, "w", encoding="utf-8") as f:
        json.dump(obj, f, ensure_ascii=False, indent=2)
    print(sp)


def cmd_reset_props(wallpaper_path: str):
    if not wallpaper_path:
        return
    sp = saved_props_path(wallpaper_path)
    if os.path.exists(sp):
        try:
            os.remove(sp)
        except Exception:
            pass
    print("OK")


def cmd_read_props(wallpaper_path: str):
    wallpaper_path = os.path.expanduser(wallpaper_path)
    folder = wallpaper_path if os.path.isdir(wallpaper_path) else os.path.dirname(wallpaper_path)
    pj = os.path.join(folder, "project.json")
    saved = {}
    sp = saved_props_path(wallpaper_path)
    if os.path.exists(sp):
        try:
            s = json.load(open(sp, encoding="utf-8"))
            if isinstance(s, dict):
                saved = s
        except Exception:
            pass
    result = {
        "title": os.path.basename(folder),
        "preview": find_preview(folder),
        "savedPath": sp,
        "savedOverrides": saved,
        "properties": [],
    }
    if os.path.exists(pj):
        try:
            j = json.load(open(pj, encoding="utf-8", errors="ignore"))
            result["title"] = j.get("title", result["title"])
            props = j.get("general", {}).get("properties", {})
            if isinstance(props, dict):
                ordered = sorted(
                    props.items(),
                    key=lambda kv: kv[1].get("order", 999999) if isinstance(kv[1], dict) else 999999,
                )
                for key, p in ordered:
                    if not isinstance(p, dict):
                        continue
                    ptype = str(p.get("type", "")).lower()
                    if ptype not in ("bool", "slider", "combo", "color", "textinput", "text", "group"):
                        continue
                    entry = {
                        "key": key,
                        "type": ptype,
                        "label": strip_html(p.get("text", key)) or key,
                        "value": p.get("value"),
                    }
                    if ptype == "slider":
                        entry["min"] = float(p.get("min", 0.0))
                        entry["max"] = float(p.get("max", 1.0))
                        entry["step"] = float(p.get("step", 0.01 if entry["max"] <= 2.0 else 1.0))
                    elif ptype == "combo":
                        opts = []
                        for opt in p.get("options", []):
                            if isinstance(opt, dict):
                                opts.append({
                                    "label": strip_html(opt.get("label", str(opt.get("value", "")))),
                                    "value": str(opt.get("value", "")),
                                })
                        entry["options"] = opts
                    result["properties"].append(entry)
        except Exception as e:
            result["error"] = str(e)
    print(json.dumps(result, ensure_ascii=False))


def pid_path(screen: str) -> str:
    safe = re.sub(r"[^A-Za-z0-9_-]", "_", screen or "default")
    return f"/tmp/we-scene-engine-{safe}.pid"


def stop_screen(screen: str):
    pp = pid_path(screen)
    if os.path.exists(pp):
        try:
            pid = int(open(pp).read().strip())
            os.kill(pid, signal.SIGTERM)
        except Exception:
            pass
        try:
            os.remove(pp)
        except Exception:
            pass


def cmd_start(wallpaper_path: str, fps: str, audio: str, props_b64: str, screen: str, width: str = "1920", height: str = "1080", mouse_port: str = "0"):
    stop_screen(screen)
    wallpaper_path = os.path.expanduser(wallpaper_path)
    if not wallpaper_path or not os.path.exists(wallpaper_path):
        return

    os.makedirs(CONFIG_DIR, exist_ok=True)
    safe = re.sub(r"[^A-Za-z0-9_-]", "_", screen or "default")
    props_file = os.path.join(CONFIG_DIR, f"active_props_{safe}.json")
    shm_dir = f"/dev/shm/we-scene-{safe}"
    os.makedirs(shm_dir, exist_ok=True)

    try:
        raw_props = base64.b64decode(props_b64).decode("utf-8") if props_b64 else "{}"
        json.loads(raw_props)
    except Exception:
        raw_props = "{}"
    with open(props_file, "w", encoding="utf-8") as f:
        f.write(raw_props)
    # Persist non-empty overrides per wallpaper so switching back restores them
    try:
        parsed = json.loads(raw_props)
        if isinstance(parsed, dict) and len(parsed) > 0:
            with open(saved_props_path(wallpaper_path), "w", encoding="utf-8") as sf:
                json.dump(parsed, sf, ensure_ascii=False, indent=2)
    except Exception:
        pass

    w = max(320, min(1920, int(float(width or "1920"))))
    h = max(240, min(1080, int(float(height or "1080"))))
    cmd = [
        find_engine_bin(),
        wallpaper_path,
        "--offscreen", shm_dir,
        "--width", str(w),
        "--height", str(h),
        "--fps", str(max(1, int(fps or "30"))),
        "--props", props_file,
    ]
    if str(audio) in ("0", "false", "False"):
        cmd.append("--no-audio")
    try:
        mp = int(mouse_port or "0")
        if mp > 0:
            cmd.extend(["--mouse-port", str(mp)])
    except Exception:
        pass

    log_file = open(f"/tmp/we-scene-engine-{safe}.log", "ab")
    proc = subprocess.Popen(
        cmd,
        stdout=log_file,
        stderr=log_file,
        stdin=subprocess.DEVNULL,
        start_new_session=True,
    )
    with open(pid_path(screen), "w", encoding="utf-8") as f:
        f.write(str(proc.pid))


def main():
    if len(sys.argv) < 2:
        return
    mode = sys.argv[1]
    if mode == "--list" and len(sys.argv) >= 3:
        cmd_list(sys.argv[2])
    elif mode == "--read-props" and len(sys.argv) >= 3:
        cmd_read_props(sys.argv[2])
    elif mode == "--save-props" and len(sys.argv) >= 4:
        cmd_save_props(sys.argv[2], sys.argv[3])
    elif mode == "--reset-props" and len(sys.argv) >= 3:
        cmd_reset_props(sys.argv[2])
    elif mode == "--start" and len(sys.argv) >= 7:
        w = sys.argv[7] if len(sys.argv) >= 8 else "1920"
        h = sys.argv[8] if len(sys.argv) >= 9 else "1080"
        mp = sys.argv[9] if len(sys.argv) >= 10 else "0"
        cmd_start(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5], sys.argv[6], w, h, mp)
    elif mode == "--stop" and len(sys.argv) >= 3:
        stop_screen(sys.argv[2])


if __name__ == "__main__":
    main()
