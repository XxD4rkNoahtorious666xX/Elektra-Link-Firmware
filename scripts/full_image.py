"""PlatformIO post script: generate full image using the board's actual upload layout."""
Import("env")
from pathlib import Path
import hashlib
import json
import subprocess

def create_full(target, source, env):
    platform = env.PioPlatform()
    board = env.BoardConfig()
    app = Path(env.subst("$BUILD_DIR/${PROGNAME}.bin"))
    entries = [(int(env.subst("$ESP32_APP_OFFSET"), 0), app)]
    for addr, file in env.get("FLASH_EXTRA_IMAGES", []):
        entries.append((int(env.subst(str(addr)), 0), Path(env.subst(str(file)))))
    entries.sort(key=lambda e: e[0])
    if len(entries) < 3:
        raise RuntimeError("Mangler bootloader/partisjonsbilder; lager ikke ufullstendig fullbilde")
    for addr, file in entries:
        if not file.is_file():
            raise RuntimeError(f"Mangler flashbilde {file} @ {addr:#x}")
    dist = Path(env.subst("$BUILD_DIR"))
    out = dist / "elink-full.bin"
    esptool = Path(platform.get_package_dir("tool-esptoolpy")) / "esptool.py"
    cmd = [env.subst("$PYTHONEXE"), str(esptool), "--chip", board.get("build.mcu"),
           "merge_bin", "-o", str(out)]
    for addr, file in entries:
        cmd.extend([hex(addr), str(file)])
    subprocess.run(cmd, check=True)
    info = {
        "schema": 1, "name": "E-Link", "version": "0.2.0",
        "target": env.subst("$PIOENV"), "chip": board.get("build.mcu"),
        "board": env.GetProjectOption("board"), "flash_size": board.get("upload.flash_size"),
        "install": {"file": out.name, "address": "0x0", "size": out.stat().st_size,
                    "sha256": hashlib.sha256(out.read_bytes()).hexdigest()},
        "application": {"file": app.name, "address": env.subst("$ESP32_APP_OFFSET"),
                        "size": app.stat().st_size, "sha256": hashlib.sha256(app.read_bytes()).hexdigest()},
        "images": [{"address": hex(addr), "file": f.name} for addr, f in entries]
    }
    (dist / "elink-manifest.json").write_text(json.dumps(info, indent=2)+"\n")
    print(f"Fullt installasjonsbilde: {out}")

# Depend on stock PlatformIO program plus all auxiliary boot images.
deps = [env.subst("$BUILD_DIR/${PROGNAME}.bin")]
deps += [env.subst(str(path)) for _, path in env.get("FLASH_EXTRA_IMAGES", [])]
env.AddCustomTarget("full", deps, create_full, title="E-Link full flash image",
                    description="Merge bootloader, partition table and app")
