"""Plot individual submissions without averaging away timing spikes."""
import math
import statistics
from html import escape

BUDGET_MS = 1000 / 60
CIRCUITS = ("Bahía Clara", "Mount Panorama", "Spa-Francorchamps")
CARS = ("Cala R4", "Bruma S6", "Filo V8", "Arco E")
WEATHER = ("Seco", "Lluvia", "Tormenta")


def displayed_intervals(data):
    """Only compare confirmed timestamps inside the selected range."""
    last = None
    intervals = []
    for i, row in enumerate(data):
        stamp = row["presented_time_s"]
        if stamp <= 0:
            continue
        if last is not None:
            ms = (stamp - last) * 1000
            if ms <= 0 or abs(ms - row.get("display_interval_ms", ms)) >= .001:
                raise ValueError("faltan intervalos válidos entre presentaciones")
            intervals.append((i, ms))
        last = stamp
    return intervals


def plot(path, data):
    if path.suffix.lower() != ".svg" or path.is_symlink() or len(data) < 2:
        raise ValueError("se necesita una ruta .svg y al menos dos envíos")
    if not all("load_fl_n" in r for r in data):
        raise ValueError("la gráfica requiere las cargas por rueda")
    window = data[0]["target_time_s"] > 0
    if any((r["target_time_s"] > 0) != window for r in data):
        raise ValueError("el registro mezcla ensayos con y sin pantalla")
    paced = "ready_ms" in data[0]
    if any(("ready_ms" in r) != paced for r in data) or (paced and window):
        raise ValueError("la gráfica mezcla modos de medida")
    if window:
        spans = displayed_intervals(data)
        shown = [ms for _, ms in spans]
        if not shown:
            raise ValueError("faltan intervalos para la gráfica")
    caption = "Presentación" if window else "Coste de GPU sin ventana"
    if paced:
        caption = "Fin de GPU desde el inicio previsto a 60 Hz sin ventana"
    cyan, orange, white, grey = "#42e0d7", "#ff743d", "#f5f7fc", "#a2b7c7"
    # Only Bahía Clara existed before the first circuit column.
    track = data[0].get("circuit", 0)
    if track not in range(len(CIRCUITS)) or any(r.get("circuit", 0) != track for r in data):
        raise ValueError("circuito desconocido o cambio de circuito en la gráfica")
    title = CIRCUITS[int(track)].upper()
    touring = "weather" in data[0]
    electric = touring and all(r["car"] == 3 for r in data)
    controls = (("TCS", 2, cyan), ("ESC", 4, "#eebb58"), ("ABS", 8, orange))
    channels = [c for c in controls if touring and any(int(r["aids"]) & c[1] for r in data)]
    trial = any(r.get("reference_s", 0)>0 for r in data)
    height = 880 + 173 * (trial + touring + electric) + 20 * len(channels)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1240 {height}" width="1240" height="{height}">',
           f'<title>{title} · {caption} y telemetría de conducción</title>',
           f'<rect width="1240" height="{height}" fill="#0c151e"/>',
           '<g font-family="Avenir Next, Helvetica, sans-serif" fill="#f5f7fc">']
    left, right, span = 99, 1183, 103
    def number(n, decimals=1):
        return f"{n:.{decimals}f}".replace(".", ",")
    def label(x, y, words, size=15, color=grey, weight=500, align="start"):
        svg.append(f'<text x="{x}" y="{y}" fill="{color}" font-weight="{weight}" '
                   f'font-size="{size}" text-anchor="{align}">{escape(str(words))}</text>')
    def line(x1, y1, x2, y2, color="#2d4250", weight=1, style=""):
        svg.append(f'<path d="M{x1:.1f} {y1:.1f} L{x2:.1f} {y2:.1f}" fill="none" stroke="{color}" '
                   f'stroke-width="{weight}" {style}/>')
    def px(i):
        return left+(right-left)*i/(len(data)-1)
    def values(key):
        return [r[key] for r in data]
    def level(top, value, limit):
        return top+span*(1-value/limit)
    def graph(title, top, series, limit, legend, reference=False, low=0.):
        svg.append(f'<g aria-label="{escape(title)}">')
        label(left, top-17, title, 19, white, 600)
        x = right
        for desc, color in reversed(legend):
            label(x, top-17, desc, 15, color, 600, "end")
            x -= 30+len(desc)*8.8
        def ordinate(v):
            return level(top, v-low, limit-low)
        levels = (low, 0., limit) if low < 0 else (0., .5*limit, limit)
        for value in levels:
            y = ordinate(value)
            label(left-16, y+5, number(value, 2).rstrip("0").rstrip(","),
                  14, grey, 500, "end")
            line(left, y, right, y, grey if low < 0 and value == 0 else "#2d4250")
        for k in range(7):
            x = px((len(data)-1)*k/6)
            line(x, top, x, top+span)
        if reference:
            y = level(top, BUDGET_MS, limit)
            line(left, y, right, y, grey, 1.2, 'stroke-dasharray="4 5"')
        for samples, color, weight in series:
            coords = " ".join(f"{px(i):.1f},{ordinate(v):.1f}"
                              for i,v in enumerate(samples) if v >= low)
            svg.append(f'<polyline fill="none" points="{coords}" stroke="{color}" '
                       f'stroke-width="{weight}" stroke-linejoin="round"/>')
        svg.append("</g>")

    def late_markers(samples, limit):
        for i, ms in samples:
            if ms <= BUDGET_MS:
                continue
            x, y = px(i), level(156,ms,limit)
            frame = int(data[i]["frame"])
            svg.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="2.6" fill="{orange}">'
                       f'<title>Envío {frame} · {number(ms,3)} ms</title></circle>')

    if touring:
        names = [name for i, name in enumerate(CARS) if any(r["car"] == i for r in data)]
        conditions = [name for i, name in enumerate(WEATHER) if any(r["weather"] == i for r in data)]
        label(50, 113, "  ·  ".join(names + conditions), 15, grey)
    if window:
        label(50, 43, title+"    /    TELEMETRÍA DE VENTANA", 16, cyan, 650)
        label(49, 87, f"{number(1000/statistics.fmean(shown),2)} FPS presentados", 34, white, 700)
        missed = sum(r["presented_time_s"] == 0 for r in data)
        slow = sum(t > BUDGET_MS for t in shown)
        label(right, 47, f"{len(data)} envíos   ·   {missed} sin presentar   ·   {slow} intervalos de más de 16,67 ms",
              17, white, 500, "end")
        label(right, 81, f"Intervalo máximo de {number(max(shown))} ms   ·   Referencia discontinua a 16,67 ms",
              16, grey, 500, "end")
        times = [-1.] * len(data)
        for i, ms in spans:
            times[i] = ms
        limit = max(40., math.ceil(max(shown)/20)*20.)
        graph("Intervalo entre presentaciones  /  ms", 156, [(times, cyan, 1.7)], limit,
              [("Punto · fuera de plazo", orange), ("Barra · sin presentar", orange)], True)
        late_markers(spans, limit)
        for i,r in enumerate(data):
            if r["presented_time_s"] == 0:
                line(px(i), 263, px(i), 271, orange, 2.5)
    else:
        gpu = values("gpu_ms")
        if any(v <= 0 for v in gpu):
            raise ValueError("faltan marcas de inicio o fin de GPU")
        size = {(int(r["output_w"]), int(r["output_h"])) for r in data}
        extent = "Varias resoluciones" if len(size)>1 else "%d × %d" % next(iter(size))
    if paced:
        ready = values("ready_ms")
        late = sum(ms > BUDGET_MS for ms in ready)
        p99 = sorted(ready)[(len(ready)*99-1)//100]
        label(50,43,title+"    /    60 HZ SIN VENTANA",16,cyan,650)
        label(49,87,f"{late} de {len(data)} fuera de plazo",32,white,700)
        label(right,43,f"{extent}   ·   p99 de {number(p99,2)} ms   ·   máx. de {number(max(ready),2)} ms",
              17,white,500,"end")
        label(right,76,"Plazo de 16,67 ms   ·   Sin medición de FPS de pantalla",16,grey,500,"end")
        limit = max(20., math.ceil(max(ready)/5)*5.)
        graph("Desde el inicio previsto hasta el fin de GPU  /  ms",156,[(ready,cyan,1.5)],
              limit,[("Fuera de plazo",orange)],True)
        late_markers(enumerate(ready), limit)
    elif not window:
        ordered = sorted(gpu)
        p50 = ordered[(len(gpu)*50-1)//100]
        p95 = ordered[(len(gpu)*95-1)//100]
        late = sum(t>BUDGET_MS for t in gpu)
        label(50,43,title+"    /    METAL SIN VENTANA",16,cyan,650)
        label(49,87,f"GPU    {number(p50,2)} ms de mediana",34,white,700)
        label(right,43,f"{len(data)} envíos   ·   {extent}   ·   p95 de GPU {number(p95,2)} ms",
              17,white,500,"end")
        label(right,76,f"{late} sobre 16,67 ms de GPU   ·   Sin medición de FPS de pantalla",
              16,grey,500,"end")
        total = [v/1e6 for v in values("triangles_all")]
        main = [v/1e6 for v in values("triangles_main")]
        graph("Triángulos enviados  /  millones",156,[(total,cyan,1.5),(main,orange,1.5)],
              max(.5,math.ceil(max(total)*2)/2),[("Todos los pases",cyan),("Vista principal",orange)])
    gpu, cpu = values("gpu_ms"), values("encode_cpu_ms")
    graph("Trabajo por envío  /  ms", 329, [(gpu,cyan,1.4), (cpu,orange,1.4)],
          max(20., math.ceil(max(max(gpu), max(cpu))/10)*10.), [("GPU", cyan), ("CPU de envío", orange)], True)
    speed = values("kmh")
    graph("Velocidad  /  km/h", 502, [(speed,white,2.5)], max(20., math.ceil(max(speed)/20)*20.),
          [(f"Máxima de {number(max(speed))} km/h", white)])
    mass = [[(r["load_f"+s+"_n"]+r["load_r"+s+"_n"])*.001 for r in data] for s in ("l","r")]
    graph("Carga vertical por lado  /  kN", 675, [(mass[0],cyan,2.2),(mass[1],orange,2.2)],
          max(2., math.ceil(max(map(max,mass))/2)*2.), [("Izquierda", cyan),("Derecha",orange)])
    if trial:
        limit=max(.1, math.ceil(max(abs(r["delta_s"]) for r in data)*10)/10)
        label(left,831,"Diferencia con la referencia  /  s",19,white,600)
        label(right,831,"Bandas de color durante cada repetición en miniatura",15,cyan,550,"end")
        for scale in (-1,0,1):
            y=level(848,1-scale,2.)
            label(left-16,y+5,number(limit*scale),14,grey,500,"end")
            line(left,y,right,y,grey if scale==0 else "#2d4250")
        for k in range(7):
            x=px((len(data)-1)*k/6)
            line(x,848,x,951)
        start=None
        for i,r in enumerate(data+[{}]):
            if r.get("inset_turn") and start is None:
                start=i
            if start is not None and r.get("inset_turn")!=data[start]["inset_turn"]:
                svg.append(f'<rect x="{px(start):.2f}" y="848" width="{px(i-1)-px(start):.2f}" '
                           f'height="{span}" fill="{cyan}" opacity=".16">'
                           f'<title>Curva {int(data[start]["inset_turn"])}</title></rect>')
                start=i if r.get("inset_turn") else None
        start=0
        for i,r in enumerate(data+[{}]):
            if i and (r.get("lap")!=data[start]["lap"] or not r.get("reference_s")):
                if data[start]["reference_s"]:
                    coords=" ".join(f"{px(j):.1f},{level(848,1-data[j]['delta_s']/limit,2.):.1f}"
                                    for j in range(start,i))
                    svg.append(f'<polyline fill="none" points="{coords}" stroke="{white}" '
                               'stroke-width="2" stroke-linejoin="round"/>')
                start=i
            elif i and not data[start]["reference_s"]:
                start=i
    top = 848 + 173 * trial
    if touring:
        slip = [math.degrees(v) for v in values("sideslip_rad")]
        limit = max(1., float(math.ceil(max(map(abs, slip)))))
        legend = [("Intervenciones por envío", grey)] if channels else [("Sin ayudas mecánicas", grey)]
        graph("Deriva de la carrocería  /  °", top, [(slip,white,1.6)], limit, legend, low=-limit)
        # Render each switch independently. Even a single sample is visible
        # on a long lap, and simultaneous actions retain their own lanes.
        for i, (name, mask, color) in enumerate(channels):
            y = top + span + 19 + 20*i
            label(left-16, y+5, name, 13, color, 650, "end")
            line(left, y, right, y, weight=5)
            start = None
            for j in range(len(data)+1):
                if j < len(data) and int(data[j]["interventions"]) & mask:
                    if start is None:
                        start = j
                elif start is not None:
                    x = min(right-1, max(left, px(start-.5)))
                    end = min(right, max(x+1, px(j-.5)))
                    first, last = int(data[start]["frame"]), int(data[j-1]["frame"])
                    svg.append(f'<g><title>{name} · {first}–{last}</title>')
                    line(x, y, end, y, color, 6)
                    svg.append("</g>")
                    start = None
        top += 173 + 20*len(channels)
    if electric:
        # Battery-side power includes conversion losses. Preserve its sign.
        power = values("power_kw")
        peak = max(50., math.ceil(max(map(abs, power))/50)*50.)
        charge = [100*r["battery_fraction"] for r in data]
        state = f"{number(charge[0],2)} % → {number(charge[-1],2)} %"
        graph("Batería  /  kW", top, [(power,cyan,1.6)], peak,
              [(state, white), ("− regeneración     + consumo", grey)], low=-peak)
    for k in range(7):
        i = round((len(data)-1)*k/6)
        label(px(i), height-73, int(data[i]["frame"]), 14, grey, 500, "middle")
    label((right+left)/2,height-35,"Número del envío en el registro original",16,grey,500,"middle")
    svg.append("</g></svg>")
    path.write_text("\n".join(svg)+"\n", encoding="utf-8")
