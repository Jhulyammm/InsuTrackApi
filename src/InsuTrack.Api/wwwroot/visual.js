// Parte visual del tablero: medidores en vivo, dibujo de la caja, línea de tiempo de alertas y avisos.
// Usa los datos y las funciones de tablero.js (tablero, historias, RIESGOS, elegir, estadoNodo...).

const LIMITE_GOLPE_G = 2;
const PESO_ESPERADO_G = 110;

const MEDIDORES = [
  { id: "temperatura", clave: "temperatura", nodo: "N1", variable: "temperatura", nombre: "Temperatura" },
  { id: "tapa", clave: "apertura", nodo: "N2", variable: "tapa_abierta", nombre: "Tapa" },
  { id: "inclinacion", clave: "impactos", nodo: "N3", variable: "inclinacion", nombre: "Inclinación" },
  { id: "golpes", clave: "impactos", nodo: "N3", variable: "aceleracion", nombre: "Golpes" },
  { id: "luz", clave: "luz", nodo: "N4", variable: "luz_adc", nombre: "Luz" },
  { id: "peso", clave: "peso", nodo: "N5", variable: "peso", nombre: "Peso" }
];

let desfaseReloj = 0;          // reloj de esta compu menos el del servidor, en ms
let eventosTodos = [];         // alertas para la línea de tiempo y las marcas de la gráfica
let rangoLinea = 15 * 60000;
let tapa = { estado: "sin", desde: null, limite: 30 };
let tapaVistaAbierta = null;

// lecturas y límites

// La lectura más nueva de una variable: en vivo (MQTT) o guardada (HTTPS).
function lecturaReciente(nodo, variable) {
  const v = vivoDe(nodo, variable), g = guardadoDe(nodo, variable);
  const deVivo = v ? { valor: Number(v.valor), unidad: v.unidad, hora: fecha(v.hora) } : null;
  const deBase = g ? { valor: Number(g.valor), unidad: g.unidad, hora: fecha(g.recibido_at) } : null;
  if (deVivo && deBase) return deVivo.hora >= deBase.hora ? deVivo : deBase;
  return deVivo || deBase;
}

// Límite de alerta del nodo: el del último comando "limite" que confirmó, o el de arranque.
function limiteActual(nodo) {
  const c = (tablero.comandos || []).find(c => c.nodo === nodo && c.accion === "limite" && c.estado === "ok");
  const n = c ? Number(c.valor) : NaN;
  return Number.isFinite(n) && n > 0 ? n : LIMITE_NODO[nodo].inicial;
}

const nodoCallado = estado => estado.texto !== "En línea" && estado.texto !== "En alerta";

async function cargarEventos() {
  try {
    const r = await fetch("/api/eventos?limite=200", { cache: "no-store" });
    const json = await r.json();
    if (json.exito) eventosTodos = json.datos || [];
  } catch { }
}

// medidores

const ARCO = { cx: 100, cy: 98, r: 76 };

function trazoArco(f0, f1) {
  const p = f => { const a = Math.PI * (1 - f); return `${(ARCO.cx + ARCO.r * Math.cos(a)).toFixed(1)} ${(ARCO.cy - ARCO.r * Math.sin(a)).toFixed(1)}`; };
  return `M${p(f0)} A${ARCO.r} ${ARCO.r} 0 0 1 ${p(f1)}`;
}

function svgArco() {
  return `<svg class="med-svg" viewBox="0 0 200 116" aria-hidden="true">
    <path class="m-pista" d="${trazoArco(0, 1)}"/>
    <g class="m-zonas"></g>
    <g class="m-aguja"><line x1="100" y1="98" x2="100" y2="36"/></g>
    <circle class="m-eje" cx="100" cy="98" r="5"/>
    <text class="m-min" x="24" y="114" text-anchor="middle"></text>
    <text class="m-max" x="176" y="114" text-anchor="middle"></text>
  </svg>`;
}

const ANILLO = { r: 44, largo: 2 * Math.PI * 44 };

