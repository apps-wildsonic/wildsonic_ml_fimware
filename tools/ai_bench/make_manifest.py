#!/usr/bin/env python3
"""Create the CSV manifest consumed by the firmware AIBENCH command."""

import argparse
import re
import sys
from pathlib import Path


def normalize(value: str) -> str:
    return re.sub(r"[^a-z0-9]+", "", value.casefold())


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("audio_dir", type=Path)
    parser.add_argument("class_labels", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--sd-dir", default="/AI_TEST",
                        help="directory where the WAV files will be copied on SD")
    parser.add_argument("--one-per-species", action="store_true",
                        help="select the first filename-sorted clip for each class")
    args = parser.parse_args()

    labels = {}
    for line in args.class_labels.read_text(encoding="utf-8").splitlines():
        parts = line.split("\t", 1)
        if len(parts) != 2:
            continue
        class_id, name = int(parts[0]), parts[1].strip()
        if name.casefold() != "background":
            labels[normalize(name)] = class_id

    prefix = args.sd_dir.rstrip("/")
    rows = []
    errors = []
    seen_classes = set()
    for wav in sorted(args.audio_dir.glob("*.wav"), key=lambda p: p.name.casefold()):
        if wav.stat().st_size == 0:
            errors.append(f"empty WAV: {wav.name}")
            continue
        match = re.match(r"(.+)_\d+\.wav$", wav.name, re.IGNORECASE)
        if not match:
            errors.append(f"unexpected filename: {wav.name}")
            continue
        class_id = labels.get(normalize(match.group(1)))
        if class_id is None:
            errors.append(f"no class label for: {wav.name}")
            continue
        if args.one_per_species and class_id in seen_classes:
            continue
        seen_classes.add(class_id)
        rows.append((class_id, f"{prefix}/{wav.name}"))

    if errors:
        print("Manifest not written:", file=sys.stderr)
        print("\n".join(errors), file=sys.stderr)
        return 1
    if not rows:
        print("No WAV files found", file=sys.stderr)
        return 1
    missing_classes = sorted(set(labels.values()) - seen_classes)
    if missing_classes:
        print(f"Missing species class IDs: {missing_classes}", file=sys.stderr)
        return 1

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", encoding="ascii", newline="\n") as stream:
        stream.write("class_id,path\n")
        for class_id, path in rows:
            stream.write(f"{class_id},{path}\n")
    unique = len({class_id for class_id, _ in rows})
    print(f"Wrote {len(rows)} WAV entries covering {unique} species to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
