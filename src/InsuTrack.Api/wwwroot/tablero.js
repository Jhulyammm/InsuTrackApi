// tablero.js - "Hoja de recepción" de InsuTrack.
// Cada 3 s pide GET /api/tablero (todo en una llamada). Cada 6 s pide la historia guardada de cada riesgo
// (GET /api/mediciones). Tocar un renglón abre su detalle y apunta los comandos a ese nodo.

const INTERVALO_MS = 3000;

// Límites que usan los nodos. En la demo el N1 está en MODO_DEMO (18 a 25 °C) para poder provocar la alerta en el salón;
// el rango real del producto es 2 a 8 °C. Si se apaga MODO_DEMO en el sketch, cambiar aquí a 2 y 8.
const LIMITES_TEMPERATURA = { min: 18, max: 25, demo: true };

// Los cinco riesgos de la lámina "El reto", cada uno con su nodo, sus alertas y sus variables.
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
  golpe: "Golpe", luz: "Luz adentro", peso_incorrecto: "Peso incorrecto", leer_ahora: "Leer ahora", actuador: "Actuador", api_url: "URL de la API"
};
const VARIABLES_SI_NO = ["tapa_abierta", "movimiento"];
const DECIMALES = { temperatura: 1, humedad: 0, aceleracion: 2, inclinacion: 0, luz_adc: 0, peso: 0 };
// Lo mínimo que abarca el eje de cada historia, para que el ruido de un sensor (9 contra 8 ADC) no parezca un cambio enorme.
const RANGO_MINIMO = { temperatura: 4, humedad: 20, aceleracion: 1.5, inclinacion: 30, luz_adc: 30, peso: 100 };

let tablero = null;                 // la última respuesta de /api/tablero
let historias = {};                 // nodo|variable -> lecturas guardadas (de la más vieja a la más nueva)
let elegido = RIESGOS[0];           // el renglón abierto en el detalle
let variableElegida = "temperatura";
let ultimoVeredicto = "";
let vuelta = 0;

// utilidades

function esc(texto) {
  return String(texto ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}
const fecha = texto => (texto ? new Date(texto) : null);
const hora = texto => { const f = fecha(texto); return f ? f.toLocaleTimeString("es-MX", { hour12: false }) : "—"; };
const horaCorta = texto => { const f = fecha(texto); return f ? f.toLocaleTimeString("es-MX", { hour: "2-digit", minute: "2-digit", hour12: false }) : "—"; };
const nombre = clave => NOMBRES[clave] || clave;
const figura = (clase, texto) => `<span class="est ${clase}"><span class="figura"></span>${esc(texto)}</span>`;

// "hace 5 s": se compara contra la hora del servidor, no contra el reloj de esta compu.
function hace(desde, ahora) {
  const f = desde instanceof Date ? desde : fecha(desde);
  if (!f) return "sin datos";
  const s = Math.max(0, Math.round((ahora - f) / 1000));
  if (s < 60) return `hace ${s} s`;
  if (s < 3600) return `hace ${Math.round(s / 60)} min`;
  return `hace ${Math.round(s / 3600)} h`;
}

function unidad(u) { return u === "C" ? "°C" : (u || ""); }   // el DHT11 manda "C"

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

// Último contacto = lo más reciente entre el mensaje en vivo (MQTT) y la última lectura guardada (HTTP).
function ultimoContacto(nodo) {
  if (!nodo) return null;
  const a = fecha(nodo.ultimo_vivo_at), b = fecha(nodo.ultima_guardada_at);
  return a && b ? (a > b ? a : b) : (a || b);
}

// Primero se revisa si el nodo sigue hablando; solo un nodo vivo puede estar "En alerta" o "En línea".
// (Una alerta abierta de un nodo callado sigue en su renglón, pero el nodo se marca sin contacto.)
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

// El veredicto y la evidencia de cada renglón, con las palabras de ese riesgo.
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
    if (r.abiertas > 0) { clase = "critico"; veredicto = "Fuera de rango"; }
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

  // Un nodo callado no puede decir "ahora": se enseña su última lectura y hace cuánto fue.
  const callado = estado.texto === "Sin contacto" || estado.texto === "Desconectado";
  if (!conDatos) { clase = "gris"; veredicto = "Sin datos"; evidencia = `El ${riesgo.nodo} no ha mandado nada todavía`; }
  else if (callado) {
    const ultima = vivo ? `<b>${esc(valorConUnidad(principal, vivo.valor, vivo.unidad))}</b>` : "sin lectura";
    evidencia = `Última lectura ${hace(ultimoContacto(nodo), ahora)}: ${ultima}${ultimo}`;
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

  // Cada 6 s se vuelve a pedir la historia guardada de los cinco riesgos (y la del detalle).
  if (vuelta % 2 === 0) await cargarHistorias();
  vuelta++;

  const ahora = fecha(tablero.hora);
  pintarConexiones(ahora);
  pintarVeredicto(ahora);
  pintarRiesgos(ahora);
  pintarDetalle();
  pintarNodos(ahora);
  pintarFlujo();
  pintarComandos();
  pintarAlertas();
}

async function cargarHistorias() {
  const pedidos = RIESGOS.map(r => ({ nodo: r.nodo, variable: r.variables[0], limite: 30 }));
  if (!pedidos.some(p => p.nodo === elegido.nodo && p.variable === variableElegida)) pedidos.push({ nodo: elegido.nodo, variable: variableElegida, limite: 60 });
  else pedidos.find(p => p.nodo === elegido.nodo && p.variable === variableElegida).limite = 60;

  await Promise.all(pedidos.map(async p => {
    try {
      const r = await fetch(`/api/mediciones?nodo=${p.nodo}&variable=${p.variable}&limite=${p.limite}`, { cache: "no-store" });
      const json = await r.json();
      historias[`${p.nodo}|${p.variable}`] = (json.datos || []).slice().reverse();
    } catch { /* si falla una, las demás siguen */ }
  }));
}

// encabezado

function pintarConexiones(ahora) {
  document.getElementById("chip-mqtt").innerHTML = tablero.mqtt_conectado ? figura("bien", "MQTT conectado") : figura("critico", "MQTT desconectado");
  document.getElementById("chip-base").innerHTML = figura("bien", "Base de datos ok");
  document.getElementById("chip-hora").textContent = `${ahora.toLocaleTimeString("es-MX", { hour12: false })} · cada 3 s`;

  // La base no tiene "viaje": se muestra desde la primera lectura guardada de las últimas 24 h.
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
    void panel.offsetWidth;          // reinicia la animación solo cuando el veredicto cambia
    panel.classList.add("cambio");
    ultimoVeredicto = texto;
  }
}