function svgAnillo() {
  return `<svg class="med-svg" viewBox="0 0 200 116" aria-hidden="true">
    <circle class="m-pista" cx="100" cy="60" r="${ANILLO.r}"/>
    <circle class="m-progreso" cx="100" cy="60" r="${ANILLO.r}" style="stroke-dasharray: 0 ${ANILLO.largo.toFixed(1)}"/>
    <text class="m-centro num" x="100" y="68" text-anchor="middle">—</text>
  </svg>`;
}

function construirMedidores() {
  document.getElementById("medidores").innerHTML = MEDIDORES.map(m => `
    <button type="button" class="medidor sin-dato" id="med-${m.id}" data-clave="${m.clave}" data-variable="${m.variable}" aria-pressed="false">
      <span class="med-cabeza"><b>${m.nodo}</b><span class="med-nombre">${m.nombre}</span><span class="med-estado"></span></span>
      ${m.id === "tapa" ? svgAnillo() : svgArco()}
      <span class="med-valor num">—</span>
      <span class="med-pie"></span>
      <span class="med-traza"></span>
    </button>`).join("");
}

// Escala, valor y alerta de cada medidor de aguja.
function datosMedidor(m, nodo, l) {
  const v = l ? l.valor : null;
  if (m.id === "temperatura") {
    const lim = LIMITES_TEMPERATURA, h = lecturaReciente(nodo, "humedad");
    return { min: 0, max: 40, zonas: [[0, lim.min], [lim.max, 40]], valor: l ? `${v.toFixed(1)}<small>°C</small>` : "—",
      alerta: !!l && (v > lim.max || v < lim.min), pie: `${h ? `humedad ${Math.round(h.valor)} % · ` : ""}límites ${lim.min}–${lim.max} °C` };
  }
  if (m.id === "inclinacion") {
    const lim = limiteActual("N3");
    return { min: 0, max: 90, zonas: [[lim, 90]], valor: l ? `${Math.round(v)}<small>°</small>` : "—", alerta: !!l && v > lim, pie: `alerta arriba de ${lim}°` };
  }
  if (m.id === "golpes") {
    const fila = tablero.resumen_alertas.find(r => r.tipo === "golpe");
    const mayor = fila && fila.valor_max !== null ? ` · mayor ${Number(fila.valor_max).toFixed(2)} g` : "";
    const golpe = nodo && String(nodo.estado || "") === "alerta:golpe";
    return { min: 0, max: 4, zonas: [[LIMITE_GOLPE_G, 4]], valor: l ? `${v.toFixed(2)}<small>g</small>` : "—",
      alerta: !!l && (v > LIMITE_GOLPE_G || golpe), pie: `alerta arriba de ${LIMITE_GOLPE_G} g${mayor}` };
  }
  if (m.id === "luz") {
    const lim = limiteActual("N4"), max = Math.max(120, lim * 2);
    return { min: 0, max, zonas: [[lim, max]], valor: l ? `${Math.round(v)}<small>ADC</small>` : "—", alerta: !!l && v > lim, pie: `alerta arriba de ${lim} ADC` };
  }
  const tol = limiteActual("N5"), a = Math.max(60, tol * 2.5), e = PESO_ESPERADO_G;
  return { min: e - a, max: e + a, zonas: [[e - a, e - tol], [e + tol, e + a]], valor: l ? `${Math.round(v)}<small>g</small>` : "—",
    alerta: !!l && Math.abs(v - e) > tol, pie: `correcto de ${e - tol} a ${e + tol} g` };
}

function trazaChica(nodo, variable) {
  const puntos = historias[`${nodo}|${variable}`] || [];
  const W = 180, H = 24;
  if (puntos.length < 2) return `<svg viewBox="0 0 ${W} ${H}" preserveAspectRatio="none" aria-hidden="true"><line class="t-vacia" x1="0" y1="${H / 2}" x2="${W}" y2="${H / 2}"/></svg>`;
  const valores = puntos.map(p => p.valor);
  let min = Math.min(...valores), max = Math.max(...valores);
  const siNo = VARIABLES_SI_NO.includes(variable);
  if (siNo) { min = 0; max = 1; }
  const falta = (RANGO_MINIMO[variable] || 0) - (max - min);
  if (!siNo && falta > 0) { min -= falta / 2; max += falta / 2; }
  if (min === max) { min -= 1; max += 1; }
  const x = i => i * W / (puntos.length - 1);
  const y = v => 3 + (1 - (v - min) / (max - min)) * (H - 6);
  const trazo = siNo
    ? puntos.map((p, i) => (i === 0 ? `0,${y(p.valor)}` : `${x(i).toFixed(1)},${y(puntos[i - 1].valor)} ${x(i).toFixed(1)},${y(p.valor)}`)).join(" ")
    : puntos.map((p, i) => `${x(i).toFixed(1)},${y(p.valor).toFixed(1)}`).join(" ");
  return `<svg viewBox="0 0 ${W} ${H}" preserveAspectRatio="none" aria-hidden="true"><polyline class="t-linea" points="${trazo}"/></svg>`;
}

