#!/usr/bin/env python3
"""Make an offline lap review from one personal best in an Autódromo 0.7 record book."""
import argparse
from contextlib import closing
import csv
from datetime import datetime
import json
import math
from pathlib import Path
import sqlite3
import struct
import sys

TRACK = ("Bahía Clara", "Mount Panorama", "Spa-Francorchamps")
CARS = ("Cala R4", "Bruma S6", "Filo V8", "Arco E")
SKY = ("Seco", "Lluvia", "Tormenta")
FIELDS = ("time_s", "distance_m", "speed_kmh", "throttle", "brake", "gear", "rpm",
          "rack_rad", "yaw_rad_s", "x_m", "z_m", "altitude_m")
# Fixed prefix of Recording::Key in src/sim/TimeTrial.cpp. The formats below
# differ only after that prefix. Read the furthest station separately.
PREFIX = struct.Struct("<34f")
STRIDE = {3: 168, 4: 216, 5: 232}
MASK = (1 << 64) - 1
RECORDS = Path.home() / "Library/Application Support/Autodromo/Records/Autodromo.sqlite3"
JOIN = """FROM selection s JOIN ghosts g ON s.driver=g.driver
          JOIN laps l ON l.id=g.lap AND l.driver=g.driver AND l.circuit=g.circuit
          AND l.car=g.car AND l.weather=g.weather AND l.assisted=g.assisted
          WHERE s.id=1"""


def connect(path):
    db = sqlite3.connect(path.resolve().as_uri() + "?mode=ro", uri=True)
    try:
        db.row_factory = sqlite3.Row
        db.execute("PRAGMA query_only=ON")
        db.execute("PRAGMA trusted_schema=OFF")
        if db.execute("PRAGMA user_version").fetchone()[0] != 11:
            raise ValueError("Usa una partida guardada en Autódromo 0.7.")
        return db
    except Exception:
        db.close()
        raise


def laps(db):
    return db.execute("SELECT g.lap,g.circuit,g.car,g.weather,g.assisted,l.elapsed " + JOIN +
                      " ORDER BY l.id DESC").fetchall()


def labels(row):
    c, car, w, a = (row[f] for f in ("circuit", "car", "weather", "assisted"))
    if c not in range(3) or car not in range(4) or w not in range(3) or a not in (0, 1):
        raise ValueError("Categoría no compatible.")
    return [TRACK[c], CARS[car], SKY[w], "Con ayudas" if a else "Sin ayudas"]


def checksum(row):
    # Match tapeHash, including the historical dry class. Geometry is the
    # stored seed. This checks data consistency, not a sporting result.
    pieces = [struct.pack("<qI", row["driver"], row["car"])]
    category = 2*row["weather"] + row["assisted"]
    if category:
        pieces.append(struct.pack("<I", category))
    pieces.extend([struct.pack("<4d", row["elapsed"], row["s1"], row["s2"], row["s3"]),
                   row["corners"], row["tape"]])
    h = row["geometry"] & MASK
    for piece in pieces:
        for byte in piece:
            h = (h ^ byte)*1099511628211 & MASK
    return h


def decode(row):
    names = labels(row)
    stride = STRIDE.get(row["format"])
    blob = row["tape"]
    times = [row[k] for k in ("elapsed", "s1", "s2", "s3")]
    if (not stride or len(blob) % stride or not 2 <= len(blob)//stride <= 144002 or
            len(row["corners"]) != 256 or not all(0 < t <= 1200 for t in times) or
            abs(times[0] - sum(times[1:])) > .005 or checksum(row) != (row["checksum"] & MASK)):
        raise ValueError("El registro está incompleto o su suma de control no coincide.")
    points = []
    previous, peak = None, 0
    for start in range(0, len(blob), stride):
        k = PREFIX.unpack_from(blob, start)
        t, d = k[:2]
        peak = max(peak, d)
        if (not all(abs(x) < 50000 for x in k) or k[2] != peak or
                (previous is None and (t or d)) or (previous is not None and not 0 < t-previous <= .0086)
                or not 0 <= k[14] <= 1 or not 0 <= k[31] <= 1 or not -1 <= k[33] <= 6
                or not k[33].is_integer() or not 0 <= k[32] <= 20000):
            raise ValueError("Muestra de telemetría fuera de los límites esperados.")
        previous = t
        points.append([t, d, math.hypot(k[9], k[30])*3.6, k[31], k[14], int(k[33]),
                       k[32], k[13], k[29], k[3], k[5], k[4]])
    if abs(previous-times[0]) > .0001 or not 500 <= peak <= 20000 or points[-1][1] != peak:
        raise ValueError("La vuelta no termina en la línea de meta.")
    return names, times, points