// "a, b y c". Si la última frase ya trae su propia "y" ("N2, N3 y N4 no reportan"), va después de punto y coma.
const unir = lista => {
  if (lista.length < 2) return lista[0];
  const ultima = lista[lista.length - 1];
  const resto = lista.slice(0, -1);
  if (ultima.includes(" y ")) return (resto.length > 1 ? resto.slice(0, -1).join(", ") + " y " + resto[resto.length - 1] : resto[0]) + "; " + ultima;
  return resto.join(", ") + " y " + ultima;
};

// El veredicto de la carga: intacta (verde), en riesgo (ámbar) o rota (rojo); gris si no hay datos de temperatura.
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

  let clase, titulo, detalle;
  if (temp.clase === "gris") {
    clase = "gris"; titulo = "Sin datos de temperatura";
    detalle = "El N1 no ha mandado lecturas: no se puede decir si la cadena de frío se mantuvo.";
  } else if (activa || ind.minutos_fuera_rango > 0) {
    clase = "critico"; titulo = "Cadena de frío rota";
    if (activa) {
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
    if (temp.callado) detalle += ` El N1 no reporta desde ${hace(temp.contacto, ahora)}.`;
    if (otros.length) detalle += ` Además: ${unir(otros)}.`;
  } else if (temp.callado) {
    const t = vivoDe(n1, "temperatura") || guardadoDe(n1, "temperatura");
    clase = "gris"; titulo = "Sin datos recientes de temperatura";
    detalle = `El N1 no reporta desde ${hace(temp.contacto, ahora)}${t ? `; su última lectura fue <b>${Number(t.valor).toFixed(1)} °C</b>` : ""}.`;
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

  // La pantalla de la caja: la temperatura en vivo del N1 (o la última guardada).
  const t = vivoDe(n1, "temperatura") || guardadoDe(n1, "temperatura");
  const h = vivoDe(n1, "humedad") || guardadoDe(n1, "humedad");
  const caja = document.getElementById("pantalla-temp");
  caja.className = "pantalla-temp num" + (temp.clase === "critico" ? " critico" : "") + (temp.callado ? " viejo" : "");
  caja.innerHTML = t ? `${Number(t.valor).toFixed(1)}<small>°C</small>` : "—";
  document.getElementById("pantalla-rango").innerHTML =
    `${lim.demo ? "Límites de la demo" : "Rango"} <b>${lim.min}–${lim.max}&nbsp;°C</b>${lim.demo ? " (producto 2–8&nbsp;°C)" : ""}` +
    `${h ? `<br>Humedad ${Math.round(h.valor)}&nbsp;%` : ""}`;
}

// "1 apertura larga de la tapa", "2 golpes", "el N4 no reporta desde hace 7 min"... (lo que no es temperatura).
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
  // Los nodos callados (menos el N1, que ya tiene su propio veredicto), en una sola mención.
  const ahora = fecha(tablero.hora);
  const callados = evaluaciones.slice(1).map((e, i) => ({ e, nodo: RIESGOS[i + 1].nodo })).filter(c => c.e.callado);
  if (callados.length === 1) frases.push(`el ${callados[0].nodo} no reporta desde ${hace(callados[0].e.contacto, ahora)}`);
  else if (callados.length > 1) frases.push(`${unir(callados.map(c => c.nodo))} no reportan`);
  return frases;
}