// Desde cuándo está abierta la tapa: la primera de las últimas lecturas guardadas seguidas con valor 1.
function tapaAbiertaDesde() {
  const h = historias["N2|tapa_abierta"] || [];
  let desde = null;
  for (let i = h.length - 1; i >= 0 && h[i].valor >= 1; i--) desde = fecha(h[i].recibido_at);
  return desde;
}

function actualizarMedidores(ahora) {
  for (const m of MEDIDORES) {
    const caja = document.getElementById(`med-${m.id}`);
    if (!caja) continue;
    const nodo = nodoDe(m.nodo);
    const estado = estadoNodo(nodo, ahora);
    const callado = nodoCallado(estado);
    const l = lecturaReciente(nodo, m.variable);

    caja.setAttribute("aria-pressed", elegido.clave === m.clave && (m.clave !== "impactos" || variableElegida === m.variable));
    caja.querySelector(".med-estado").innerHTML = figura(estado.clase, estado.texto);
    caja.querySelector(".med-traza").innerHTML = trazaChica(m.nodo, m.variable);
    caja.classList.toggle("viejo", callado && !!l);
    caja.classList.toggle("sin-dato", !l);

    if (m.id === "tapa") {
      const mov = lecturaReciente(nodo, "movimiento");
      const abierta = !!l && l.valor >= 1;
      if (abierta && !tapaVistaAbierta) tapaVistaAbierta = l.hora;
      if (!abierta) tapaVistaAbierta = null;
      tapa = {
        estado: !l ? "sin" : callado ? (abierta ? "vieja-abierta" : "vieja-cerrada") : abierta ? "abierta" : "cerrada",
        desde: abierta ? (tapaAbiertaDesde() || tapaVistaAbierta) : null,
        limite: limiteActual("N2")
      };
      caja.querySelector(".med-pie").textContent = `${mov ? (mov.valor >= 1 ? "con movimiento · " : "sin movimiento · ") : ""}alerta a los ${tapa.limite} s`;
      ticTapa();
      continue;
    }

    const d = datosMedidor(m, nodo, l);
    const f = v => Math.min(1, Math.max(0, (v - d.min) / (d.max - d.min)));
    const zonas = d.zonas.map(([a, b]) => `<path class="m-zona" d="${trazoArco(f(a), f(b))}"/>`).join("");
    const grupo = caja.querySelector(".m-zonas");
    if (grupo.dataset.firma !== zonas) { grupo.innerHTML = zonas; grupo.dataset.firma = zonas; }
    caja.querySelector(".m-min").textContent = d.min;
    caja.querySelector(".m-max").textContent = d.max;
    caja.querySelector(".m-aguja").style.transform = `rotate(${((l ? f(l.valor) : 0) - 0.5) * 180}deg)`;
    caja.querySelector(".med-valor").innerHTML = d.valor;
    caja.querySelector(".med-pie").textContent = d.pie;
    caja.classList.toggle("alerta", d.alerta && !callado);
  }
}

