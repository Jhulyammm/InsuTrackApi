using System.Text.Json;
using InsuTrack.Data;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Reglas de negocio para las alertas que manda un nodo por HTTP.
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
    /// Abre o cierra una alerta firmada por el nodo y regresa el id del evento.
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

    /// <summary>
    /// Cierra todas las alertas abiertas de un nodo y regresa sus ids.
    /// </summary>
    public async Task<List<int>> CerrarAbiertasAsync(string nodo)
    {
        var cerradas = new List<int>();
        if (!ReglasNodos.Alertas.TryGetValue(nodo, out string[]? tipos))
        {
            return cerradas;
        }

        foreach (string tipo in tipos)
        {
            // sp_cerrar_evento cierra la más reciente de ese tipo; se repite por si quedó más de una
            for (int vuelta = 0; vuelta < 10; vuelta++)
            {
                int? id = await _repository.CerrarAsync(new Evento { Nodo = nodo, Tipo = tipo });
                if (id == null)
                {
                    break;
                }
                cerradas.Add(id.Value);
            }
        }
        return cerradas;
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
