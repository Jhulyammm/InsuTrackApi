using System.Text.Json;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Decide qué hacer con cada mensaje que llega por MQTT. No guarda lecturas en la base:
/// lo de MQTT es "en vivo" (regla del profe: a la base solo llega lo que manda el nodo por HTTP).
///
///   .../Nx/telemetria   json\nfirma          -> valor en vivo para el tablero
///   .../Nx/estado       texto\nfirma         -> online, normal, alerta:tipo  ("offline" llega sin firma: es el último deseo)
///   .../Nx/respuesta    contador|resultado\nfirma -> se anota en la tabla comandos
/// </summary>
public class ProcesadorMqtt
{
    private readonly LlavesNodos _llaves;
    private readonly DatosEnVivo _enVivo;
    private readonly ComandoService _comandos;

    public ProcesadorMqtt(LlavesNodos llaves, DatosEnVivo enVivo, ComandoService comandos)
    {
        _llaves = llaves;
        _enVivo = enVivo;
        _comandos = comandos;
    }

    /// <summary>
    /// Regresa una línea para el registro (log) que explica qué se hizo con el mensaje.
    /// </summary>
    public async Task<string> ProcesarAsync(string topico, string payload, bool retenido = false)
    {
        // insutrack/equipo/N3/telemetria -> nodo = N3, tipo = telemetria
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

        // El último deseo (LWT) lo publica el broker cuando el nodo se desconecta: no puede llevar firma.
        if (tipo == "estado" && payload.Trim() == "offline")
        {
            _enVivo.GuardarEstado(nodo, "offline", contactoNuevo: false);
            return $"{nodo} se desconectó (offline)";
        }

        // Separar el texto de la firma: lo que va después del último salto de línea es la firma.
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
            // Un estado retenido es el último que se conocía, no una señal de que el nodo siga vivo.
            _enVivo.GuardarEstado(nodo, texto, contactoNuevo: !retenido);
            return $"{nodo} estado = {texto}{(retenido ? " (retenido)" : "")}";
        }

        if (tipo == "respuesta")
        {
            string resultado = await _comandos.RegistrarRespuestaAsync(nodo, texto);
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