// El cronómetro de la tapa avanza cada segundo, entre una consulta y otra a la API.
function ticTapa() {
  const caja = document.getElementById("med-tapa");
  if (!caja || !tablero) return;
  const progreso = caja.querySelector(".m-progreso"), centro = caja.querySelector(".m-centro"), valor = caja.querySelector(".med-valor");
  const arco = f => { progreso.style.strokeDasharray = `${(f * ANILLO.largo).toFixed(1)} ${ANILLO.largo.toFixed(1)}`; };

  if (tapa.estado !== "abierta") {
    arco(0);
    centro.textContent = tapa.estado === "sin" ? "—" : "0:00";
    valor.textContent = tapa.estado === "sin" ? "—" : tapa.estado.endsWith("abierta") ? "Abierta" : "Cerrada";
    caja.classList.remove("alerta");
    return;
  }
  const desde = tapa.desde ? tapa.desde.getTime() : Date.now() - desfaseReloj;
  const segundos = Math.max(0, Math.round((Date.now() - desfaseReloj - desde) / 1000));
  arco(Math.min(1, segundos / tapa.limite));
  centro.textContent = duracion(segundos);
  valor.textContent = "Abierta";
  caja.classList.toggle("alerta", segundos >= tapa.limite);
}

// dibujo de la caja

function construirCaja() {
  const marca = (r, x, y) => `<g class="c-nodo gris" id="c-${r.nodo}" data-clave="${r.clave}" tabindex="0" role="button" aria-label="${r.nodo}, ${r.nombre}">
      <circle class="c-onda" cx="${x}" cy="${y}" r="11"/><circle class="c-punto" cx="${x}" cy="${y}" r="11"/><text x="${x}" y="${y + 3.5}" text-anchor="middle">${r.nodo}</text></g>`;
  const [n1, n2, n3, n4, n5] = RIESGOS;
  const viales = [0, 1, 2, 3, 4].map(i => {
    const x = 158 + i * 22;
    return `<rect class="c-vial" x="${x + 2}" y="206" width="10" height="7" rx="1.5"/><rect class="c-vial" x="${x}" y="212" width="14" height="36" rx="3"/>`;
  }).join("");
  document.getElementById("caja").innerHTML = `<svg viewBox="0 0 420 330" role="img" aria-label="Esquema de la caja con sus cinco nodos">
    <line class="c-ref" x1="26" y1="186" x2="394" y2="186"/>
    <g class="c-rayos" id="c-rayos"><circle cx="392" cy="24" r="9"/><path d="M374 40 336 84M356 22 322 66M394 54 352 96"/></g>
    <g class="c-giro" id="c-giro"><g id="c-sacude">
      <rect class="c-pared" x="92" y="134" width="236" height="136" rx="12"/>
      <rect class="c-interior" id="c-interior" x="106" y="146" width="208" height="112" rx="6"/>
      <rect class="c-brillo" id="c-brillo" x="106" y="146" width="208" height="46" rx="6"/>
      <text class="c-temp num" id="c-temp" x="118" y="170"></text>
      <rect class="c-base" x="150" y="248" width="120" height="5" rx="2"/>
      ${viales}
      <g class="c-tapa" id="c-tapa">
        <rect class="c-pared" x="188" y="102" width="44" height="12" rx="5"/>
        <rect class="c-pared" x="86" y="110" width="248" height="26" rx="9"/>
        ${marca(n2, 300, 123)}
      </g>
      ${marca(n1, 210, 190)}${marca(n4, 296, 164)}${marca(n3, 124, 240)}${marca(n5, 292, 240)}
    </g></g>
    <g class="c-golpe" id="c-golpe"><path d="M70 286 52 300M62 268 40 272M86 296 78 318"/></g>
    <text class="c-angulo num" id="c-angulo" x="394" y="322" text-anchor="end"></text>
  </svg>`;
}

const ondasVistas = {};
let golpeAntes = false;
const animados = {};
const sinMovimiento = () => matchMedia("(prefers-reduced-motion: reduce)").matches;

// Lleva un número a su valor nuevo cuadro por cuadro y lo aplica (giro de la caja, tapa).
function animar(clave, destino, ms, aplicar) {
  const a = animados[clave] || (animados[clave] = { valor: null, cuadro: 0 });
  cancelAnimationFrame(a.cuadro);
  if (a.valor === null || sinMovimiento() || Math.abs(destino - a.valor) < 0.05) { a.valor = destino; aplicar(destino); return; }
  const desde = a.valor, inicio = performance.now();
  const paso = t => {
    const f = Math.min(1, Math.max(0, (t - inicio) / ms));
    a.valor = desde + (destino - desde) * (1 - Math.pow(1 - f, 3));
    aplicar(a.valor);
    if (f < 1) a.cuadro = requestAnimationFrame(paso);
  };
  a.cuadro = requestAnimationFrame(paso);
}

