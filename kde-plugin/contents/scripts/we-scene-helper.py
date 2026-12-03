#!/usr/bin/env python3
import base64
import fcntl
import glob
import html
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
import urllib.request

CONFIG_DIR = os.path.expanduser("~/.config/we-scene-engine")
DATA_DIR = os.path.expanduser("~/.local/share/we-scene-engine")
RUNTIME_DIR = os.path.join(DATA_DIR, "runtime")
RUNTIME_APPRUN = os.path.join(RUNTIME_DIR, "AppRun")
RUNTIME_APPIMAGE = os.path.join(DATA_DIR, "we-scene-engine-x86_64.AppImage")
RELEASE_APPIMAGE_URL = (
    "https://github.com/340772943a-sketch/we-scene-engine/"
    "releases/latest/download/we-scene-engine-x86_64.AppImage"
)
INSTALL_LOCK_PATH = "/tmp/we-scene-engine-install.lock"


def find_engine_bin() -> str:
    env_bin = os.environ.get("WE_SCENE_ENGINE_BIN", "").strip()
    if env_bin:
        expanded = os.path.expanduser(env_bin)
        if os.path.isfile(expanded) and os.access(expanded, os.X_OK):
            return expanded
    in_path = shutil.which("we-scene-engine")
    if in_path:
        return in_path
    for cand in (
        "~/.local/bin/we-scene-engine",
        "/usr/local/bin/we-scene-engine",
        "/usr/bin/we-scene-engine",
        RUNTIME_APPRUN,
        RUNTIME_APPIMAGE,
        "~/workspace/we-scene-engine/build/we-scene-engine",
    ):
        p = os.path.expanduser(cand)
        if os.path.isfile(p) and os.access(p, os.X_OK):
            return p
    return ""


def install_engine_core() -> tuple[bool, str]:
    os.makedirs(DATA_DIR, exist_ok=True)
    part_path = RUNTIME_APPIMAGE + ".part"
    extract_tmp = os.path.join(DATA_DIR, "_extract_tmp")
    with open(INSTALL_LOCK_PATH, "w", encoding="utf-8") as lock_file:
        fcntl.flock(lock_file, fcntl.LOCK_EX)
        existing = find_engine_bin()
        if existing:
            return True, existing
        try:
            req = urllib.request.Request(
                RELEASE_APPIMAGE_URL,
                headers={"User-Agent": "we-scene-engine-kde-plugin/1.0"},
            )
            with urllib.request.urlopen(req, timeout=120) as resp, open(part_path, "wb") as out:
                while True:
                    chunk = resp.read(262144)
                    if not chunk:
                        break
                    out.write(chunk)
            os.chmod(part_path, 0o755)
            os.replace(part_path, RUNTIME_APPIMAGE)

            shutil.rmtree(extract_tmp, ignore_errors=True)
            os.makedirs(extract_tmp, exist_ok=True)
            proc = subprocess.run(
                [RUNTIME_APPIMAGE, "--appimage-extract"],
                cwd=extract_tmp,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE,
                timeout=120,
            )
            extracted_root = os.path.join(extract_tmp, "squashfs-root")
            extracted_apprun = os.path.join(extracted_root, "AppRun")
            if proc.returncode == 0 and os.path.isfile(extracted_apprun):
                shutil.rmtree(RUNTIME_DIR, ignore_errors=True)
                shutil.move(extracted_root, RUNTIME_DIR)
                os.chmod(RUNTIME_APPRUN, 0o755)
                shutil.rmtree(extract_tmp, ignore_errors=True)
                try:
                    os.remove(RUNTIME_APPIMAGE)
                except OSError:
                    pass
                return True, RUNTIME_APPRUN

            # Fallback if extraction failed (e.g. direct --appimage-extract-and-run wrapper)
            shutil.rmtree(extract_tmp, ignore_errors=True)
            os.makedirs(RUNTIME_DIR, exist_ok=True)
            with open(RUNTIME_APPRUN, "w", encoding="utf-8") as wf:
                wf.write(
                    "#!/bin/sh\n"
                    f'exec "{RUNTIME_APPIMAGE}" --appimage-extract-and-run "$@"\n'
                )
            os.chmod(RUNTIME_APPRUN, 0o755)
            return True, RUNTIME_APPRUN
        except Exception as e:
            shutil.rmtree(extract_tmp, ignore_errors=True)
            for tmpf in (part_path,):
                if os.path.exists(tmpf):
                    try:
                        os.remove(tmpf)
                    except OSError:
                        pass
            return False, str(e)


def strip_html(text: str) -> str:
    s = str(text or "")
    s = re.sub(r"<br\s*/?>", " ", s, flags=re.IGNORECASE)
    s = re.sub(r"<hr\s*/?>", " ", s, flags=re.IGNORECASE)
    s = re.sub(r"<[^>]+>", "", s)
    s = re.sub(r"&nbsp;?", " ", s, flags=re.IGNORECASE)
    s = html.unescape(s)
    return re.sub(r"\s+", " ", s).strip()


def is_corrupted_mojibake(val) -> bool:
    return isinstance(val, str) and ("\u00c3\u0083\u00c2" in val or "\u00c3\u0082\u00c2" in val)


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
                cleaned = {k: v for k, v in s.items() if not is_corrupted_mojibake(v)}
                if len(cleaned) != len(s):
                    with open(sp, "w", encoding="utf-8") as sf:
                        json.dump(cleaned, sf, ensure_ascii=False, indent=2)
                saved = cleaned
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
                    raw_text = str(p.get("text", ""))
                    if raw_text.strip() == "ui_browse_properties_scheme_color":
                        label = "主题配色 / Scheme Color"
                    else:
                        label = strip_html(raw_text)
                    if not label:
                        continue
                    entry = {
                        "key": key,
                        "type": ptype,
                        "label": label,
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
            for _ in range(30):
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    pid = 0
                    break
                time.sleep(0.05)
            if pid > 0:
                try:
                    os.kill(pid, signal.SIGKILL)
                    time.sleep(0.05)
                except ProcessLookupError:
                    pass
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

    engine_bin = find_engine_bin()
    if not engine_bin:
        ok, info = install_engine_core()
        if not ok:
            with open(f"/tmp/we-scene-engine-{safe}.log", "ab") as lf:
                lf.write(f"[Error] Failed to install renderer core: {info}\n".encode("utf-8"))
            return
        engine_bin = info

    w = max(320, min(3840, int(float(width or "1920"))))
    h = max(240, min(2160, int(float(height or "1080"))))
    cmd = [
        engine_bin,
        wallpaper_path,
        "--offscreen", shm_dir,
        "--offscreen-format", "ppm",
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
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if len(sys.argv) < 2:
        return
    mode = sys.argv[1]
    if mode == "--check-engine":
        p = find_engine_bin()
        print(json.dumps({"installed": bool(p), "path": p}, ensure_ascii=False))
    elif mode == "--install-engine":
        ok, info = install_engine_core()
        print(json.dumps({
            "ok": ok,
            "path": info if ok else "",
            "error": "" if ok else info,
        }, ensure_ascii=False))
    elif mode == "--list" and len(sys.argv) >= 3:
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