// hoja de recepción

function pintarRiesgos(ahora) {
  const caja = document.getElementById("riesgos");
  caja.innerHTML = RIESGOS.map(riesgo => {
    const e = evaluar(riesgo, ahora);
    const elegidoAqui = riesgo.clave === elegido.clave;
    return `
      <button type="button" class="riesgo" role="listitem" data-clave="${riesgo.clave}" aria-pressed="${elegidoAqui}">
        <span class="ico ${e.clase === "bien" ? "" : e.clase}"><svg viewBox="0 0 24 24" aria-hidden="true">${riesgo.icono}</svg></span>
        <span class="riesgo-nombre">${riesgo.nombre}<small>${riesgo.nodo} · ${riesgo.sensor}</small></span>
        ${figura(e.clase, e.veredicto)}
        <span class="riesgo-evidencia">${e.evidencia}</span>
        ${historiaChica(riesgo)}
        <span class="riesgo-hace">${e.contacto ? hace(e.contacto, ahora) : "—"}</span>
      </button>`;
  }).join("");
}

// La historia guardada de la variable principal, en chico (con la banda segura en la temperatura).
function historiaChica(riesgo) {
  const variable = riesgo.variables[0];
  const puntos = historias[`${riesgo.nodo}|${variable}`] || [];
  const W = 150, H = 36;
  if (puntos.length < 2) return `<svg class="historia" viewBox="0 0 ${W} ${H}" aria-hidden="true"><line x1="0" y1="${H / 2}" x2="${W}" y2="${H / 2}" stroke="rgba(18,194,244,.18)" stroke-dasharray="3 4"/></svg>`;
  const valores = puntos.map(p => p.valor);
  let min = Math.min(...valores), max = Math.max(...valores);
  const siNo = VARIABLES_SI_NO.includes(variable);
  if (siNo) { min = 0; max = 1; }
  if (variable === "temperatura") { min = Math.min(min, LIMITES_TEMPERATURA.min); max = Math.max(max, LIMITES_TEMPERATURA.max); }
  const falta = (RANGO_MINIMO[variable] || 0) - (max - min);
  if (!siNo && falta > 0) { min -= falta / 2; max += falta / 2; }
  if (min === max) { min -= 1; max += 1; }
  const x = i => i * W / (puntos.length - 1);
  const y = v => 3 + (1 - (v - min) / (max - min)) * (H - 6);
  let s = "";
  if (variable === "temperatura") s += `<rect x="0" y="${y(LIMITES_TEMPERATURA.max)}" width="${W}" height="${y(LIMITES_TEMPERATURA.min) - y(LIMITES_TEMPERATURA.max)}" fill="rgba(18,194,244,.07)"/>`;
  // Un sí/no (tapa, movimiento) se dibuja en escalones: abierta o cerrada, no "media abierta".
  const trazo = siNo
    ? puntos.map((p, i) => (i === 0 ? `${x(0)},${y(p.valor)}` : `${x(i).toFixed(1)},${y(puntos[i - 1].valor)} ${x(i).toFixed(1)},${y(p.valor)}`)).join(" ")
    : puntos.map((p, i) => `${x(i).toFixed(1)},${y(p.valor).toFixed(1)}`).join(" ");
  s += `<polyline fill="none" stroke="#12c2f4" stroke-width="2" stroke-linejoin="round" points="${trazo}"/>`;
  if (variable === "temperatura") {
    puntos.forEach((p, i) => { if (p.valor > LIMITES_TEMPERATURA.max || p.valor < LIMITES_TEMPERATURA.min) s += `<circle cx="${x(i)}" cy="${y(p.valor)}" r="2.5" fill="#f04747"/>`; });
  }
  return `<svg class="historia" viewBox="0 0 ${W} ${H}" role="img" aria-label="${puntos.length} lecturas guardadas de ${nombre(variable)}">${s}</svg>`;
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

function dibujarGrafica(puntos) {
  const caja = document.getElementById("grafica");
  if (puntos.length === 0) {
    caja.innerHTML = `<div class="vacio">Sin lecturas guardadas de ${esc(nombre(variableElegida).toLowerCase())} en el ${elegido.nodo}.</div>`;
    return;
  }

  const ancho = Math.max(caja.clientWidth, 320), alto = 230;
  const m = { izq: 46, der: 14, arr: 14, aba: 28 };
  const tiempos = puntos.map(p => fecha(p.recibido_at).getTime());
  let tMin = Math.min(...tiempos), tMax = Math.max(...tiempos);
  if (tMin === tMax) { tMin -= 30000; tMax += 30000; }
  let vMin = Math.min(...puntos.map(p => p.valor)), vMax = Math.max(...puntos.map(p => p.valor));
  const esTemp = variableElegida === "temperatura";
  if (VARIABLES_SI_NO.includes(variableElegida)) { vMin = 0; vMax = 1; }
  if (esTemp) { vMin = Math.min(vMin, LIMITES_TEMPERATURA.min); vMax = Math.max(vMax, LIMITES_TEMPERATURA.max); }
  if (vMin === vMax) { vMin -= 1; vMax += 1; }
  const holgura = (vMax - vMin) * .1; vMin -= holgura; vMax += holgura;

  const x = t => m.izq + (t - tMin) / (tMax - tMin) * (ancho - m.izq - m.der);
  const y = v => m.arr + (1 - (v - vMin) / (vMax - vMin)) * (alto - m.arr - m.aba);

  let s = "";
  if (esTemp) {
    s += `<rect x="${m.izq}" y="${y(LIMITES_TEMPERATURA.max)}" width="${ancho - m.izq - m.der}" height="${y(LIMITES_TEMPERATURA.min) - y(LIMITES_TEMPERATURA.max)}" fill="rgba(18,194,244,.05)"/>`;
    for (const l of [LIMITES_TEMPERATURA.max, LIMITES_TEMPERATURA.min]) {
      s += `<line x1="${m.izq}" x2="${ancho - m.der}" y1="${y(l)}" y2="${y(l)}" stroke="#12c2f4" stroke-opacity=".45" stroke-dasharray="5 5"/>`;
    }
    s += `<text x="${m.izq + 6}" y="${y(LIMITES_TEMPERATURA.max) - 6}" font-size="11.5" fill="#12c2f4">límite ${LIMITES_TEMPERATURA.max} °C</text>`;
    s += `<text x="${m.izq + 6}" y="${y(LIMITES_TEMPERATURA.min) + 15}" font-size="11.5" fill="#12c2f4">límite ${LIMITES_TEMPERATURA.min} °C</text>`;
  }
  // Marcas del eje en números redondos (18, 20, 22...), no 17.2 / 20.4.
  const pasoIdeal = (vMax - vMin) / 4;
  const paso = [0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000].find(p => p >= pasoIdeal) || pasoIdeal;
  for (let v = Math.ceil(vMin / paso) * paso; v <= vMax + 1e-9; v += paso) {
    s += `<line x1="${m.izq}" x2="${ancho - m.der}" y1="${y(v)}" y2="${y(v)}" stroke="rgba(18,194,244,.08)"/>`;
    s += `<text x="${m.izq - 8}" y="${y(v) + 4}" text-anchor="end" font-size="12.5" fill="#8fabbf">${v.toFixed(paso < 1 ? 1 : 0)}</text>`;
  }
  s += `<text x="${m.izq}" y="${alto - 8}" font-size="12.5" fill="#8fabbf">${hora(puntos[0].recibido_at)}</text>`;
  s += `<text x="${ancho - m.der}" y="${alto - 8}" text-anchor="end" font-size="12.5" fill="#8fabbf">${hora(puntos[puntos.length - 1].recibido_at)}</text>`;
  s += `<polyline fill="none" stroke="#12c2f4" stroke-width="2" stroke-linejoin="round" stroke-linecap="round" points="${puntos.map((p, k) => `${x(tiempos[k]).toFixed(1)},${y(p.valor).toFixed(1)}`).join(" ")}"/>`;
  s += puntos.map((p, k) => {
    const fuera = esTemp && (p.valor > LIMITES_TEMPERATURA.max || p.valor < LIMITES_TEMPERATURA.min);
    return `<circle cx="${x(tiempos[k])}" cy="${y(p.valor)}" r="4" fill="${fuera ? "#f04747" : "#12c2f4"}" stroke="#071a2d" stroke-width="2"/>`;
  }).join("");
  s += `<line id="guia" y1="${m.arr}" y2="${alto - m.aba}" stroke="#eaf6fc" stroke-opacity=".5" visibility="hidden"/>`;
  s += `<rect id="zona" x="${m.izq}" y="0" width="${ancho - m.izq - m.der}" height="${alto}" fill="transparent"/>`;

  caja.innerHTML = `<svg width="${ancho}" height="${alto}" viewBox="0 0 ${ancho} ${alto}" role="img" aria-label="${esc(nombre(variableElegida))} del ${elegido.nodo}, ${puntos.length} lecturas guardadas">${s}</svg><div class="tooltip" id="tooltip"></div>`;

  const zona = document.getElementById("zona"), guia = document.getElementById("guia"), tip = document.getElementById("tooltip");
  zona.addEventListener("mousemove", evento => {
    const mx = evento.clientX - caja.getBoundingClientRect().left;
    let k = 0;
    for (let i = 1; i < puntos.length; i++) if (Math.abs(x(tiempos[i]) - mx) < Math.abs(x(tiempos[k]) - mx)) k = i;
    guia.setAttribute("x1", x(tiempos[k])); guia.setAttribute("x2", x(tiempos[k])); guia.setAttribute("visibility", "visible");
    tip.style.display = "block"; tip.style.left = x(tiempos[k]) + "px"; tip.style.top = y(puntos[k].valor) + "px";
    tip.textContent = `${valorConUnidad(puntos[k].variable, puntos[k].valor, puntos[k].unidad)} · ${hora(puntos[k].recibido_at)} · ${puntos[k].motivo || ""}`;
  });
  zona.addEventListener("mouseleave", () => { guia.setAttribute("visibility", "hidden"); tip.style.display = "none"; });
}

// columna técnica

function pintarNodos(ahora) {
  const filas = RIESGOS.map(r => {
    const n = nodoDe(r.nodo);
    const e = estadoNodo(n, ahora);
    const v = n && n.lecturas_vivo.length ? n.lecturas_vivo.find(l => l.variable === r.variables[0]) || n.lecturas_vivo[0] : null;
    const viejo = e.texto === "Sin contacto" || e.texto === "Desconectado";   // el valor ya no es "en vivo": se muestra apagado
    return `<tr><td><b>${r.nodo}</b></td><td>${figura(e.clase, e.texto)}</td>
      <td class="num${viejo ? " tenue" : ""}">${v ? esc(valorConUnidad(v.variable, v.valor, v.unidad)) : "—"}</td>
      <td class="tenue">${n && n.ultima_guardada_at ? hace(n.ultima_guardada_at, ahora) : "—"}</td></tr>`;
  }).join("");
  document.getElementById("tabla-nodos").innerHTML = `<tr><th>Nodo</th><th>Estado</th><th>En vivo</th><th>Guardado</th></tr>${filas}`;
}

// La cadena de la lámina "Arquitectura del sistema" con los números reales en cada tramo:
// nodos --MQTT (en vivo)--> API, nodos --HTTPS (lo representativo)--> API --> MySQL, y de regreso los comandos firmados.
function pintarFlujo() {
  const n = x => Number(x).toLocaleString("es-MX");
  const guardadas = tablero.indicadores.mediciones_guardadas_24h;
  const caja = (x, texto) => `<rect x="${x}" y="64" width="76" height="44" rx="7" fill="#04182b" stroke="#12c2f4" stroke-opacity=".6"/>
    <text x="${x + 38}" y="91" text-anchor="middle" font-size="15" font-weight="600" fill="#eaf6fc">${texto}</text>`;
  const etiqueta = (x, y, numero, texto, anclaje = "middle") => `<text x="${x}" y="${y}" text-anchor="${anclaje}" font-size="14" fill="#9db6c8"><tspan font-size="17" font-weight="700" fill="#eaf6fc">${numero}</tspan> ${texto}</text>`;
  document.getElementById("flujo").innerHTML = `
    <svg viewBox="0 0 370 180" role="img" aria-label="${n(tablero.mensajes_vivo)} mensajes en vivo por MQTT en HiveMQ, ${n(guardadas)} lecturas guardadas en 24 h, ${n(tablero.mensajes_rechazados)} rechazadas"
         font-family="Bahnschrift, Segoe UI, sans-serif">
      <defs><marker id="punta" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M1 1 9 5 1 9" fill="none" stroke="#12c2f4" stroke-width="1.6"/></marker></defs>
      ${caja(2, "5 nodos")}${caja(147, "API .NET")}${caja(292, "MySQL")}
      <line x1="80" y1="74" x2="145" y2="74" stroke="#12c2f4" stroke-width="1.6" marker-end="url(#punta)"/>
      <line x1="80" y1="98" x2="145" y2="98" stroke="#12c2f4" stroke-width="1.6" marker-end="url(#punta)"/>
      <line x1="225" y1="86" x2="290" y2="86" stroke="#12c2f4" stroke-width="1.6" marker-end="url(#punta)"/>
      ${etiqueta(4, 22, n(tablero.mensajes_vivo), "en vivo · MQTT (HiveMQ)", "start")}
      <line x1="112" y1="30" x2="112" y2="70" stroke="#9db6c8" stroke-opacity=".5" stroke-dasharray="2 3"/>
      ${etiqueta(366, 52, n(guardadas), "guardadas", "end")}
      ${etiqueta(112, 128, n(guardadas), "HTTPS")}
      <line x1="200" y1="110" x2="200" y2="128" stroke="#9db6c8" stroke-width="1.2"/>
      ${etiqueta(207, 146, n(tablero.mensajes_rechazados), "rechazados", "start")}
      <path d="M172 110 V172 H40 V112" fill="none" stroke="#12c2f4" stroke-opacity=".7" stroke-width="1.4" stroke-dasharray="4 4" marker-end="url(#punta)"/>
      <text x="98" y="161" text-anchor="middle" font-size="14" fill="#9db6c8">comandos firmados</text>
    </svg>`;
}

function pintarComandos() {
  document.getElementById("comandos-titulo").textContent = `Comandos firmados al ${elegido.nodo}`;
  const textos = { ok: ["bien", "Confirmado"], enviado: ["aviso", "Sin respuesta"], rechazado: ["critico", "Rechazado"], pendiente: ["gris", "Pendiente"] };
  const filas = tablero.comandos.slice(0, 6).map(c => {
    const [clase, texto] = textos[c.estado] || ["gris", c.estado];
    return `<tr><td class="num">${esc(c.cmd_id)}</td><td>${esc(nombre(c.accion))}${c.accion === "actuador" ? ` ${esc(c.valor)}` : ""}</td><td>${figura(clase, texto)}</td><td class="tenue">${horaCorta(c.creado_at)}</td></tr>`;
  }).join("");
  document.getElementById("tabla-comandos").innerHTML = filas || `<tr><td class="tenue">Todavía no se ha mandado ningún comando.</td></tr>`;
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
  sessionStorage.setItem("claveTablero", clave);   // solo mientras la pestaña esté abierta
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
  } catch (error) {
    mostrarMensaje("No pude hablar con la API: " + error.message, "error");
  } finally {
    botones.forEach(b => (b.disabled = false));
  }
  actualizar();
}

// arranque

function elegir(clave) {
  elegido = RIESGOS.find(r => r.clave === clave) || RIESGOS[0];
  variableElegida = elegido.variables[0];
  cargarHistorias().then(() => { if (tablero) { pintarDetalle(); pintarRiesgos(fecha(tablero.hora)); pintarComandos(); } });
}

function iniciar() {
  document.getElementById("riesgos").addEventListener("click", e => {
    const fila = e.target.closest(".riesgo");
    if (fila) elegir(fila.dataset.clave);
  });
  document.getElementById("variables").addEventListener("click", e => {
    const b = e.target.closest("button[data-variable]");
    if (!b) return;
    variableElegida = b.dataset.variable;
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
  document.getElementById("clave").value = sessionStorage.getItem("claveTablero") || "";

  actualizar();
  setInterval(actualizar, INTERVALO_MS);
}

iniciar();