function sacudir() {
  if (sinMovimiento()) return;
  const s = document.getElementById("c-sacude"), inicio = performance.now();
  const paso = t => {
    const f = (t - inicio) / 550;
    if (f >= 1) { s.removeAttribute("transform"); return; }
    const fuerza = (1 - f) * 6;
    s.setAttribute("transform", `translate(${(Math.sin(f * 40) * fuerza).toFixed(1)} ${(Math.cos(f * 33) * fuerza / 3).toFixed(1)})`);
    requestAnimationFrame(paso);
  };
  requestAnimationFrame(paso);
}

function actualizarCaja(ahora) {
  if (!document.getElementById("c-giro")) return;
  const de = {};
  for (const r of RIESGOS) {
    const nodo = nodoDe(r.nodo), estado = estadoNodo(nodo, ahora);
    de[r.nodo] = { nodo, estado, callado: nodoCallado(estado) };
    const g = document.getElementById(`c-${r.nodo}`);
    const marca = nodo ? nodo.ultimo_vivo_at : null;
    const nuevo = marca && ondasVistas[r.nodo] && ondasVistas[r.nodo] !== marca;
    if (marca) ondasVistas[r.nodo] = marca;
    g.setAttribute("class", `c-nodo ${estado.clase}`);
    g.setAttribute("aria-pressed", r.clave === elegido.clave);
    if (nuevo) { void g.getBoundingClientRect(); g.classList.add("pulso"); }
  }
  const item = (clase, texto) => `<li>${figura(clase, texto)}</li>`;
  const sinContacto = n => de[n].estado.texto === "Sin datos" ? item("gris", `${n} sin datos`) : item("aviso", `${n} sin contacto`);
  const estados = [];

  // N1: temperatura
  const t = lecturaReciente(de.N1.nodo, "temperatura");
  const lim = LIMITES_TEMPERATURA;
  const fuera = !!t && (t.valor > lim.max || t.valor < lim.min);
  document.getElementById("c-interior").setAttribute("class", `c-interior${!t || de.N1.callado ? "" : fuera ? " caliente" : " frio"}`);
  document.getElementById("c-temp").textContent = t && !de.N1.callado ? `${t.valor.toFixed(1)} °C` : "";
  estados.push(!t || de.N1.callado ? sinContacto("N1") : item(fuera ? "critico" : "bien", `${t.valor.toFixed(1)} °C ${fuera ? "fuera de rango" : "en rango"}`));

  // N2: tapa
  const tp = lecturaReciente(de.N2.nodo, "tapa_abierta");
  const abierta = !!tp && tp.valor >= 1 && !de.N2.callado;
  const tapaSvg = document.getElementById("c-tapa");
  animar("tapa", abierta ? -22 : 0, 700, v => tapaSvg.setAttribute("transform", `rotate(${v.toFixed(2)} 92 134)`));
  estados.push(!tp || de.N2.callado ? sinContacto("N2")
    : abierta ? item(de.N2.estado.clase === "critico" ? "critico" : "aviso", "Tapa abierta") : item("bien", "Tapa cerrada"));

  // N3: inclinación y golpes
  const inc = lecturaReciente(de.N3.nodo, "inclinacion");
  const hayN3 = !!inc && !de.N3.callado;
  const angulo = hayN3 ? Math.min(90, Math.max(0, inc.valor)) : 0;
  const golpe = hayN3 && String(de.N3.nodo.estado || "") === "alerta:golpe";
  const giro = document.getElementById("c-giro");
  animar("giro", angulo, 900, v => giro.setAttribute("transform", `rotate(${v.toFixed(2)} 210 186)`));
  document.getElementById("c-angulo").textContent = hayN3 ? `inclinación ${Math.round(inc.valor)}°` : "";
  document.getElementById("c-golpe").classList.toggle("activo", golpe);
  if (golpe && !golpeAntes) sacudir();
  golpeAntes = golpe;
  estados.push(!hayN3 ? sinContacto("N3") : golpe ? item("critico", "Golpe")
    : inc.valor > limiteActual("N3") ? item("critico", `Inclinada ${Math.round(inc.valor)}°`) : item("bien", `Derecha (${Math.round(inc.valor)}°)`));

  // N4: luz
  const luz = lecturaReciente(de.N4.nodo, "luz_adc");
  const hayLuz = !!luz && !de.N4.callado && luz.valor > limiteActual("N4");
  document.getElementById("c-rayos").classList.toggle("activo", hayLuz);
  document.getElementById("c-brillo").classList.toggle("activo", hayLuz);
  estados.push(!luz || de.N4.callado ? sinContacto("N4") : item(hayLuz ? "critico" : "bien", hayLuz ? "Luz adentro" : "Sin luz"));

  // N5: peso
  const peso = lecturaReciente(de.N5.nodo, "peso");
  const pesoMal = !!peso && Math.abs(peso.valor - PESO_ESPERADO_G) > limiteActual("N5");
  estados.push(!peso || de.N5.callado ? sinContacto("N5") : item(pesoMal ? "critico" : "bien", `Peso ${Math.round(peso.valor)} g`));

  document.getElementById("caja-estado").innerHTML = estados.join("");
}

