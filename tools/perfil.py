#!/usr/bin/env python3
"""Count inclusive stacks and leaf frames in a Time Profiler XML export."""
import argparse
from collections import Counter
from xml.etree import ElementTree


def summarize(path, uuid):
    root = ElementTree.parse(path)
    nodes = {n.attrib["id"]: n for n in root.iter() if "id" in n.attrib}

    def resolve(node):
        return nodes[node.attrib["ref"]] if "ref" in node.attrib else node

    binaries = {n.get("UUID", "").upper() for n in root.iter("binary") if n.get("name") == "Autodromo"}
    if not binaries or (uuid and binaries != {uuid.upper()}):
        raise ValueError("El UUID de Autodromo no corresponde al ejecutable esperado")
    inclusive, leaf = Counter(), Counter()
    for row in root.iter("row"):
        trace = row.find("tagged-backtrace")
        if trace is None:
            continue
        frames = [resolve(f).get("name", "?") for f in resolve(trace) if f.tag == "frame"]
        if frames:
            leaf[frames[0]] += 1
            inclusive.update({f for f in frames if f.startswith("autodromo::")})
    if not inclusive:
        raise ValueError("Faltan pilas simbolizadas de la aplicación")
    print(f"Ejecutable {', '.join(sorted(binaries))} · {sum(leaf.values())} pilas")
    for label, counts in [("Inclusivas", inclusive), ("Hojas", leaf)]:
        print(label)
        for name, count in counts.most_common(14):
            print(f"{count:5}  {name[:100]}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xml")
    parser.add_argument("--uuid", help="Check the profiled executable UUID")
    args = parser.parse_args()
    try:
        summarize(args.xml, args.uuid)
    except (ValueError, OSError, ElementTree.ParseError, KeyError) as error:
        parser.error(str(error))
