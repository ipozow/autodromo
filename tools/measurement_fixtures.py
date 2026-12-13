#!/usr/bin/env python3
"""Extract regression inputs from the original Mount Panorama measurements."""
import argparse
import csv
import gzip
import itertools
from pathlib import Path
import shutil


def extract(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for name in ("calidad.csv", "parciales.csv", "escalas.csv.gz"):
        shutil.copyfile(source / name, destination / name)
    for name in ("nativo-paquete", "nativo-cabina", "panel-auto", "paquete-salida"):
        file = name + ".csv.gz"
        with gzip.open(source / file, "rb") as data:
            if name == "paquete-salida":
                header = next(data)
                fields = next(csv.reader([header.decode()]))
                columns = [fields.index(k) for k in ("lap", "sector", "turn")]
                rows = [header]
                seen = set()
                for line in data:
                    values = next(csv.reader([line.decode()]))
                    key = tuple(values[i] for i in columns)
                    if key[0] == "0" or key in seen:
                        continue
                    seen.add(key)
                    rows.append(line)
                    if key[0] == "3":
                        break
                else:
                    raise ValueError("Missing the crossing into lap three")
            else:
                rows = list(itertools.islice(data, 65))
                if len(rows) != 65:
                    raise ValueError(f"Too few frames in {file}")
        with (destination / file).open("wb") as output:
            with gzip.GzipFile(filename="", fileobj=output, mode="wb", mtime=0) as packed:
                packed.writelines(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Unpacked docs/mediciones/panorama directory")
    parser.add_argument("destination", type=Path, help="Directory for the seven test inputs")
    args = parser.parse_args()
    extract(args.source, args.destination)
