using System.Text.Json;
using InsuTrack.Data;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Reglas para las alertas que avisa un nodo por HTTP (inicio y fin).
/// </summary>
public class EventoService
{
    private readonly EventoRepository _repository;
    private readonly LlavesNodos _llaves;

    public EventoService(EventoRepository repository, LlavesNodos llaves)
    {
        _repository = repository;
        _llaves = llaves;
    }

    /// <summary>
    /// "inicio" abre la alerta y "fin" la cierra. Regresa el id del evento (null si no había nada que cerrar).
    /// </summary>
    public async Task<int?> GuardarDesdeNodoAsync(string? nodoEncabezado, string? firma, string cuerpo)
    {
        string? llave = _llaves.Obtener(nodoEncabezado);
        if (llave == null)
        {
            throw new UnauthorizedAccessException("Nodo desconocido o sin encabezado X-Nodo.");
        }
        if (!Firma.EsValida(llave, cuerpo, firma))
        {
            throw new UnauthorizedAccessException("La firma no coincide: el mensaje no viene del nodo o se modificó.");
        }

        Evento? evento;
        try
        {
            evento = JsonSerializer.Deserialize<Evento>(cuerpo);
        }
        catch (JsonException)
        {
            throw new ArgumentException("El cuerpo no es un JSON válido.");
        }

        string nodo = nodoEncabezado!.Trim().ToUpperInvariant();
        if (evento == null || evento.Nodo != nodo)
        {
            throw new ArgumentException("El nodo del mensaje no es el del encabezado.");
        }
        if (!ReglasNodos.AlertaValida(nodo, evento.Tipo))
        {
            throw new ArgumentException($"El nodo {nodo} no tiene la alerta '{evento.Tipo}'.");
        }
        if (evento.Detalle != null && evento.Detalle.Length > 200)
        {
            throw new ArgumentException("El detalle es muy largo (máximo 200 letras).");
        }

        if (evento.Estado == "inicio")
        {
            return await _repository.AbrirAsync(evento);
        }
        if (evento.Estado == "fin")
        {
            return await _repository.CerrarAsync(evento);
        }
        throw new ArgumentException("El estado debe ser 'inicio' o 'fin'.");
    }

    public async Task<List<Evento>> ListarAsync(int limite)
    {
        if (limite < 1 || limite > 200)
        {
            throw new ArgumentException("El límite debe estar entre 1 y 200.");
        }
        return await _repository.ListarAsync(limite);
    }
}