// línea de tiempo de alertas

function pintarLineaTiempo(ahora) {
  const caja = document.getElementById("linea-tiempo");
  const ancho = caja.clientWidth;
  if (ancho < 160) return;
  const eventos = eventosTodos.length ? eventosTodos : tablero.eventos;
  const t1 = ahora.getTime(), t0 = t1 - rangoLinea;
  const izq = 112, der = 10, fila = 24, arriba = 2;
  const x = t => izq + (Math.min(t1, Math.max(t0, t)) - t0) / (t1 - t0) * (ancho - izq - der);
  const alto = arriba + RIESGOS.length * fila + 20;

  let s = "";
  for (let k = 0; k <= 5; k++) {
    const t = t0 + (t1 - t0) * k / 5;
    s += `<line class="lt-eje" x1="${x(t)}" x2="${x(t)}" y1="${arriba}" y2="${alto - 16}"/>`;
    s += `<text class="lt-hora" x="${x(t)}" y="${alto - 3}" text-anchor="${k === 0 ? "start" : k === 5 ? "end" : "middle"}">${k === 5 ? "ahora" : horaCorta(new Date(t))}</text>`;
  }
  RIESGOS.forEach((r, i) => {
    const y = arriba + i * fila;
    s += `<rect class="lt-carril" x="${izq}" y="${y + 4}" width="${ancho - izq - der}" height="${fila - 8}" rx="3"/>`;
    s += `<text class="lt-nodo" x="0" y="${y + 16}"><tspan class="lt-id">${r.nodo}</tspan> ${r.nombre}</text>`;
  });
  let visibles = 0;
  for (const e of eventos) {
    const i = RIESGOS.findIndex(r => r.nodo === e.nodo);
    const a = fecha(e.inicio_at).getTime(), b = e.fin_at ? fecha(e.fin_at).getTime() : t1;
    if (i < 0 || b < t0 || a > t1) continue;
    visibles++;
    const x0 = x(a), w = Math.max(4, x(b) - x0);
    s += `<rect class="lt-barra${e.fin_at ? "" : " abierta"}" data-id="${e.id}" x="${Math.min(x0, ancho - der - w).toFixed(1)}" y="${arriba + i * fila + 4}" width="${w.toFixed(1)}" height="${fila - 8}" rx="3"/>`;
  }
  if (!visibles) s += `<text class="lt-vacio" x="${(izq + ancho - der) / 2}" y="${arriba + RIESGOS.length * fila / 2 + 4}" text-anchor="middle">Sin alertas en este periodo</text>`;
  caja.innerHTML = `<svg width="${ancho}" height="${alto}" viewBox="0 0 ${ancho} ${alto}" role="img" aria-label="Alertas por nodo en el periodo elegido: ${visibles}">${s}</svg>`;
}

