// Tablero de InsuTrack: GET /api/tablero cada 3 s y GET /api/mediciones para las gráficas.

const INTERVALO_MS = 3000;

// Límites de temperatura del N1 en MODO_DEMO (rango real del producto: 2 a 8 °C).
const LIMITES_TEMPERATURA = { min: 20, max: 23, demo: true };

// Riesgos monitoreados: nodo, tipos de alerta y variables.
const RIESGOS = [
  { clave: "temperatura", nombre: "Temperatura", nodo: "N1", sensor: "DHT11", tipos: ["temperatura_alta", "temperatura_baja"], variables: ["temperatura", "humedad"],
    icono: '<path d="M10 4a2 2 0 0 1 4 0v9.5a4 4 0 1 1-4 0z"/><path d="M12 9v7"/>' },
  { clave: "apertura", nombre: "Apertura", nodo: "N2", sensor: "tapa y PIR", tipos: ["tapa_abierta"], variables: ["tapa_abierta", "movimiento"],
    icono: '<rect x="4" y="11" width="16" height="9" rx="1"/><path d="M4 11 9 4l11 2-3 5"/>' },
  { clave: "impactos", nombre: "Impactos", nodo: "N3", sensor: "ADXL345", tipos: ["golpe", "inclinacion"], variables: ["aceleracion", "inclinacion"],
    icono: '<circle cx="12" cy="12" r="2.5"/><path d="M12 3v3M12 18v3M3 12h3M18 12h3M5.6 5.6l2.1 2.1M16.3 16.3l2.1 2.1M5.6 18.4l2.1-2.1M16.3 7.7l2.1-2.1"/>' },
  { clave: "luz", nombre: "Luz", nodo: "N4", sensor: "LDR", tipos: ["luz"], variables: ["luz_adc"],
    icono: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M2 12h2M20 12h2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>' },
  { clave: "peso", nombre: "Peso", nodo: "N5", sensor: "HX711", tipos: ["peso_incorrecto"], variables: ["peso"],
    icono: '<path d="M8 8a4 4 0 0 1 8 0"/><path d="M6 8h12l2 12H4z"/>' }
];

const NOMBRES = {
  temperatura: "Temperatura", humedad: "Humedad", tapa_abierta: "Tapa abierta", movimiento: "Movimiento", aceleracion: "Aceleración",
  inclinacion: "Inclinación", luz_adc: "Luz", peso: "Peso", temperatura_alta: "Temperatura alta", temperatura_baja: "Temperatura baja",
  golpe: "Golpe", luz: "Luz adentro", peso_incorrecto: "Peso incorrecto", leer_ahora: "Leer ahora", actuador: "Actuador", api_url: "URL de la API",
  identificar: "Identificar", limite: "Límite", diagnostico: "Diagnóstico"
};

// Límite de alerta que cambia el comando "limite" en cada nodo (valor de arranque del sketch).
const LIMITE_NODO = {
  N1: { unidad: "°C máximo", inicial: 25 },
  N2: { unidad: "s con la tapa abierta", inicial: 30 },
  N3: { unidad: "grados de inclinación", inicial: 45 },
  N4: { unidad: "ADC de luz (15 o más)", inicial: 35 },
  N5: { unidad: "g de tolerancia", inicial: 40 }
};
const VARIABLES_SI_NO = ["tapa_abierta", "movimiento"];
const DECIMALES = { temperatura: 1, humedad: 0, aceleracion: 2, inclinacion: 0, luz_adc: 0, peso: 0 };
// Rango mínimo del eje por variable.
const RANGO_MINIMO = { temperatura: 4, humedad: 20, aceleracion: 1.5, inclinacion: 30, luz_adc: 30, peso: 100 };

const VISTAS = { resumen: "Resumen", nodos: "Nodos", mqtt: "Mensajes MQTT", base: "Base de datos", comandos: "Comandos", arquitectura: "Arquitectura", configuracion: "Configuración" };

const INFO_NODO = {
  N1: { responsable: "Caro", sensor: "DHT11 · DATA en D2", actuador: "Ventilador por relevador en D7 y LED rojo en D1", alerta: "La placa alerta fuera de 2–25 °C; el tablero marca fuera de 20–23 °C", mac: "48:3F:DA:0C:DA:22" },
  N2: { responsable: "Andrés", sensor: "Botón de tapa en D5 y PIR en D6", actuador: "LED RGB en D1, D2 y D7", alerta: "Tapa abierta más de 30 s", mac: "30:83:98:86:04:44" },
  N3: { responsable: "Jhulyam", sensor: "ADXL345 por I2C · SDA D2, SCL D1", actuador: "Buzzer en D5", alerta: "Golpe de más de 2 g o inclinación de más de 45°", mac: "BC:DD:C2:24:6A:32" },
  N4: { responsable: "Dani", sensor: "Fotorresistencia en A0", actuador: "LED en D5", alerta: "Luz de más de 35 ADC dentro de la caja", mac: "08:3A:8D:D3:83:EB" },
  N5: { responsable: "Jimena", sensor: "Celda de carga con HX711 · DT D5, SCK D4", actuador: "LED RGB", alerta: "Peso fuera de 70 a 150 g (110 g ± 40)", mac: "30:83:98:86:2B:77" }
};

let vista = "resumen";
let limiteHistoria = 60;
let filtroBase = "";
let ultimasBase = [];

const TEMAS = {
  claro: { acento: "#2f86e8", acentoRgb: "47,134,232", texto: "#18181b", texto2: "#52525b", texto3: "#71717a", superficie: "#ffffff", critico: "#dc2626" },
  oscuro: { acento: "#3b9ef5", acentoRgb: "59,158,245", texto: "#ededed", texto2: "#a1a1aa", texto3: "#71717a", superficie: "#111113", critico: "#f2495c" }
};
let C = TEMAS[document.documentElement.dataset.tema === "oscuro" ? "oscuro" : "claro"];

let tablero = null;
let historias = {};
let elegido = RIESGOS[0];
let variableElegida = "temperatura";
let ultimoVeredicto = "";
let vuelta = 0;
let zoomGrafica = null;     // { t0, t1 } en ms cuando se acercó la gráfica
let arrastre = null;        // selección en curso sobre la gráfica
let firmaGrafica = "";
let flujoAntes = null;

// utilidades

function esc(texto) {
  return String(texto ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}
const fecha = texto => (texto ? new Date(texto) : null);
const hora = texto => { const f = fecha(texto); return f ? f.toLocaleTimeString("es-MX", { hour12: false }) : "—"; };
const horaCorta = texto => { const f = fecha(texto); return f ? f.toLocaleTimeString("es-MX", { hour: "2-digit", minute: "2-digit", hour12: false }) : "—"; };
const nombre = clave => NOMBRES[clave] || clave;
const fechaCorta = texto => { const f = fecha(texto); return f ? f.toLocaleDateString("es-MX", { day: "2-digit", month: "short" }) : ""; };
const figura = (clase, texto) => `<span class="est ${clase}"><span class="figura"></span>${esc(texto)}</span>`;

function hace(desde, ahora) {
  const f = desde instanceof Date ? desde : fecha(desde);
  if (!f) return "sin datos";
  const s = Math.max(0, Math.round((ahora - f) / 1000));
  if (s < 60) return `hace ${s} s`;
  if (s < 3600) return `hace ${Math.round(s / 60)} min`;
  return `hace ${Math.round(s / 3600)} h`;
}

function silencio(contacto, ahora) {
  return contacto ? `no reporta desde ${hace(contacto, ahora)}` : "no ha mandado nada desde que arrancó la API";
}

function unidad(u) { return u === "C" ? "°C" : (u || ""); }

function valorConUnidad(variable, valor, u) {
  if (valor === null || valor === undefined) return "—";
  if (variable === "tapa_abierta") return valor >= 1 ? "abierta" : "cerrada";
  if (variable === "movimiento") return valor >= 1 ? "con movimiento" : "sin movimiento";
  const d = DECIMALES[variable] ?? (Math.abs(valor) >= 100 ? 0 : (Math.abs(valor) >= 10 ? 1 : 2));
  return `${Number(valor).toLocaleString("es-MX", { minimumFractionDigits: d, maximumFractionDigits: d })} ${unidad(u)}`.trim();
}

function duracion(segundos) {
  if (segundos === null || segundos === undefined) return "—";
  const m = Math.floor(segundos / 60), s = segundos % 60;
  return m >= 60 ? `${Math.floor(m / 60)} h ${m % 60} min` : `${m}:${String(s).padStart(2, "0")}`;
}

// datos de cada nodo y riesgo

const nodoDe = clave => tablero.nodos.find(n => n.nodo === clave) || null;
const vivoDe = (nodo, variable) => (nodo ? nodo.lecturas_vivo.find(l => l.variable === variable) : null);
const guardadoDe = (nodo, variable) => (nodo ? nodo.ultimas_guardadas.find(m => m.variable === variable) : null);

// Último contacto: lo más reciente entre MQTT y la última lectura guardada.
function ultimoContacto(nodo) {
  if (!nodo) return null;
  const a = fecha(nodo.ultimo_vivo_at), b = fecha(nodo.ultima_guardada_at);
  return a && b ? (a > b ? a : b) : (a || b);
}

function estadoNodo(nodo, ahora) {
  if (!nodo) return { clase: "gris", texto: "Sin datos" };
  const estado = String(nodo.estado || "");
  const contacto = ultimoContacto(nodo);
  if (estado === "offline") return { clase: "aviso", texto: "Desconectado" };
  if (!contacto) return { clase: "gris", texto: "Sin datos" };
  if ((ahora - contacto) / 1000 > 60) return { clase: "aviso", texto: "Sin contacto" };
  if (estado.startsWith("alerta") || nodo.alertas_activas > 0) return { clase: "critico", texto: "En alerta" };
  return { clase: "bien", texto: "En línea" };
}

function resumenDe(riesgo) {
  const filas = tablero.resumen_alertas.filter(r => riesgo.tipos.includes(r.tipo));
  return {
    total: filas.reduce((s, r) => s + r.total, 0),
    abiertas: filas.reduce((s, r) => s + r.abiertas, 0),
    minutos: filas.reduce((s, r) => s + r.minutos, 0),
    valorMax: filas.reduce((m, r) => (r.valor_max !== null && (m === null || r.valor_max > m) ? r.valor_max : m), null)
  };
}

const ultimoEventoDe = riesgo => tablero.eventos.find(e => riesgo.tipos.includes(e.tipo)) || null;

function evaluar(riesgo, ahora) {
  const nodo = nodoDe(riesgo.nodo);
  const r = resumenDe(riesgo);
  const ev = ultimoEventoDe(riesgo);
  const principal = riesgo.variables[0];
  const vivo = vivoDe(nodo, principal) || guardadoDe(nodo, principal);
  const estado = estadoNodo(nodo, ahora);
  const conDatos = estado.texto !== "Sin datos";

  let clase = "bien", veredicto = "", evidencia = "";
  const ahoraTxt = vivo ? `Ahora <b>${esc(valorConUnidad(principal, vivo.valor, vivo.unidad))}</b>` : "Sin lectura todavía";
  const ultimo = ev ? ` · última ${horaCorta(ev.inicio_at)}${ev.fin_at ? ` (${duracion(ev.duracion_s)})` : " (sigue)"}` : "";

  if (riesgo.clave === "temperatura") {
    const fueraAhora = vivo && (vivo.valor > LIMITES_TEMPERATURA.max || vivo.valor < LIMITES_TEMPERATURA.min);
    if (r.abiertas > 0 || fueraAhora) { clase = "critico"; veredicto = "Fuera de rango"; }
    else if (r.total > 0) { clase = "aviso"; veredicto = `${r.minutos.toLocaleString("es-MX")} min fuera`; }
    else veredicto = "En rango";
    const max = tablero.indicadores.temp_maxima;
    evidencia = `${ahoraTxt}${max !== null ? ` · máx 24 h ${valorConUnidad("temperatura", max, "C")}` : ""}`;
  } else if (riesgo.clave === "apertura") {
    if (r.abiertas > 0) { clase = "critico"; veredicto = "Tapa abierta ahora"; }
    else if (r.total > 0) { clase = "aviso"; veredicto = `${r.total} apertura${r.total > 1 ? "s" : ""} larga${r.total > 1 ? "s" : ""}`; }
    else veredicto = "Sin aperturas largas";
    evidencia = `${ahoraTxt}${ultimo}`;
  } else if (riesgo.clave === "impactos") {
    if (r.abiertas > 0) { clase = "critico"; veredicto = ev && ev.tipo === "inclinacion" ? "Caja inclinada" : "Golpe ahora"; }
    else if (r.total > 0) { clase = "aviso"; veredicto = `${r.total} incidente${r.total > 1 ? "s" : ""}`; }
    else veredicto = "Sin golpes";
    evidencia = `${ahoraTxt}${r.valorMax !== null && ev && ev.tipo === "golpe" ? ` · mayor golpe ${valorConUnidad("aceleracion", r.valorMax, "g")}` : ""}${ultimo}`;
  } else if (riesgo.clave === "luz") {
    if (r.abiertas > 0) { clase = "critico"; veredicto = "Luz adentro ahora"; }
    else if (r.total > 0) { clase = "aviso"; veredicto = `${r.total} vez${r.total > 1 ? "es" : ""} con luz`; }
    else veredicto = "Caja oscura";
    evidencia = `${ahoraTxt}${ultimo}`;
  } else {
    if (r.abiertas > 0) { clase = "critico"; veredicto = "Peso no coincide"; }
    else if (r.total > 0) { clase = "aviso"; veredicto = `${r.total} diferencia${r.total > 1 ? "s" : ""}`; }
    else veredicto = "Coincide";
    evidencia = `${ahoraTxt}${ultimo}`;
  }

  const callado = estado.texto === "Sin contacto" || estado.texto === "Desconectado";
  if (!conDatos) { clase = "gris"; veredicto = "Sin datos"; evidencia = `El ${riesgo.nodo} no ha mandado nada todavía`; }
  else if (callado) {
    const ultima = vivo ? `<b>${esc(valorConUnidad(principal, vivo.valor, vivo.unidad))}</b>` : "sin lectura";
    evidencia = ultimoContacto(nodo) ? `Última lectura ${hace(ultimoContacto(nodo), ahora)}: ${ultima}${ultimo}` : "No ha mandado nada desde que arrancó la API";
    if (clase !== "critico") { clase = "aviso"; veredicto = estado.texto; }
  }

  return { nodo, clase, veredicto, evidencia, callado, contacto: ultimoContacto(nodo), resumen: r };
}

// pedir datos

async function actualizar() {
  try {
    const respuesta = await fetch("/api/tablero", { cache: "no-store" });
    const json = await respuesta.json();
    if (!json.exito) throw new Error(json.mensaje);
    tablero = json.datos;
  } catch (error) {
    pintarSinApi(error);
    return;
  }

  if (vuelta % 2 === 0) await Promise.all([cargarHistorias(), cargarEventos()]);
  vuelta++;

  const ahora = fecha(tablero.hora);
  desfaseReloj = Date.now() - ahora.getTime();
  pintarConexiones(ahora);
  pintarVeredicto(ahora);
  actualizarCaja(ahora);
  actualizarMedidores(ahora);
  pintarLineaTiempo(ahora);
  pintarDetalle();
  pintarNodos(ahora);
  pintarFlujo();
  pintarComandos();
  pintarAlertas();
  pintarIndicadores();
  pintarMqtt();
  pintarLateral(ahora);
  pintarVistas(ahora);
  revisarNovedades();
}

async function cargarHistorias() {
  const pedidos = MEDIDORES.map(m => ({ nodo: m.nodo, variable: m.variable, limite: 30 }));
  if (!pedidos.some(p => p.nodo === elegido.nodo && p.variable === variableElegida)) pedidos.push({ nodo: elegido.nodo, variable: variableElegida, limite: limiteHistoria });
  else pedidos.find(p => p.nodo === elegido.nodo && p.variable === variableElegida).limite = limiteHistoria;

  await Promise.all(pedidos.map(async p => {
    try {
      const r = await fetch(`/api/mediciones?nodo=${p.nodo}&variable=${p.variable}&limite=${p.limite}`, { cache: "no-store" });
      const json = await r.json();
      historias[`${p.nodo}|${p.variable}`] = (json.datos || []).slice().reverse();
    } catch { }
  }));
}

// encabezado

function pintarConexiones(ahora) {
  document.getElementById("chip-mqtt").innerHTML = tablero.mqtt_conectado ? figura("bien", "MQTT conectado") : figura("critico", "MQTT desconectado");
  document.getElementById("chip-base").innerHTML = figura("bien", "Base de datos ok");
  document.getElementById("chip-hora").textContent = `${ahora.toLocaleTimeString("es-MX", { hour12: false })} · cada 3 s`;

  const desde = fecha(tablero.indicadores.primera_medicion_24h);
  let contexto = "Cadena de frío de insulina · sin lecturas guardadas en 24 h";
  if (desde) {
    const minutos = Math.max(0, Math.round((ahora - desde) / 60000));
    const lapso = minutos >= 60 ? `${Math.floor(minutos / 60)} h ${minutos % 60} min` : `${minutos} min`;
    contexto = `Cadena de frío de insulina · datos desde las ${horaCorta(tablero.indicadores.primera_medicion_24h)} (${lapso})`;
  }
  document.getElementById("contexto").textContent = contexto;
}

function pintarSinApi(error) {
  document.getElementById("chip-base").innerHTML = figura("critico", "API sin respuesta");
  document.getElementById("chip-hora").textContent = "Reintentando…";
  if (!tablero) {
    pintarTituloVeredicto("gris", "Sin conexión con la API");
    document.getElementById("veredicto-detalle").textContent = "La página no pudo leer /api/tablero. Revisa que la API esté corriendo; se reintenta cada 3 s.";
  }
}

// veredicto

function pintarTituloVeredicto(clase, texto) {
  const h1 = document.getElementById("veredicto-titulo");
  h1.className = clase;
  h1.innerHTML = `<span class="figura"></span><span>${esc(texto)}</span>`;
  if (texto !== ultimoVeredicto) {
    const panel = document.getElementById("veredicto");
    panel.classList.remove("cambio");
    void panel.offsetWidth;
    panel.classList.add("cambio");
    ultimoVeredicto = texto;
  }
}

const unir = lista => {
  if (lista.length < 2) return lista[0];
  const ultima = lista[lista.length - 1];
  const resto = lista.slice(0, -1);
  if (ultima.includes(" y ")) return (resto.length > 1 ? resto.slice(0, -1).join(", ") + " y " + resto[resto.length - 1] : resto[0]) + "; " + ultima;
  return resto.join(", ") + " y " + ultima;
};

function pintarVeredicto(ahora) {
  const evaluaciones = RIESGOS.map(r => evaluar(r, ahora));
  const temp = evaluaciones[0];
  const ind = tablero.indicadores;
  const n1 = temp.nodo;
  const lim = LIMITES_TEMPERATURA;
  const ultimoTemp = ultimoEventoDe(RIESGOS[0]);
  const activa = ultimoTemp && !ultimoTemp.fin_at ? ultimoTemp : null;
  const minutos24 = Math.round(ind.minutos_fuera_rango);
  const otros = fraseOtrosRiesgos(evaluaciones);

  const tVivo = vivoDe(n1, "temperatura") || guardadoDe(n1, "temperatura");
  const fueraSinAlerta = !activa && !temp.callado && tVivo && (tVivo.valor > lim.max || tVivo.valor < lim.min);

  let clase, titulo, detalle;
  if (temp.clase === "gris") {
    clase = "gris"; titulo = "Sin datos de temperatura";
    detalle = "El N1 no ha mandado lecturas: no se puede decir si la cadena de frío se mantuvo.";
  } else if (activa || ind.minutos_fuera_rango > 0 || fueraSinAlerta) {
    clase = "critico"; titulo = "Cadena de frío rota";
    if (fueraSinAlerta) {
      const arriba = tVivo.valor > lim.max;
      detalle = `<b>Ahora ${Number(tVivo.valor).toFixed(1)} °C, ${arriba ? "arriba" : "abajo"} de ${arriba ? lim.max : lim.min} °C</b> (lectura del N1).`;
    } else if (activa) {
      const arriba = activa.tipo === "temperatura_alta";
      const minutosAhora = Math.max(1, Math.round((activa.duracion_s || 0) / 60));
      const extremo = arriba ? ind.temp_maxima : ind.temp_minima;
      detalle = `<b>${minutosAhora} min ${arriba ? "arriba" : "abajo"} de ${arriba ? lim.max : lim.min} °C desde las ${horaCorta(activa.inicio_at)}</b>` +
        `${extremo !== null ? ` (${arriba ? "máx" : "mín"} ${extremo.toFixed(1)} °C)` : ""}; sigue fuera de rango.`;
      if (minutos24 > minutosAhora) detalle += ` En 24 h suma ${minutos24} min fuera.`;
    } else {
      detalle = `Estuvo <b>${minutos24} min fuera de rango</b> en las últimas 24 h` +
        `${ind.temp_maxima !== null ? ` (máx ${ind.temp_maxima.toFixed(1)} °C)` : ""}; ya regresó al rango.`;
    }
    if (temp.callado) detalle += ` El N1 ${silencio(temp.contacto, ahora)}.`;
    if (otros.length) detalle += ` Además: ${unir(otros)}.`;
  } else if (temp.callado) {
    const t = vivoDe(n1, "temperatura") || guardadoDe(n1, "temperatura");
    clase = "gris"; titulo = "Sin datos recientes de temperatura";
    detalle = `El N1 ${silencio(temp.contacto, ahora)}${t ? `; su última lectura fue <b>${Number(t.valor).toFixed(1)} °C</b>` : ""}.`;
    if (otros.length) detalle += ` Además: ${unir(otros)}.`;
  } else if (otros.length) {
    clase = "aviso"; titulo = "Cadena de frío en riesgo";
    detalle = `La temperatura está en rango, pero ${unir(otros)}.`;
  } else {
    clase = "bien"; titulo = "Cadena de frío intacta";
    detalle = "La temperatura se ha mantenido en rango, sin aperturas largas, golpes, luz adentro ni diferencias de peso.";
  }

  pintarTituloVeredicto(clase, titulo);
  document.getElementById("veredicto-detalle").innerHTML = detalle;

  const t = vivoDe(n1, "temperatura") || guardadoDe(n1, "temperatura");
  const h = vivoDe(n1, "humedad") || guardadoDe(n1, "humedad");
  const caja = document.getElementById("pantalla-temp");
  caja.className = "pantalla-temp num" + (temp.clase === "critico" ? " critico" : "") + (temp.callado ? " viejo" : "");
  caja.innerHTML = t ? `${Number(t.valor).toFixed(1)}<small>°C</small>` : "—";
  document.getElementById("escala").innerHTML = dibujarEscala(t ? Number(t.valor) : null, lim);
  document.getElementById("pantalla-rango").innerHTML =
    `El tablero marca fuera de <b>${lim.min}–${lim.max}&nbsp;°C</b>${lim.demo ? " (límites de la demo)" : ""}` +
    `${h ? ` · humedad <b>${Math.round(h.valor)}&nbsp;%</b>` : ""}`;
}

function dibujarEscala(valor, lim) {
  const min = 0, max = 32, x = v => 12 + (Math.min(max, Math.max(min, v)) - min) / (max - min) * 376;
  let s = `<rect x="${x(2)}" y="22" width="${x(8) - x(2)}" height="14" fill="rgba(${C.acentoRgb},.14)" stroke="${C.acento}" stroke-width="1.2"/>`;
  s += `<text x="${x(5)}" y="16" text-anchor="middle" font-size="12.5" font-weight="600" fill="${C.acento}">producto 2–8 °C</text>`;
  if (lim.demo) {
    s += `<rect x="${x(lim.min)}" y="22" width="${x(lim.max) - x(lim.min)}" height="14" fill="none" stroke="${C.texto}" stroke-width="1.2" stroke-dasharray="4 3"/>`;
    s += `<text x="${(x(lim.min) + x(lim.max)) / 2}" y="16" text-anchor="middle" font-size="12.5" fill="${C.texto2}">demo ${lim.min}–${lim.max} °C</text>`;
  }
  s += `<line x1="${x(min)}" y1="36" x2="${x(max)}" y2="36" stroke="${C.texto}" stroke-width="1.5"/>`;
  for (let v = min; v <= max; v += 2) {
    const largo = v % 4 === 0;
    s += `<line x1="${x(v)}" y1="36" x2="${x(v)}" y2="${largo ? 42 : 39}" stroke="${C.texto}" stroke-width="1"/>`;
    if (largo) s += `<text x="${x(v)}" y="54" text-anchor="middle" font-size="12.5" fill="${C.texto2}">${v}</text>`;
  }
  if (valor !== null && Number.isFinite(valor)) {
    const fuera = valor > lim.max || valor < lim.min;
    const c = fuera ? C.critico : C.texto;
    s += `<line x1="${x(valor)}" y1="20" x2="${x(valor)}" y2="38" stroke="${c}" stroke-width="3"/>`;
    s += `<path d="M${x(valor) - 6} 10h12l-6 9z" fill="${c}"/>`;
  }
  return `<svg viewBox="0 0 400 62" role="img" aria-label="Escala de temperatura de 0 a 32 grados">${s}</svg>`;
}

function fraseOtrosRiesgos(evaluaciones) {
  const cuenta = tipo => tablero.resumen_alertas.filter(r => r.tipo === tipo).reduce((s, r) => s + r.total, 0);
  const abierta = tipo => tablero.resumen_alertas.some(r => r.tipo === tipo && r.abiertas > 0);
  const plural = (n, uno, varios) => `${n} ${n === 1 ? uno : varios}`;
  const frases = [];
  if (abierta("tapa_abierta")) frases.push("la tapa está abierta");
  else if (cuenta("tapa_abierta")) frases.push(plural(cuenta("tapa_abierta"), "apertura larga de la tapa", "aperturas largas de la tapa"));
  if (abierta("golpe")) frases.push("hay un golpe en curso");
  else if (cuenta("golpe")) frases.push(plural(cuenta("golpe"), "golpe", "golpes"));
  if (abierta("inclinacion")) frases.push("la caja está inclinada");
  else if (cuenta("inclinacion")) frases.push(plural(cuenta("inclinacion"), "inclinación", "inclinaciones"));
  if (abierta("luz")) frases.push("entra luz a la caja");
  else if (cuenta("luz")) frases.push(plural(cuenta("luz"), "vez con luz adentro", "veces con luz adentro"));
  if (abierta("peso_incorrecto")) frases.push("el peso no coincide");
  else if (cuenta("peso_incorrecto")) frases.push(plural(cuenta("peso_incorrecto"), "diferencia de peso", "diferencias de peso"));
  const ahora = fecha(tablero.hora);
  const callados = evaluaciones.slice(1).map((e, i) => ({ e, nodo: RIESGOS[i + 1].nodo })).filter(c => c.e.callado);
  if (callados.length === 1) frases.push(`el ${callados[0].nodo} ${silencio(callados[0].e.contacto, ahora)}`);
  else if (callados.length > 1) frases.push(`${unir(callados.map(c => c.nodo))} no reportan`);
  return frases;
}

// detalle del riesgo elegido

function pintarDetalle() {
  document.getElementById("detalle-titulo").textContent = `${elegido.nombre} · ${elegido.nodo} · lecturas guardadas`;
  document.getElementById("variables").innerHTML = elegido.variables.length < 2 ? "" :
    elegido.variables.map(v => `<button type="button" data-variable="${v}" class="${v === variableElegida ? "activo" : ""}" aria-pressed="${v === variableElegida}">${nombre(v)}</button>`).join("");

  const puntos = historias[`${elegido.nodo}|${variableElegida}`] || [];
  dibujarGrafica(puntos);

  const filas = puntos.slice(-8).reverse().map(p => `
    <tr><td>${hora(p.recibido_at)}</td><td class="num">${esc(valorConUnidad(p.variable, p.valor, p.unidad))}</td>
    <td>${esc(p.motivo || "—")}</td><td class="tenue num">${esc(p.id)}</td><td class="tenue num solo-ancho">${p.seq ?? "—"}</td></tr>`).join("");
  document.getElementById("tabla-detalle").innerHTML =
    `<tr><th>Hora</th><th>Valor</th><th>Motivo</th><th>id en la base</th><th class="solo-ancho">seq del nodo</th></tr>` +
    (filas || `<tr><td colspan="5" class="tenue">Todavía no hay lecturas guardadas de ${esc(nombre(variableElegida).toLowerCase())}.</td></tr>`);
}

function dibujarGrafica(todos) {
  const caja = document.getElementById("grafica");
  if (arrastre || !tablero) return;
  const ahora = fecha(tablero.hora);
  let puntos = todos;
  if (zoomGrafica) {
    const dentro = todos.filter(p => { const t = fecha(p.recibido_at).getTime(); return t >= zoomGrafica.t0 && t <= zoomGrafica.t1; });
    if (dentro.length) puntos = dentro; else zoomGrafica = null;
  }
  document.getElementById("boton-zoom").hidden = !zoomGrafica;

  const ancho = Math.max(caja.clientWidth, 320), alto = 260;
  const eventos = eventosTodos.filter(e => e.nodo === elegido.nodo);
  const enVivo = !nodoCallado(estadoNodo(nodoDe(elegido.nodo), ahora));
  const ultimo = puntos[puntos.length - 1];
  const firma = [elegido.nodo, variableElegida, todos.length, ultimo ? ultimo.id : "", zoomGrafica ? `${zoomGrafica.t0}-${zoomGrafica.t1}` : "", ancho,
    document.documentElement.dataset.tema, enVivo, eventos.length, eventos.filter(e => !e.fin_at).length, eventos[0] ? eventos[0].id : ""].join("|");
  if (firma === firmaGrafica) return;
  firmaGrafica = firma;

  if (puntos.length === 0) {
    caja.innerHTML = `<div class="vacio">Sin lecturas guardadas de ${esc(nombre(variableElegida).toLowerCase())} en el ${elegido.nodo}.</div>`;
    return;
  }

  const m = { izq: 46, der: 14, arr: 14, aba: 28 };
  const tiempos = puntos.map(p => fecha(p.recibido_at).getTime());
  let tMin = Math.min(...tiempos), tMax = Math.max(...tiempos);
  if (zoomGrafica) { tMin = zoomGrafica.t0; tMax = zoomGrafica.t1; }
  if (tMin === tMax) { tMin -= 30000; tMax += 30000; }
  let vMin = Math.min(...puntos.map(p => p.valor)), vMax = Math.max(...puntos.map(p => p.valor));
  const esTemp = variableElegida === "temperatura";
  if (VARIABLES_SI_NO.includes(variableElegida)) { vMin = 0; vMax = 1; }
  if (esTemp) { vMin = Math.min(vMin, LIMITES_TEMPERATURA.min); vMax = Math.max(vMax, LIMITES_TEMPERATURA.max); }
  if (vMin === vMax) { vMin -= 1; vMax += 1; }
  const holgura = (vMax - vMin) * .1; vMin -= holgura; vMax += holgura;

  const x = t => m.izq + (t - tMin) / (tMax - tMin) * (ancho - m.izq - m.der);
  const y = v => m.arr + (1 - (v - vMin) / (vMax - vMin)) * (alto - m.arr - m.aba);
  const aTiempo = px => tMin + (px - m.izq) / (ancho - m.izq - m.der) * (tMax - tMin);

  let s = "";
  if (esTemp) {
    s += `<rect x="${m.izq}" y="${y(LIMITES_TEMPERATURA.max)}" width="${ancho - m.izq - m.der}" height="${y(LIMITES_TEMPERATURA.min) - y(LIMITES_TEMPERATURA.max)}" fill="rgba(${C.acentoRgb},.05)"/>`;
    for (const l of [LIMITES_TEMPERATURA.max, LIMITES_TEMPERATURA.min]) {
      s += `<line x1="${m.izq}" x2="${ancho - m.der}" y1="${y(l)}" y2="${y(l)}" stroke="${C.acento}" stroke-opacity=".45" stroke-dasharray="5 5"/>`;
    }
    s += `<text x="${m.izq + 6}" y="${y(LIMITES_TEMPERATURA.max) - 6}" font-size="11.5" fill="${C.acento}">límite ${LIMITES_TEMPERATURA.max} °C</text>`;
    s += `<text x="${m.izq + 6}" y="${y(LIMITES_TEMPERATURA.min) + 15}" font-size="11.5" fill="${C.acento}">límite ${LIMITES_TEMPERATURA.min} °C</text>`;
  }
  const pasoIdeal = (vMax - vMin) / 4;
  const paso = [0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000].find(p => p >= pasoIdeal) || pasoIdeal;
  for (let v = Math.ceil(vMin / paso) * paso; v <= vMax + 1e-9; v += paso) {
    s += `<line x1="${m.izq}" x2="${ancho - m.der}" y1="${y(v)}" y2="${y(v)}" stroke="rgba(${C.acentoRgb},.08)"/>`;
    s += `<text x="${m.izq - 8}" y="${y(v) + 4}" text-anchor="end" font-size="12.5" fill="${C.texto3}">${v.toFixed(paso < 1 ? 1 : 0)}</text>`;
  }

  // alertas de este nodo como franjas sobre la curva
  const alertas = [];
  for (const e of eventos) {
    const a = fecha(e.inicio_at).getTime(), b = e.fin_at ? fecha(e.fin_at).getTime() : ahora.getTime();
    if (b < tMin || a > tMax) continue;
    const x0 = x(Math.max(a, tMin)), x1 = x(Math.min(b, tMax));
    alertas.push({ a, b, e });
    s += `<rect x="${x0.toFixed(1)}" y="${m.arr}" width="${Math.max(2, x1 - x0).toFixed(1)}" height="${alto - m.arr - m.aba}" fill="${C.critico}" fill-opacity=".09"/>`;
    s += `<line x1="${x0.toFixed(1)}" x2="${x0.toFixed(1)}" y1="${m.arr}" y2="${alto - m.aba}" stroke="${C.critico}" stroke-opacity=".7"/>`;
    s += `<path d="M${(x0 - 5).toFixed(1)} ${m.arr - 8}h10l-5 7z" fill="${C.critico}"/>`;
  }

  const sello = t => (tMax - tMin > 20 * 3600000 ? fechaCorta(new Date(t)) + " " : "") + hora(new Date(t));
  s += `<text x="${m.izq}" y="${alto - 8}" font-size="12.5" fill="${C.texto3}">${sello(tMin)}</text>`;
  s += `<text x="${ancho - m.der}" y="${alto - 8}" text-anchor="end" font-size="12.5" fill="${C.texto3}">${sello(tMax)}</text>`;
  const trazo = puntos.map((p, k) => `${x(tiempos[k]).toFixed(1)},${y(p.valor).toFixed(1)}`).join(" ");
  s += `<polygon fill="rgba(${C.acentoRgb},.12)" points="${x(tiempos[0]).toFixed(1)},${alto - m.aba} ${trazo} ${x(tiempos[tiempos.length - 1]).toFixed(1)},${alto - m.aba}"/>`;
  s += `<polyline fill="none" stroke="${C.acento}" stroke-width="1.8" stroke-linejoin="round" stroke-linecap="round" points="${trazo}"/>`;
  s += puntos.map((p, k) => {
    const fuera = esTemp && (p.valor > LIMITES_TEMPERATURA.max || p.valor < LIMITES_TEMPERATURA.min);
    return `<circle cx="${x(tiempos[k])}" cy="${y(p.valor)}" r="${fuera ? 3.5 : 2.2}" fill="${fuera ? C.critico : C.acento}" stroke="${C.superficie}" stroke-width="2"/>`;
  }).join("");
  if (enVivo && ultimo === todos[todos.length - 1]) {
    s += `<circle class="g-vivo" cx="${x(tiempos[tiempos.length - 1])}" cy="${y(ultimo.valor)}" r="6"/>`;
  }
  s += `<line id="guia" y1="${m.arr}" y2="${alto - m.aba}" stroke="${C.texto}" stroke-opacity=".5" visibility="hidden"/>`;
  s += `<rect id="seleccion" y="${m.arr}" height="${alto - m.arr - m.aba}" fill="${C.acento}" fill-opacity=".18" stroke="${C.acento}" visibility="hidden"/>`;
  s += `<rect id="zona" x="${m.izq}" y="0" width="${ancho - m.izq - m.der}" height="${alto}" fill="transparent"/>`;

  caja.innerHTML = `<svg width="${ancho}" height="${alto}" viewBox="0 0 ${ancho} ${alto}" role="img" aria-label="${esc(nombre(variableElegida))} del ${elegido.nodo}, ${puntos.length} lecturas guardadas">${s}</svg><div class="tooltip" id="tooltip"></div>`;

  const zona = document.getElementById("zona"), guia = document.getElementById("guia"), tip = document.getElementById("tooltip"), sel = document.getElementById("seleccion");
  const posicion = evento => Math.min(ancho - m.der, Math.max(m.izq, evento.clientX - caja.getBoundingClientRect().left));
  zona.addEventListener("mousedown", evento => {
    evento.preventDefault();
    const px = posicion(evento);
    arrastre = { x0: px, x1: px, aTiempo };
  });
  zona.addEventListener("mousemove", evento => {
    const mx = posicion(evento);
    if (arrastre) {
      arrastre.x1 = mx;
      sel.setAttribute("x", Math.min(arrastre.x0, mx));
      sel.setAttribute("width", Math.abs(mx - arrastre.x0));
      sel.setAttribute("visibility", "visible");
    }
    let k = 0;
    for (let i = 1; i < puntos.length; i++) if (Math.abs(x(tiempos[i]) - mx) < Math.abs(x(tiempos[k]) - mx)) k = i;
    const alerta = alertas.find(al => tiempos[k] >= al.a && tiempos[k] <= al.b);
    guia.setAttribute("x1", x(tiempos[k])); guia.setAttribute("x2", x(tiempos[k])); guia.setAttribute("visibility", "visible");
    tip.style.display = "block"; tip.style.left = x(tiempos[k]) + "px"; tip.style.top = y(puntos[k].valor) + "px";
    tip.textContent = `${valorConUnidad(puntos[k].variable, puntos[k].valor, puntos[k].unidad)} · ${hora(puntos[k].recibido_at)} · ${puntos[k].motivo || ""}` +
      (alerta ? ` · en alerta: ${nombre(alerta.e.tipo)}` : "");
  });
  zona.addEventListener("mouseleave", () => { guia.setAttribute("visibility", "hidden"); tip.style.display = "none"; });
  zona.addEventListener("dblclick", () => { zoomGrafica = null; firmaGrafica = ""; pintarDetalle(); });
}

// columna técnica

function pintarNodos(ahora) {
  const filas = RIESGOS.map(r => {
    const n = nodoDe(r.nodo);
    const e = estadoNodo(n, ahora);
    const v = n && n.lecturas_vivo.length ? n.lecturas_vivo.find(l => l.variable === r.variables[0]) || n.lecturas_vivo[0] : null;
    const viejo = e.texto === "Sin contacto" || e.texto === "Desconectado";
    return `<tr><td><b>${r.nodo}</b></td><td>${figura(e.clase, e.texto)}</td>
      <td class="num${viejo ? " tenue" : ""}">${v ? esc(valorConUnidad(v.variable, v.valor, v.unidad)) : "—"}</td>
      <td class="tenue">${n && n.ultima_guardada_at ? hace(n.ultima_guardada_at, ahora) : "—"}</td></tr>`;
  }).join("");
  document.getElementById("tabla-nodos").innerHTML = `<tr><th>Nodo</th><th>Estado</th><th>En vivo</th><th>Guardado</th></tr>${filas}`;
}

function pintarFlujo() {
  const n = x => Number(x).toLocaleString("es-MX");
  const guardadas = tablero.indicadores.mediciones_guardadas_24h;
  const salida = (tablero.mqtt_recientes || []).find(m => m.direccion === "salida");
  const cuenta = { vivo: tablero.mensajes_vivo, guardadas, comando: salida ? salida.hora : "" };
  let pulsos = "";
  if (flujoAntes) {
    if (cuenta.vivo > flujoAntes.vivo) pulsos += `<circle class="viaje viaje-mqtt" r="4"/>`;
    if (cuenta.guardadas > flujoAntes.guardadas) pulsos += `<circle class="viaje viaje-https" r="4"/><circle class="viaje viaje-base" r="4"/>`;
    if (cuenta.comando && cuenta.comando !== flujoAntes.comando) pulsos += `<circle class="viaje viaje-comando" r="4"/>`;
  }
  flujoAntes = cuenta;
  const caja = (x, texto) => `<rect x="${x}" y="64" width="76" height="44" rx="2" fill="${C.superficie}" stroke="${C.acento}" stroke-opacity=".6"/>
    <text x="${x + 38}" y="91" text-anchor="middle" font-size="15" font-weight="600" fill="${C.texto}">${texto}</text>`;
  const etiqueta = (x, y, numero, texto, anclaje = "middle") => `<text x="${x}" y="${y}" text-anchor="${anclaje}" font-size="14" fill="${C.texto2}"><tspan font-size="17" font-weight="700" fill="${C.texto}">${numero}</tspan> ${texto}</text>`;
  document.getElementById("flujo").innerHTML = `
    <svg viewBox="0 0 370 180" role="img" aria-label="${n(tablero.mensajes_vivo)} mensajes en vivo por MQTT en HiveMQ, ${n(guardadas)} lecturas guardadas en 24 h, ${n(tablero.mensajes_rechazados)} rechazadas"
         font-family="Segoe UI, sans-serif">
      <defs><marker id="punta" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M1 1 9 5 1 9" fill="none" stroke="${C.acento}" stroke-width="1.6"/></marker></defs>
      ${caja(2, "5 nodos")}${caja(147, "API .NET")}${caja(292, "MySQL")}
      <line x1="80" y1="74" x2="145" y2="74" stroke="${C.acento}" stroke-width="1.6" marker-end="url(#punta)"/>
      <line x1="80" y1="98" x2="145" y2="98" stroke="${C.acento}" stroke-width="1.6" marker-end="url(#punta)"/>
      <line x1="225" y1="86" x2="290" y2="86" stroke="${C.acento}" stroke-width="1.6" marker-end="url(#punta)"/>
      ${etiqueta(4, 22, n(tablero.mensajes_vivo), "en vivo · MQTT (HiveMQ)", "start")}
      <line x1="112" y1="30" x2="112" y2="70" stroke="${C.texto2}" stroke-opacity=".5" stroke-dasharray="2 3"/>
      ${etiqueta(366, 52, n(guardadas), "guardadas", "end")}
      ${etiqueta(112, 128, n(guardadas), "HTTPS")}
      <line x1="200" y1="110" x2="200" y2="128" stroke="${C.texto2}" stroke-width="1.2"/>
      ${etiqueta(207, 146, n(tablero.mensajes_rechazados), "rechazados", "start")}
      <path d="M172 110 V172 H40 V112" fill="none" stroke="${C.acento}" stroke-opacity=".7" stroke-width="1.4" stroke-dasharray="4 4" marker-end="url(#punta)"/>
      <text x="98" y="161" text-anchor="middle" font-size="14" fill="${C.texto2}">comandos firmados</text>
      ${pulsos}
    </svg>`;
}

function pintarComandos() {
  document.getElementById("comandos-titulo").textContent = `Comandos firmados al ${elegido.nodo}`;
  document.getElementById("selector-nodo").innerHTML = RIESGOS.map(r =>
    `<button type="button" data-clave="${r.clave}" aria-pressed="${r.nodo === elegido.nodo}">${r.nodo}</button>`).join("");
  const lim = LIMITE_NODO[elegido.nodo];
  document.getElementById("limite-unidad").textContent = `${lim.unidad} · al arrancar ${lim.inicial}`;
  const entrada = document.getElementById("limite-valor");
  if (document.activeElement !== entrada) entrada.placeholder = String(lim.inicial);

  const textos = { ok: ["bien", "Confirmado"], enviado: ["aviso", "Sin respuesta"], rechazado: ["critico", "Rechazado"], pendiente: ["gris", "Pendiente"] };
  const filas = tablero.comandos.filter(c => c.nodo === elegido.nodo).slice(0, 6).map(c => {
    const [clase, texto] = textos[c.estado] || ["gris", c.estado];
    const segundos = c.creado_at && c.respondido_at ? ((fecha(c.respondido_at) - fecha(c.creado_at)) / 1000) : null;
    const valor = c.accion === "actuador" || c.accion === "limite" ? ` ${esc(c.valor)}` : "";
    return `<tr><td class="num tenue">${esc(c.cmd_id)}</td><td>${esc(nombre(c.accion))}${valor}</td><td>${figura(clase, texto)}</td>
      <td class="respuesta">${c.respuesta ? esc(c.respuesta) : "—"}</td>
      <td class="num tenue">${segundos === null ? "—" : `${Math.max(0, segundos).toFixed(1)} s`}</td><td class="tenue num">${horaCorta(c.creado_at)}</td></tr>`;
  }).join("");
  document.getElementById("tabla-comandos").innerHTML = filas
    ? `<tr><th>Id</th><th>Comando</th><th>Estado</th><th>Respuesta del nodo</th><th>Tardó</th><th>Hora</th></tr>${filas}`
    : `<tr><td class="tenue">Todavía no se ha mandado ningún comando al ${elegido.nodo}.</td></tr>`;
}

function pintarLateral(ahora) {
  document.getElementById("lateral-nodos").innerHTML = RIESGOS.map(r => {
    const e = estadoNodo(nodoDe(r.nodo), ahora);
    return `<button type="button" class="lateral-nodo" data-clave="${r.clave}" aria-pressed="${r.clave === elegido.clave}">
      <span class="${e.clase}"><span class="figura"></span></span><b>${r.nodo}</b><span class="lateral-nombre">${r.nombre}</span><small>${esc(e.texto)}</small></button>`;
  }).join("");
}

function minigrafica(puntos, clase) {
  if (!puntos || puntos.length < 2) return "";
  const W = 200, H = 44, v = puntos.map(p => p.valor);
  let min = Math.min(...v), max = Math.max(...v);
  if (max - min < 1) { min -= .5; max += .5; }
  const x = k => k / (puntos.length - 1) * W, y = val => H - 4 - (val - min) / (max - min) * (H - 8);
  const linea = v.map((val, k) => `${x(k).toFixed(1)},${y(val).toFixed(1)}`).join(" ");
  return `<svg class="stat-traza ${clase}" viewBox="0 0 ${W} ${H}" preserveAspectRatio="none" aria-hidden="true"><polygon points="0,${H} ${linea} ${W},${H}"/><polyline points="${linea}"/></svg>`;
}

function pintarIndicadores() {
  const ind = tablero.indicadores;
  const lim = LIMITES_TEMPERATURA;
  const t = v => (v === null || v === undefined ? "—" : Number(v).toFixed(1));
  const minutos = Math.round(ind.minutos_fuera_rango || 0);
  const tiempo = minutos >= 60 ? `${Math.floor(minutos / 60)} h ${minutos % 60}` : String(minutos);
  const fuera = ind.temp_actual !== null && (ind.temp_actual > lim.max || ind.temp_actual < lim.min);
  const traza = historias["N1|temperatura"] || [];
  const paneles = [
    { nombre: "Temperatura actual", valor: t(ind.temp_actual), unidad: ind.temp_actual === null ? "" : "°C", pie: "N1 · última lectura guardada", clase: fuera ? "critico" : "", traza },
    { nombre: "Promedio 24 h", valor: t(ind.temp_promedio), unidad: ind.temp_promedio === null ? "" : "°C",
      pie: ind.temp_promedio === null ? "N1 · sin lecturas" : `mín ${t(ind.temp_minima)} · máx ${t(ind.temp_maxima)} °C`, clase: "", traza },
    { nombre: "Tiempo fuera de rango", valor: tiempo, unidad: minutos >= 60 ? "min" : "min", pie: "suma de alertas de temperatura", clase: minutos > 0 ? "critico" : "" },
    { nombre: "Aperturas", valor: String(ind.aperturas), unidad: "", pie: "tapa más de 30 s (N2) y luz (N4)", clase: ind.aperturas > 0 ? "aviso" : "" },
    { nombre: "Incidentes de manejo", valor: String(ind.incidentes_manejo), unidad: "", pie: "golpe o inclinación (N3) y peso (N5)", clase: ind.incidentes_manejo > 0 ? "aviso" : "" }
  ];
  document.getElementById("indicadores").innerHTML = paneles.map(s => `
    <li class="panel stat ${s.clase}">
      <span class="stat-nombre">${esc(s.nombre)}</span>
      <span class="stat-valor num">${esc(s.valor)}${s.unidad ? `<small>${esc(s.unidad)}</small>` : ""}</span>
      <span class="stat-pie">${esc(s.pie)}</span>
      ${s.traza ? minigrafica(s.traza, s.clase) : ""}
    </li>`).join("");
}

let mqttPausado = false;
let mqttTodos = false;
const mqttVistos = new Set();
let mqttPrimeraVez = true;

function pintarMqtt() {
  if (mqttPausado) return;
  document.getElementById("bitacora-titulo").textContent = mqttTodos ? "Mensajes MQTT · todos los nodos" : `Mensajes MQTT del ${elegido.nodo}`;
  const todos = tablero.mqtt_recientes || [];
  const nuevos = new Set();
  for (const m of todos) {
    const clave = m.hora + m.topico + m.texto;
    if (!mqttPrimeraVez && !mqttVistos.has(clave)) nuevos.add(clave);
    mqttVistos.add(clave);
  }
  const lista = todos.filter(m => mqttTodos || m.nodo === elegido.nodo).slice(0, 10);
  const filas = lista.map(m => {
    const sale = m.direccion === "salida";
    const tipo = m.topico.split("/").pop();
    const resultado = sale ? figura("aviso", m.detalle && m.detalle.startsWith("por ") ? `Enviado ${m.detalle}` : "Enviado")
      : m.resultado !== "aceptado" ? figura("critico", "Rechazado")
      : m.firma ? figura("bien", "Firma válida")
      : figura("gris", "Aviso del broker");
    const nuevo = nuevos.has(m.hora + m.topico + m.texto);
    const clases = [m.resultado === "rechazado" ? "rechazado" : "", nuevo ? "nuevo" : ""].join(" ").trim();
    return `<tr class="${clases}" title="${esc(m.detalle)}">
      <td class="num">${hora(m.hora)}</td>
      <td class="sentido">${sale ? `<span class="sale">API → ${esc(m.nodo)}</span>` : `${esc(m.nodo)} → API`}</td>
      <td class="topico">${esc(tipo)}</td>
      <td class="mensaje-mqtt">${esc(m.texto)}</td>
      <td class="tenue num solo-ancho">${esc(m.firma || "sin firma")}</td>
      <td class="revision">${resultado}</td></tr>`;
  }).join("");
  document.getElementById("tabla-mqtt").innerHTML =
    `<tr><th>Hora</th><th>Sentido</th><th>Tópico</th><th>Mensaje</th><th class="solo-ancho">Firma</th><th>Revisión</th></tr>` +
    (filas || `<tr><td colspan="6" class="tenue">No ha llegado ningún mensaje MQTT${mqttTodos ? "" : ` del ${esc(elegido.nodo)}`} desde que arrancó la API.</td></tr>`);
  mqttPrimeraVez = false;
}

function pintarAlertas() {
  const filas = tablero.eventos.slice(0, 6).map(e => `
    <tr><td><b>${esc(e.nodo)}</b></td><td>${esc(nombre(e.tipo))}</td><td>${horaCorta(e.inicio_at)}</td>
    <td>${e.fin_at ? `<span class="tenue">${duracion(e.duracion_s)}</span>` : figura("critico", "Abierta")}</td></tr>`).join("");
  document.getElementById("tabla-alertas").innerHTML = filas
    ? `<tr><th>Nodo</th><th>Alerta</th><th>Inicio</th><th>Duración</th></tr>${filas}`
    : `<tr><td class="tenue">Sin alertas en las últimas 24 h.</td></tr>`;
}

// comandos

function mostrarMensaje(texto, tipo) {
  const p = document.getElementById("mensaje-comando");
  p.textContent = texto;
  p.className = "mensaje " + (tipo || "");
}

async function mandarComando(nodo, accion, valor) {
  const clave = document.getElementById("clave").value.trim();
  if (!clave) {
    document.querySelector(".config").open = true;
    document.getElementById("clave").focus();
    mostrarMensaje("Escribe la clave del tablero (abajo) para mandar comandos.", "error");
    return;
  }
  sessionStorage.setItem("claveTablero", clave);
  const botones = document.querySelectorAll("#botones button, #boton-url");
  botones.forEach(b => (b.disabled = true));
  mostrarMensaje("Mandando…");
  try {
    const r = await fetch("/api/comandos", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-Clave": clave },
      body: JSON.stringify({ nodo, accion, valor })
    });
    const json = await r.json();
    const ids = json.datos ? " (" + json.datos.map(c => c.cmd_id).join(", ") + ")" : "";
    mostrarMensaje((json.mensaje || json.title || "Sin respuesta de la API") + ids, json.exito ? "ok" : "error");
    const publicado = document.getElementById("publicado");
    if (json.exito && json.datos && json.datos.length) {
      const c = json.datos[0];
      const corte = c.mensaje.lastIndexOf("|");
      publicado.innerHTML = `Publicado en <code>${esc(c.topico)}</code>: <code>${esc(c.mensaje.slice(0, corte + 1))}${esc(c.mensaje.slice(corte + 1, corte + 11))}…</code>` +
        (json.datos.length > 1 ? ` y ${json.datos.length - 1} nodos más` : "");
    } else {
      publicado.textContent = "";
    }
  } catch (error) {
    mostrarMensaje("No pude hablar con la API: " + error.message, "error");
  } finally {
    botones.forEach(b => (b.disabled = false));
  }
  actualizar();
}


function pintarBotonTema() {
  const oscuro = document.documentElement.dataset.tema === "oscuro";
  const sol = '<svg viewBox="0 0 24 24" aria-hidden="true"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M2 12h2M20 12h2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>';
  const luna = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z"/></svg>';
  const boton = document.getElementById("boton-tema");
  boton.innerHTML = oscuro ? `${sol}Claro` : `${luna}Oscuro`;
  boton.setAttribute("aria-label", oscuro ? "Cambiar a modo claro" : "Cambiar a modo oscuro");
}

function cambiarTema() {
  const nuevo = document.documentElement.dataset.tema === "oscuro" ? "claro" : "oscuro";
  document.documentElement.dataset.tema = nuevo;
  localStorage.setItem("temaTablero", nuevo);
  C = TEMAS[nuevo];
  pintarBotonTema();
  if (tablero) actualizar();
}

function aplicarVista() {
  const pedida = (location.hash.match(/^#\/(\w+)/) || [])[1];
  vista = VISTAS[pedida] ? pedida : "resumen";
  document.body.dataset.vista = vista;
  document.querySelectorAll("[data-vistas]").forEach(el => { el.hidden = !el.dataset.vistas.split(" ").includes(vista); });
  document.querySelectorAll(".lateral a[data-vista]").forEach(a => a.classList.toggle("activo", a.dataset.vista === vista));
  document.getElementById("vista-nombre").textContent = VISTAS[vista];
  if (vista === "base") cargarUltimas();
  if (tablero) { pintarVistas(fecha(tablero.hora)); dibujarGrafica(historias[`${elegido.nodo}|${variableElegida}`] || []); pintarLineaTiempo(fecha(tablero.hora)); }
}

function pintarVistas(ahora) {
  if (vista === "nodos") pintarFichas(ahora);
  if (vista === "base") pintarUltimas();
  if (vista === "comandos") pintarHistorial();
  if (vista === "configuracion") pintarParametros();
}

function pintarFichas(ahora) {
  document.getElementById("fichas").innerHTML = RIESGOS.map(r => {
    const n = nodoDe(r.nodo);
    const e = estadoNodo(n, ahora);
    const info = INFO_NODO[r.nodo];
    const vivo = n && n.lecturas_vivo.length ? n.lecturas_vivo.map(l => `${nombre(l.variable)} <b>${esc(valorConUnidad(l.variable, l.valor, l.unidad))}</b>`).join(" · ") : "Sin lectura en vivo";
    const guardada = n && n.ultimas_guardadas.length ? n.ultimas_guardadas.map(m => `${nombre(m.variable)} <b>${esc(valorConUnidad(m.variable, m.valor, m.unidad))}</b>`).join(" · ") : "Sin lecturas guardadas";
    const lim = LIMITE_NODO[r.nodo];
    return `<article class="ficha${r.clave === elegido.clave ? " elegida" : ""}">
      <header><b>${r.nodo}</b><span>${esc(r.nombre)}</span>${figura(e.clase, e.texto)}</header>
      <dl>
        <dt>Responsable</dt><dd>${esc(info.responsable)}</dd>
        <dt>Sensor</dt><dd>${esc(info.sensor)}</dd>
        <dt>Actuador</dt><dd>${esc(info.actuador)}</dd>
        <dt>Alerta</dt><dd>${esc(info.alerta)}</dd>
        <dt>Límite</dt><dd>${lim.inicial} ${esc(lim.unidad)} al arrancar</dd>
        <dt>MAC</dt><dd class="mono">${info.mac}</dd>
        <dt>En vivo</dt><dd>${vivo}</dd>
        <dt>Guardado</dt><dd>${guardada}</dd>
        <dt>Último contacto</dt><dd>${hace(ultimoContacto(n), ahora)}</dd>
        <dt>Guardadas 24 h</dt><dd class="num">${n ? n.guardadas_24h : 0}${n && n.alertas_activas ? ` · <span class="est critico">${n.alertas_activas} alerta abierta</span>` : ""}</dd>
      </dl>
      <footer><button type="button" data-ver="${r.clave}">Ver gráfica</button><button type="button" data-mandar="${r.clave}">Comandos</button></footer>
    </article>`;
  }).join("");
}

async function cargarUltimas() {
  try {
    const r = await fetch(`/api/mediciones?limite=40${filtroBase ? `&nodo=${filtroBase}` : ""}`, { cache: "no-store" });
    const json = await r.json();
    ultimasBase = json.datos || [];
  } catch { ultimasBase = []; }
  pintarUltimas();
}

function pintarUltimas() {
  document.getElementById("filtro-base").innerHTML = ["", "N1", "N2", "N3", "N4", "N5"].map(n =>
    `<button type="button" data-filtro="${n}" aria-pressed="${n === filtroBase}">${n || "Todos"}</button>`).join("");
  const filas = ultimasBase.map(m => `<tr><td class="num tenue">${esc(m.id)}</td><td class="num">${fechaCorta(m.recibido_at)} ${hora(m.recibido_at)}</td>
    <td><b>${esc(m.nodo)}</b></td><td>${esc(nombre(m.variable))}</td><td class="num">${esc(valorConUnidad(m.variable, m.valor, m.unidad))}</td>
    <td class="tenue">${esc(m.motivo || "—")}</td><td class="num tenue">${m.seq ?? "—"}</td></tr>`).join("");
  document.getElementById("tabla-ultimas").innerHTML = filas
    ? `<tr><th>id</th><th>Recibida</th><th>Nodo</th><th>Variable</th><th>Valor</th><th>Motivo</th><th>seq</th></tr>${filas}`
    : `<tr><td class="tenue">Todavía no hay lecturas guardadas${filtroBase ? ` del ${filtroBase}` : ""}.</td></tr>`;
}

function pintarHistorial() {
  const textos = { ok: ["bien", "Confirmado"], enviado: ["aviso", "Sin respuesta"], rechazado: ["critico", "Rechazado"], pendiente: ["gris", "Pendiente"] };
  const filas = tablero.comandos.map(c => {
    const [clase, texto] = textos[c.estado] || ["gris", c.estado];
    const segundos = c.creado_at && c.respondido_at ? ((fecha(c.respondido_at) - fecha(c.creado_at)) / 1000) : null;
    return `<tr><td class="num tenue">${esc(c.cmd_id)}</td><td><b>${esc(c.nodo)}</b></td><td>${esc(nombre(c.accion))}${c.valor && c.valor !== "-" ? ` <span class="mono">${esc(c.valor)}</span>` : ""}</td>
      <td>${figura(clase, texto)}</td><td class="respuesta">${c.respuesta ? esc(c.respuesta) : "—"}</td>
      <td class="num tenue">${segundos === null ? "—" : `${Math.max(0, segundos).toFixed(1)} s`}</td><td class="num tenue">${fechaCorta(c.creado_at)} ${hora(c.creado_at)}</td></tr>`;
  }).join("");
  document.getElementById("tabla-historial").innerHTML = filas
    ? `<tr><th>Id</th><th>Nodo</th><th>Comando</th><th>Estado</th><th>Respuesta del nodo</th><th>Tardó</th><th>Enviado</th></tr>${filas}`
    : `<tr><td class="tenue">Todavía no se ha mandado ningún comando.</td></tr>`;
}

function pintarParametros() {
  const filas = [
    ["Broker MQTT", "broker.hivemq.com:1883 · prefijo insutrack/equipo"],
    ["Estado del broker", tablero.mqtt_conectado ? "Conectado" : "Desconectado"],
    ["Base de datos", "MySQL iot_reto en el servidor del Tec"],
    ["Lectura en vivo (MQTT)", "Cada 5 s por nodo; no se guarda"],
    ["Latido a la API (HTTPS)", "Cada 30 s en la demo; 5 min en operación normal"],
    ["Refresco del tablero", "GET /api/tablero cada 3 s · gráficas cada 6 s"],
    ["Límites de temperatura", `${LIMITES_TEMPERATURA.min}–${LIMITES_TEMPERATURA.max} °C en la demo · 2–8 °C del producto`],
    ["Firma", "HMAC-SHA256 con una llave por nodo"],
    ["Mensajes en vivo recibidos", Number(tablero.mensajes_vivo).toLocaleString("es-MX")],
    ["Mensajes rechazados", Number(tablero.mensajes_rechazados).toLocaleString("es-MX")]
  ];
  document.getElementById("tabla-parametros").innerHTML = filas.map(([a, b]) => `<tr><td class="tenue">${esc(a)}</td><td>${esc(b)}</td></tr>`).join("");
}

// arranque

function elegir(clave, variable) {
  elegido = RIESGOS.find(r => r.clave === clave) || RIESGOS[0];
  variableElegida = elegido.variables.includes(variable) ? variable : elegido.variables[0];
  zoomGrafica = null;
  const repintar = () => {
    if (!tablero) return;
    const ahora = fecha(tablero.hora);
    pintarDetalle(); actualizarMedidores(ahora); actualizarCaja(ahora); pintarComandos(); pintarMqtt(); pintarLateral(ahora);
  };
  repintar();
  cargarHistorias().then(repintar);
}

function iniciar() {
  construirCaja();
  construirMedidores();
  iniciarLineaTiempo();
  document.getElementById("medidores").addEventListener("click", e => {
    const m = e.target.closest(".medidor");
    if (m) elegir(m.dataset.clave, m.dataset.variable);
  });
  const dibujo = document.getElementById("caja");
  dibujo.addEventListener("click", e => {
    const n = e.target.closest(".c-nodo");
    if (n) elegir(n.dataset.clave);
  });
  dibujo.addEventListener("keydown", e => {
    const n = e.target.closest(".c-nodo");
    if (n && (e.key === "Enter" || e.key === " ")) { e.preventDefault(); elegir(n.dataset.clave); }
  });
  document.getElementById("boton-zoom").addEventListener("click", () => { zoomGrafica = null; firmaGrafica = ""; pintarDetalle(); });
  window.addEventListener("mouseup", () => {
    if (!arrastre) return;
    const a = arrastre;
    arrastre = null;
    if (Math.abs(a.x1 - a.x0) > 8) zoomGrafica = { t0: a.aTiempo(Math.min(a.x0, a.x1)), t1: a.aTiempo(Math.max(a.x0, a.x1)) };
    firmaGrafica = "";
    if (tablero) pintarDetalle();
  });
  window.addEventListener("resize", () => {
    if (!tablero) return;
    firmaGrafica = "";
    pintarDetalle();
    pintarLineaTiempo(fecha(tablero.hora));
  });
  document.getElementById("variables").addEventListener("click", e => {
    const b = e.target.closest("button[data-variable]");
    if (!b) return;
    variableElegida = b.dataset.variable;
    zoomGrafica = null;
    cargarHistorias().then(() => { pintarDetalle(); if (tablero) actualizarMedidores(fecha(tablero.hora)); });
  });
  document.getElementById("selector-nodo").addEventListener("click", e => {
    const b = e.target.closest("button[data-clave]");
    if (b) elegir(b.dataset.clave);
  });
  document.getElementById("lateral-nodos").addEventListener("click", e => {
    const b = e.target.closest("button[data-clave]");
    if (!b) return;
    elegir(b.dataset.clave);
    if (vista !== "nodos" && vista !== "resumen") location.hash = "#/nodos";
  });
  document.getElementById("boton-limite").addEventListener("click", () => {
    const valor = document.getElementById("limite-valor").value.trim();
    if (!valor) { mostrarMensaje(`Escribe el nuevo límite del ${elegido.nodo}.`, "error"); return; }
    mandarComando(elegido.nodo, "limite", valor);
  });
  window.addEventListener("hashchange", aplicarVista);
  document.getElementById("boton-tema").addEventListener("click", cambiarTema);
  pintarBotonTema();
  document.getElementById("fichas").addEventListener("click", e => {
    const ver = e.target.closest("button[data-ver]"), mandar = e.target.closest("button[data-mandar]");
    if (ver) { elegir(ver.dataset.ver); document.getElementById("panel-grafica").scrollIntoView({ behavior: "smooth", block: "start" }); }
    if (mandar) { elegir(mandar.dataset.mandar); location.hash = "#/comandos"; }
  });
  document.getElementById("filtro-base").addEventListener("click", e => {
    const b = e.target.closest("button[data-filtro]");
    if (!b) return;
    filtroBase = b.dataset.filtro;
    cargarUltimas();
  });
  document.getElementById("rango").addEventListener("click", e => {
    const b = e.target.closest("button[data-rango]");
    if (!b) return;
    limiteHistoria = Number(b.dataset.rango);
    zoomGrafica = null;
    document.querySelectorAll("#rango button").forEach(x => x.setAttribute("aria-pressed", x === b));
    cargarHistorias().then(pintarDetalle);
  });
  document.getElementById("botones").addEventListener("click", e => {
    const b = e.target.closest("button[data-accion]");
    if (b) mandarComando(elegido.nodo, b.dataset.accion, b.dataset.valor);
  });
  document.getElementById("boton-url").addEventListener("click", () => {
    const url = document.getElementById("url-publica").value.trim();
    if (!url) { mostrarMensaje("Pega la URL https que imprimió tunel.bat.", "error"); return; }
    mandarComando("todos", "api_url", url);
  });
  document.getElementById("boton-pausa").addEventListener("click", e => {
    mqttPausado = !mqttPausado;
    e.currentTarget.setAttribute("aria-pressed", mqttPausado);
    e.currentTarget.textContent = mqttPausado ? "Reanudar" : "Pausar";
    if (!mqttPausado && tablero) pintarMqtt();
  });
  document.getElementById("boton-todos").addEventListener("click", e => {
    mqttTodos = !mqttTodos;
    e.currentTarget.setAttribute("aria-pressed", mqttTodos);
    if (tablero) { const p = mqttPausado; mqttPausado = false; pintarMqtt(); mqttPausado = p; }
  });
  document.getElementById("clave").value = sessionStorage.getItem("claveTablero") || "";

  aplicarVista();
  actualizar();
  setInterval(actualizar, INTERVALO_MS);
  setInterval(() => { if (vista === "base") cargarUltimas(); }, 6000);
  setInterval(ticTapa, 1000);
}

iniciar();
