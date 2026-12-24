# PlatformIO pre-build script: embed all assets directly in application firmware.
Import("env")
from pathlib import Path
import gzip
root = Path(env.subst("$PROJECT_DIR"))
assets = {"WEB_HTML":"index.html", "WEB_CSS":"style.css", "WEB_JS":"app.js"}
parts = ["#pragma once", "#include <Arduino.h>"]
for name, filename in assets.items():
    data = gzip.compress((root / "web" / filename).read_bytes(), mtime=0)
    parts.append(f"static const uint8_t {name}[] PROGMEM = {{")
    parts.extend(",".join(str(b) for b in data[i:i+24]) + "," for i in range(0,len(data),24))
    parts.append("};")
path = root / "include/web_generated.h"
content = "\n".join(parts) + "\n"
if not path.exists() or path.read_text() != content:
    path.write_text(content)
