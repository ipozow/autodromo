#pragma once
#include "GarageView.hpp"

namespace autodromo {
// The chapter order follows the hub. Each destination is a briefing or
// a setup page. Reading a card never selects a purchase or a network action.
struct GuideStep {
    const char *title,*line,*keyboard,*pad,*touch;
    const char* shortcut(bool phone,bool controller) const {return phone?touch:controller?pad:keyboard;}
};
struct GuidePage {
    const char *name,*title,*tip;
    GuideStep steps[3];
};
inline constexpr GuidePage guidePages[]{
    {"Escuela","Tu primera vuelta","Para la licencia C, completa Bahía Clara en 1:40.000 o menos.",{
        {"Frena en línea recta","Suelta el acelerador y reduce la velocidad antes de girar.","S   /   Abajo","LT","Freno"},
        {"Busca el vértice","Mira al interior de la curva y gira con movimientos breves.","A   /   D","Palanca izq.","Deslizar"},
        {"Abre la dirección","Acelera de forma progresiva cuando veas la salida.","W   /   Arriba","RT","Gas"}}},
    {"Copas","De la región al mundo","Usa un coche propio. El Cala R4 ya está en tu garaje.",{
        {"Copa del Pacífico","Con la licencia C disputa tres carreras y suma puntos.","Licencia C","Licencia C","Licencia C"},
        {"Clasificación","Aprovecha tu vuelta lanzada. Evita salirte de la pista.","Una vuelta","Una vuelta","Una vuelta"},
        {"Campeonato Internacional","Termina la regional y aprueba las licencias B y A.","Licencia A","Licencia A","Licencia A"}}},
    {"Tienda","Elige tu próximo coche","Las mejoras se instalan para cada coche que tengas en propiedad.",{
        {"Prueba antes de comprar","En el garaje puedes elegir un coche prestado para una tanda libre.","Izq.   /   Der.","Cruceta","Flechas"},
        {"Gana créditos","Las vueltas válidas, las carreras y las licencias aumentan tu saldo.","Premios   J","Pilotos   LB","Saldo"},
        {"Compara prestaciones","Prueba la configuración actual y la propuesta en la misma superficie.","Pruebas   J","Pruebas   X","Pruebas"}}},
    {"Taller","Afina el coche","Cambia una sola cosa por tanda y compara el resultado en Pruebas.",{
        {"Compensa la presión","Define la presión en frío. Revisa el aumento al final de la tanda.","Telemetría   T","Mantén abajo","Datos"},
        {"Ajusta el chasis","Modifica muelles, diferencial y alerón. Abre los ajustes avanzados.","Avanzado   L","Avanzado   Y","Avanzado"},
        {"Caja manual","Pisa el embrague antes de cambiar. El Arco E tiene relación fija.","Q   /   [   ]","X   /   LB   RB","Embrague"}}},
    {"Pintura","Tu identidad en pista","El dorsal y los colores te acompañan al cambiar de cámara en TV.",{
        {"Combina colores","Elige pintura base, acabado y acento. Observa el reflejo al girar.","Arrastrar","Cambiar tono","Arrastrar"},
        {"Identifícate","Elige un dorsal. Al firmar con un equipo aparecerá su marca.","01   a   99","01   a   99","01   a   99"},
        {"Vuelve al garaje","Las llantas y las pinzas se guardan para cada auto al cambiar el diseño.","Enter","A","Volver"}}},
    {"Equipos","Consigue un contrato","Cada contrato cubre tres carreras clasificadas con comisarios.",{
        {"Bahía Racing","Con Surco, termina sin incidentes para cobrar la prima.","250 CR","250 CR","250 CR"},
        {"Altura Sport","Obtén la licencia B y sube al podio con Cumbre.","500 CR","500 CR","500 CR"},
        {"Vector GP","Con la licencia A, gana una carrera limpia para Atria.","1.100 CR","1.100 CR","1.100 CR"}}},
    {"Retos","Recorta tu tiempo","El evento semanal cambia cada lunes a las 00:00 UTC.",{
        {"Encuentra la pérdida","Abre los tiempos de una contrarreloj y elige una curva completada.","F   y   D","X   y   cruceta","Tiempos"},
        {"Repite la aproximación","Ensaya desde el mismo punto con el estado original del coche.","Enter","RB","Ensayar"},
        {"Lee la diferencia","Compara ambas velocidades en el tramo resaltado. Repite el ensayo.","Repetir   R","Izquierda","Reintentar"}}},
    {"Reglas","Prepara la estrategia","Con bandera amarilla, reduce la velocidad a 80 km/h.",{
        {"Planifica el servicio","Con estrategia activa, para en las pruebas de tres o cinco vueltas.","Solicitar   Z","Derecha","Boxes"},
        {"Anticipa la lluvia","Elige los neumáticos antes de llegar. El equipo te devuelve el control.","Gomas   F","Toque abajo","Toca Vuelta"},
        {"Revisa la carrera","Tras la meta, abre TV. Pausa, cambia de cámara o sigue a otro piloto.","TV   E","TV   Y","Repetición"}}},
    {"En línea","Corre en una liga","Necesitas el servidor de tu liga. El modo local usa este mismo equipo.",{
        {"Elige servidor","Configura la dirección HTTPS del organizador para compartir resultados.","Servidor","Servidor","Servidor"},
        {"Descarga un fantasma","Elige una vuelta verificada y úsala como referencia en pista.","Fantasma","Fantasma","Fantasma"},
        {"Disputa un duelo","Crea una sala privada o compite por puntos y reputación deportiva.","Duelo en vivo","Duelo en vivo","Duelo en vivo"}}}
};
static_assert(std::size(guidePages)==hubTitles.size());
}
