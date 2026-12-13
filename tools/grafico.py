"""Plot individual submissions without averaging away timing spikes."""
import math
import statistics
from html import escape


def plot(path, data):
    if path.suffix.lower() != ".svg" or len(data) < 2:
        raise ValueError("se necesita una ruta .svg y al menos dos envíos")
    if not all("load_fl_n" in r for r in data):
        raise ValueError("la gráfica requiere las cargas por rueda")
    window = data[0]["target_time_s"] > 0
    if any((r["target_time_s"] > 0) != window for r in data):
        raise ValueError("el registro mezcla ensayos con y sin pantalla")
    if window:
        shown = [r["display_interval_ms"] for r in data if r["display_interval_ms"] > 0]
        if not shown:
            raise ValueError("faltan intervalos para la gráfica")
    caption = "Presentación" if window else "Coste de GPU sin ventana"
    cyan, orange, white, grey = "#42e0d7", "#ff743d", "#f5f7fc", "#a2b7c7"
    title = "MOUNT PANORAMA" if data[0].get("circuit")==1 else "BAHÍA CLARA"
    trial = any(r.get("reference_s", 0)>0 for r in data)
    height = 1053 if trial else 880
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
    def graph(title, top, series, limit, legend, reference=False):
        label(left, top-17, title, 19, white, 600)
        x = right
        for desc, color in reversed(legend):
            label(x, top-17, desc, 15, color, 600, "end")
            x -= 30+len(desc)*8.8
        for scale in (0,.5,1):
            y = level(top, limit*scale, limit)
            label(left-16, y+5, number(limit*scale, 0 if (limit*scale).is_integer() else 1),
                  14, grey, 500, "end")
            line(left, y, right, y)
        for k in range(7):
            x = px((len(data)-1)*k/6)
            line(x, top, x, top+span)
        if reference:
            y = level(top, 1000/60, limit)
            line(left, y, right, y, grey, 1.2, 'stroke-dasharray="4 5"')
        for samples, color, weight in series:
            coords = " ".join(f"{px(i):.1f},{level(top,v,limit):.1f}"
                              for i,v in enumerate(samples) if v >= 0)
            svg.append(f'<polyline fill="none" points="{coords}" stroke="{color}" '
                       f'stroke-width="{weight}" stroke-linejoin="round"/>')
    if window:
        label(50, 43, title+"    /    TELEMETRÍA DE VENTANA", 16, cyan, 650)
        label(49, 87, f"{number(1000/statistics.fmean(shown),2)} FPS presentados", 34, white, 700)
        missed = sum(r["presented_time_s"] == 0 for r in data)
        slow = sum(t > 20 for t in shown)
        label(right, 47, f"{len(data)} envíos   ·   {missed} sin presentar   ·   {slow} intervalos de más de 20 ms",
              17, white, 500, "end")
        label(right, 81, f"Intervalo máximo de {number(max(shown))} ms   ·   Referencia discontinua a 16,67 ms",
              16, grey, 500, "end")
        graph("Intervalo entre presentaciones  /  ms", 156, [(values("display_interval_ms"), cyan, 1.7)],
              max(40., math.ceil(max(shown)/20)*20.), [("Sin presentar", orange)], True)
        for i,r in enumerate(data):
            if r["presented_time_s"] == 0:
                line(px(i), 263, px(i), 271, orange, 2.5)
    else:
        gpu = values("gpu_ms")
        if any(v <= 0 for v in gpu):
            raise ValueError("faltan marcas de inicio o fin de GPU")
        size = {(int(r["output_w"]), int(r["output_h"])) for r in data}
        extent = "Varias resoluciones" if len(size)>1 else "%d × %d" % next(iter(size))
        ordered = sorted(gpu)
        p50 = ordered[(len(gpu)*50-1)//100]
        p95 = ordered[(len(gpu)*95-1)//100]
        late = sum(t>1000/60 for t in gpu)
        label(50,43,title+"    /    METAL 4 SIN VENTANA",16,cyan,650)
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
    for k in range(7):
        i = round((len(data)-1)*k/6)
        label(px(i), height-73, int(data[i]["frame"]), 14, grey, 500, "middle")
    label((right+left)/2,height-35,"Número del envío en el registro original",16,grey,500,"middle")
    svg.append("</g></svg>")
    path.write_text("\n".join(svg)+"\n", encoding="utf-8")
