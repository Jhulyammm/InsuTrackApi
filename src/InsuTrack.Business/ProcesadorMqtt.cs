using System.Text.Json;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Procesa los mensajes que llegan por MQTT: telemetría, estado y respuestas a comandos.
/// </summary>
public class ProcesadorMqtt
{
    private readonly LlavesNodos _llaves;
    private readonly DatosEnVivo _enVivo;
    private readonly ComandoService _comandos;
    private readonly EventoService _eventos;

    public ProcesadorMqtt(LlavesNodos llaves, DatosEnVivo enVivo, ComandoService comandos, EventoService eventos)
    {
        _llaves = llaves;
        _enVivo = enVivo;
        _comandos = comandos;
        _eventos = eventos;
    }

    /// <summary>
    /// Procesa un mensaje, lo anota en la bitácora y regresa el resultado para el log.
    /// </summary>
    public async Task<string> ProcesarAsync(string topico, string payload, bool retenido = false)
    {
        string resultado = await ProcesarInternoAsync(topico, payload, retenido);

        int corte = payload.LastIndexOf('\n');
        string texto = corte < 0 ? payload : payload.Substring(0, corte).TrimEnd('\r');
        string firma = corte < 0 ? "" : payload.Substring(corte + 1).Trim();
        string[] partes = topico.Split('/');

        _enVivo.AnotarMensaje(new MensajeMqtt
        {
            Hora = DateTime.Now,
            Direccion = "entrada",
            Nodo = partes.Length >= 2 ? partes[partes.Length - 2] : "?",
            Topico = topico,
            Texto = texto.Length > 220 ? texto.Substring(0, 220) + "…" : texto,
            Firma = firma.Length > 10 ? firma.Substring(0, 10) + "…" : firma,
            Resultado = resultado.StartsWith("RECHAZADO") ? "rechazado" : "aceptado",
            Detalle = (retenido ? "(retenido) " : "") + resultado
        });

        return resultado;
    }

    private async Task<string> ProcesarInternoAsync(string topico, string payload, bool retenido)
    {
        // Tópico: prefijo/nodo/tipo
        string[] partes = topico.Split('/');
        if (partes.Length < 2)
        {
            return Rechazar("tópico raro: " + topico);
        }
        string nodo = partes[partes.Length - 2];
        string tipo = partes[partes.Length - 1];

        string? llave = _llaves.Obtener(nodo);
        if (llave == null)
        {
            return Rechazar($"nodo desconocido en {topico}");
        }

        // Mensaje LWT del broker: llega sin firma.
        if (tipo == "estado" && payload.Trim() == "offline")
        {
            _enVivo.GuardarEstado(nodo, "offline", contactoNuevo: false);
            return $"{nodo} se desconectó (offline)";
        }

        int corte = payload.LastIndexOf('\n');
        if (corte < 0)
        {
            return Rechazar($"{nodo} {tipo} sin firma");
        }
        string texto = payload.Substring(0, corte).TrimEnd('\r');
        string firma = payload.Substring(corte + 1).Trim();

        if (!Firma.EsValida(llave, texto, firma))
        {
            return Rechazar($"{nodo} {tipo} con firma inválida");
        }

        if (tipo == "telemetria")
        {
            Medicion? lectura;
            try
            {
                lectura = JsonSerializer.Deserialize<Medicion>(texto);
            }
            catch (JsonException)
            {
                return Rechazar($"{nodo} telemetria que no es JSON");
            }

            if (lectura == null || lectura.Nodo != nodo || !ReglasNodos.VariableValida(nodo, lectura.Variable) || !double.IsFinite(lectura.Valor))
            {
                return Rechazar($"{nodo} telemetria con datos que no cuadran");
            }

            _enVivo.GuardarLectura(nodo, lectura.Variable, lectura.Valor, lectura.Unidad);
            return $"{nodo} en vivo {lectura.Variable}={lectura.Valor} {lectura.Unidad}";
        }

        if (tipo == "estado")
        {
            _enVivo.GuardarEstado(nodo, texto, contactoNuevo: !retenido);

            // "online" quiere decir que la placa no ha tenido ninguna alerta desde que arrancó.
            // Si en la base sigue abierta una alerta suya, quedó de antes de un reinicio y ya no es cierta.
            if (!retenido && texto == "online")
            {
                List<int> cerradas = await _eventos.CerrarAbiertasAsync(nodo);
                if (cerradas.Count > 0)
                {
                    return $"{nodo} estado = online; se cerraron alertas que quedaron abiertas antes del reinicio (id {string.Join(", ", cerradas)})";
                }
            }
            return $"{nodo} estado = {texto}{(retenido ? " (retenido)" : "")}";
        }

        if (tipo == "respuesta")
        {
            string resultado = await _comandos.RegistrarRespuestaAsync(nodo, texto);
            int separador = texto.IndexOf('|');
            if (separador > 0)
            {
                _enVivo.GuardarRespuesta($"{nodo}-{texto.Substring(0, separador)}", texto.Substring(separador + 1));
            }
            return $"{nodo} respondió: {resultado}";
        }

        return $"{nodo} {tipo}: se ignora";
    }

    private string Rechazar(string motivo)
    {
        _enVivo.ContarRechazado();
        return "RECHAZADO: " + motivo;
    }
}