function iniciarLineaTiempo() {
  const caja = document.getElementById("linea-tiempo"), tip = document.getElementById("lt-tip"), panel = document.getElementById("panel-linea");
  const eventoDe = objetivo => {
    const barra = objetivo.closest ? objetivo.closest(".lt-barra") : null;
    return barra ? (eventosTodos.length ? eventosTodos : tablero.eventos).find(e => String(e.id) === barra.dataset.id) : null;
  };
  caja.addEventListener("mousemove", evento => {
    const e = eventoDe(evento.target);
    if (!e) { tip.style.display = "none"; return; }
    const marco = panel.getBoundingClientRect();
    tip.innerHTML = `<b>${esc(e.nodo)} · ${esc(nombre(e.tipo))}</b><br>${hora(e.inicio_at)} → ${e.fin_at ? hora(e.fin_at) : "sigue abierta"} · ${duracion(e.duracion_s)}` +
      `${e.detalle ? `<br>${esc(e.detalle)}` : ""}`;
    tip.style.display = "block";
    tip.style.left = Math.min(marco.width - 150, Math.max(150, evento.clientX - marco.left)) + "px";
    tip.style.top = (evento.clientY - marco.top) + "px";
  });
  caja.addEventListener("mouseleave", () => { tip.style.display = "none"; });
  caja.addEventListener("click", evento => {
    const e = eventoDe(evento.target);
    const r = e && RIESGOS.find(r => r.nodo === e.nodo);
    if (r) { elegir(r.clave); document.getElementById("panel-grafica").scrollIntoView({ behavior: "smooth", block: "center" }); }
  });
  document.getElementById("rango-linea").addEventListener("click", evento => {
    const b = evento.target.closest("button[data-min]");
    if (!b) return;
    rangoLinea = Number(b.dataset.min) * 60000;
    document.querySelectorAll("#rango-linea button").forEach(x => x.setAttribute("aria-pressed", x === b));
    if (tablero) pintarLineaTiempo(fecha(tablero.hora));
  });
}

// avisos emergentes

const eventosVistos = new Map();
const comandosVistos = new Map();
let novedadesListas = false;

function avisar(clase, titulo, texto, clave) {
  const caja = document.getElementById("avisos");
  const el = document.createElement("button");
  el.type = "button";
  el.className = `aviso-flotante ${clase}`;
  el.innerHTML = `<span class="figura"></span><span><b>${esc(titulo)}</b>${texto ? `<small>${esc(texto)}</small>` : ""}</span>`;
  const cerrar = () => { el.classList.add("sale"); setTimeout(() => el.remove(), 260); };
  el.addEventListener("click", () => {
    if (clave) { elegir(clave); location.hash = "#/resumen"; }
    cerrar();
  });
  caja.appendChild(el);
  while (caja.children.length > 4) caja.firstChild.remove();
  setTimeout(cerrar, 8000);
}

// Compara contra la consulta anterior: alertas que empezaron o terminaron y comandos que el nodo contestó.
function revisarNovedades() {
  for (const e of tablero.eventos) {
    const antes = eventosVistos.get(e.id);
    const abierta = !e.fin_at;
    if (novedadesListas) {
      const r = RIESGOS.find(r => r.nodo === e.nodo);
      const quien = `${e.nodo} · ${nombre(e.tipo)}`;
      if (antes === undefined && abierta) avisar("critico", `Alerta · ${quien}`, e.detalle || "", r && r.clave);
      else if (antes === undefined) avisar("aviso", `Ocurrió · ${quien}`, `duró ${duracion(e.duracion_s)}`, r && r.clave);
      else if (antes && !abierta) avisar("bien", `Terminó · ${quien}`, `duró ${duracion(e.duracion_s)}`, r && r.clave);
    }
    eventosVistos.set(e.id, abierta);
  }
  for (const c of tablero.comandos) {
    const antes = comandosVistos.get(c.cmd_id);
    if (novedadesListas && antes && antes !== c.estado && c.accion !== "leer_ahora" && (c.estado === "ok" || c.estado === "rechazado")) {
      const r = RIESGOS.find(r => r.nodo === c.nodo);
      avisar(c.estado === "ok" ? "bien" : "critico", `${c.nodo} ${c.estado === "ok" ? "confirmó" : "rechazó"} ${nombre(c.accion)}`, c.respuesta || "", r && r.clave);
    }
    comandosVistos.set(c.cmd_id, c.estado);
  }
  novedadesListas = true;
}
