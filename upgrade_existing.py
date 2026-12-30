"""Upgrade only recognized E-Link project files, preserving the user's repo/CI."""
from __future__ import annotations
import argparse
import hashlib
import json
import re
import shutil
from datetime import datetime
from pathlib import Path

HERE=Path(__file__).resolve().parent
VERSION_PATTERNS={
    "src/main.cpp":r'(constexpr const char\* VERSION = ")[^"]+(";)'
    ,"scripts/full_image.py":r'("version": ")[^"]+(")'
}

def normalized(path,data):
    data=data.replace(b"\r\n",b"\n")
    if path in VERSION_PATTERNS:
        data=re.sub(VERSION_PATTERNS[path],r'\g<1>VERSION\2',data.decode("utf-8")).encode()
    return data

def digest(path,data):
    return hashlib.sha256(normalized(path,data)).hexdigest()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project",type=Path,help="Mappe med platformio.ini")
    parser.add_argument("--check",action="store_true",help="Kontroller uten å endre filer")
    args=parser.parse_args()
    dest=args.project.resolve()
    if not (dest/"platformio.ini").is_file():
        raise SystemExit("Fant ikke platformio.ini. Kontroller firmwaremappen.")
    manifest=json.loads((HERE/"upgrade_manifest.json").read_text())
    # The auto-release workflow may have changed version alone. Keep the higher
    # semantic version to avoid downgrading a newer repo's version string.
    version=(0,5,0)
    for name,pattern in VERSION_PATTERNS.items():
        path=dest/name
        if path.is_file():
            m=re.search(pattern.replace('[^"]+','([0-9]+\\.[0-9]+\\.[0-9]+)'),path.read_text(encoding="utf-8-sig"))
            if m:version=max(version,tuple(map(int,m.group(2).split("."))))
    version_text=".".join(map(str,version))

    changes={}
    conflicts=[]
    # Json.hpp belonged to E-Link 0.2.x. Wire.hpp replaces its transport
    # framing in 0.3. Remove it only if it is an unmodified known file.
    obsolete={"lib/Elektra-ELink/src/Json.hpp"}
    for name,known in manifest.items():
        source=HERE/name
        target=dest/name
        if name in obsolete:
            if target.exists():
                if not target.is_file() or digest(name,target.read_bytes()) not in known:
                    conflicts.append(name)
                else:
                    changes[target]=None
            continue
        content=source.read_bytes()
        if name in VERSION_PATTERNS:
            content=re.sub(VERSION_PATTERNS[name],lambda m:m.group(1)+version_text+m.group(2),content.decode()).encode()
        if target.exists():
            if not target.is_file():
                conflicts.append(name+" (ikke en fil)")
                continue
            previous=target.read_bytes()
            if normalized(name,previous)==normalized(name,content):
                # A version-only update still needs to keep the manifest and
                # compiled firmware version synchronized.
                if name in VERSION_PATTERNS and previous.replace(b"\r\n",b"\n")!=content.replace(b"\r\n",b"\n"):
                    changes[target]=content
                continue
            if digest(name,previous) not in known:
                conflicts.append(name)
                continue
        elif name in {"src/main.cpp","src/settings.cpp","include/settings.h","web/app.js",
                       "web/style.css","web/index.html","platformio.ini","scripts/full_image.py"}:
            conflicts.append(name+" (mangler)")
            continue
        changes[target]=content
    if conflicts:
        print("Ingen filer endret. Disse filene avviker fra kjent kilde:")
        for name in conflicts:print(" - "+name)
        raise SystemExit(1)
    if not changes:
        print("Firmwareoppdateringen er allerede installert.")
        return
    print(f"{len(changes)} filer klare for oppgradering (versjon {version_text}).")
    if args.check:return
    backup=dest.parent/(dest.name+"-backup-"+datetime.now().strftime("%Y%m%d-%H%M%S-%f"))
    backup.mkdir()
    for target in changes:
        if target.exists():
            saved=backup/target.relative_to(dest)
            saved.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(target,saved)
    for target,content in changes.items():
        target.parent.mkdir(parents=True,exist_ok=True)
        if content is None:
            target.unlink()
        else:
            target.write_bytes(content)
    print("Backup av endrede originalfiler:",backup)
    print("Oppgradert. Bygg med pio run -e esp32, test, og push med eksisterende workflow.")
if __name__=="__main__":
    main()