def extract(db, lap):
    row = db.execute("SELECT g.*,l.elapsed,l.s1,l.s2,l.s3,l.corners " + JOIN +
                     " AND g.lap=? AND length(g.tape)<=?", (lap, 144002*max(STRIDE.values()))).fetchone()
    if row is None:
        raise ValueError("La mejor vuelta ha cambiado. Vuelve a abrir la lista.")
    return decode(row)


def export(folder, names, times, points):
    # The names come from a fixed catalogue. The report includes no driver
    # name, path, database identifier, saved credentials or date of the lap.
    data = dict(names=names, splits=times, samples=[
        [round(v, 6 if i in (0, 7, 8) else 4) for i, v in enumerate(row)] for row in points])
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    template = Path(__file__).with_name("telemetria.html.in").read_text(encoding="utf-8")
    if template.count("__LAP_JSON__") != 1:
        raise ValueError("Falta la plantilla de la hoja de telemetría.")
    page = template.replace("__LAP_JSON__", payload.replace("<", r"\u003c"))
    folder.mkdir(mode=0o700, parents=True, exist_ok=False)
    with (folder / "vuelta.csv").open("x", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(FIELDS)
        for row in points:
            writer.writerow([format(v, ".12g") for v in row])
    (folder / "Telemetria.html").write_text(page, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--database", type=Path, default=RECORDS, help="Autodromo.sqlite3")
    parser.add_argument("--list", action="store_true", help="list personal bests for the selected profile")
    parser.add_argument("--lap", type=int, help="one-based position in the list, most recent first")
    parser.add_argument("--out", type=Path, help="new private directory for the report and CSV")
    args = parser.parse_args()
    if not args.database.is_file():
        raise ValueError("No se encontró la partida. Guarda una vuelta válida en Contrarreloj y cierra el juego.")
    with closing(connect(args.database)) as db:
        available = laps(db)
        if not available:
            raise ValueError("Este perfil aún no tiene un fantasma de Contrarreloj.")
        print("AUTÓDROMO  /  Telemetría del perfil activo\n")
        for i, row in enumerate(available, 1):
            print(f'{i:2}   {row["elapsed"]:7.3f} s   ' + "  ·  ".join(labels(row)))
        if args.list:
            return
        selection = args.lap
        if selection is None:
            answer = input("\nNúmero de vuelta  [1]  ").strip()
            if answer and not answer.isdecimal():
                raise ValueError("Escribe un número de la lista.")
            selection = int(answer or 1)
        if not 1 <= selection <= len(available):
            raise ValueError("Elige una vuelta de la lista.")
        result = extract(db, available[selection-1]["lap"])
    folder = args.out or Path("Vuelta-" + datetime.now().strftime("%Y%m%d-%H%M%S-%f"))
    export(folder, *result)
    print(f"\nAbre {folder.resolve() / 'Telemetria.html'}")
    print("El archivo vuelta.csv sirve de referencia para otra vuelta al mismo circuito.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, sqlite3.Error, struct.error, EOFError, KeyboardInterrupt) as error:
        print(f"No se pudo exportar la vuelta. {error}", file=sys.stderr)
        sys.exit(1)
