#!/usr/bin/env python3
"""Lightweight consistency checks for the PULSE source tree."""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[1]
REQUIRED = (
    "README.md", "CONTRIBUTING.md", "PULSE/PULSE.ino",
    "docs/BUILD.md", "docs/USAGE.md", "docs/wiring.svg",
    ".github/pull_request_template.md",
)
PINS = {
    "SDA_PIN": 8, "SCL_PIN": 9, "JOY_X": 4,
    "JOY_Y": 5, "JOY_SW": 6, "IR_PIN": 11,
}

def main():
    errors = []
    for name in REQUIRED:
        if not (ROOT / name).is_file():
            errors.append("Missing file: " + name)
    if errors:
        print("\n".join(errors))
        return 1

    source = (ROOT / "PULSE/PULSE.ino").read_text(encoding="utf-8")
    wiring = (ROOT / "docs/BUILD.md").read_text(encoding="utf-8")
    for pin, number in PINS.items():
        match = re.search(r"\b" + pin + r"\s*=\s*(\d+)", source)
        if not match or int(match.group(1)) != number:
            errors.append(f"{pin} must be GPIO {number}; update firmware, docs and check together")
        if not re.search(rf"\bGPIO\s+{number}\b", wiring):
            errors.append(f"GPIO {number} missing from wiring guide")

    try:
        tree = ET.parse(ROOT / "docs/wiring.svg")
        labels = " ".join(tree.getroot().itertext())
        for number in PINS.values():
            if not re.search(rf"\bGPIO\s+{number}\b|\b{number}\b", labels):
                errors.append(f"GPIO {number} missing from wiring chart")
    except ET.ParseError as exc:
        errors.append(f"Invalid wiring SVG: {exc}")

    menu = re.search(r"enum App\s*:\s*int\s*\{([^}]+)\}", source)
    lists = [re.search(r"\b" + key + r"\s*\[\]\s*=\s*\{([^}]+)\}", source)
             for key in ("appName", "appDesc")]
    if not menu or not all(lists):
        errors.append("Cannot locate app menu declarations")
    else:
        enum_count = len([item for item in menu.group(1).split(",")
                          if item.strip() and "APP_COUNT" not in item])
        for key, match in zip(("appName", "appDesc"), lists):
            entries = re.findall(r'"(?:[^"\\]|\\.)*"', match.group(1))
            if len(entries) != enum_count:
                errors.append(f"{key}: {len(entries)} entries for {enum_count} apps")

    for doc in ROOT.rglob("*.md"):
        if ".git" in doc.parts:
            continue
        for url in re.findall(r"!?\[[^\]]+\]\(([^)\s]+)\)", doc.read_text(encoding="utf-8")):
            if url.startswith(("#", "http://", "https://", "mailto:")):
                continue
            relative = unquote(url.split("#", 1)[0])
            if relative and not (doc.parent / relative).exists():
                errors.append(f"{doc.relative_to(ROOT)}: broken link {url}")

    if errors:
        print("\n".join("FAIL: " + msg for msg in errors))
        return 1
    print("PASS: required files, wiring, app menu and relative documentation links")
    return 0

if __name__ == "__main__":
    sys.exit(main())
