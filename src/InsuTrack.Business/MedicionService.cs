using System.Text.Json;
using InsuTrack.Data;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Reglas para guardar una lectura que mandó un nodo por HTTP.
/// Orden: 1) la firma tiene que cuadrar, 2) los datos tienen que tener sentido, 3) se guarda.
/// </summary>
public class MedicionService
{
    private readonly MedicionRepository _repository;
    private readonly LlavesNodos _llaves;

    public MedicionService(MedicionRepository repository, LlavesNodos llaves)
    {
        _repository = repository;
        _llaves = llaves;
    }

    /// <summary>
    /// Recibe el cuerpo tal cual llegó (la firma se calcula sobre ese texto exacto).
    /// Lanza UnauthorizedAccessException si la firma no cuadra y ArgumentException si un dato está mal.
    /// </summary>
    public async Task<long> GuardarDesdeNodoAsync(string? nodoEncabezado, string? firma, string cuerpo)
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

        Medicion? medicion;
        try
        {
            medicion = JsonSerializer.Deserialize<Medicion>(cuerpo);
        }
        catch (JsonException)
        {
            throw new ArgumentException("El cuerpo no es un JSON válido.");
        }

        Validar(medicion, nodoEncabezado!.Trim().ToUpperInvariant());
        return await _repository.InsertarAsync(medicion!);
    }

    public async Task<List<Medicion>> ListarAsync(string? nodo, string? variable, int limite)
    {
        if (limite < 1 || limite > 500)
        {
            throw new ArgumentException("El límite debe estar entre 1 y 500.");
        }
        return await _repository.ListarAsync(nodo, variable, limite);
    }

    /// <summary>
    /// Reglas de negocio de una medición.
    /// </summary>
    private static void Validar(Medicion? medicion, string nodo)
    {
        if (medicion == null)
        {
            throw new ArgumentException("La medición viene vacía.");
        }
        if (medicion.Nodo != nodo)
        {
            throw new ArgumentException($"El nodo del mensaje ({medicion.Nodo}) no es el del encabezado ({nodo}).");
        }
        if (!ReglasNodos.VariableValida(nodo, medicion.Variable))
        {
            throw new ArgumentException($"El nodo {nodo} no mide la variable '{medicion.Variable}'.");
        }
        if (!double.IsFinite(medicion.Valor))
        {
            throw new ArgumentException("El valor tiene que ser un número.");
        }
        if (string.IsNullOrWhiteSpace(medicion.Sensor) || medicion.Sensor.Length > 30)
        {
            throw new ArgumentException("Falta el sensor (máximo 30 letras).");
        }
        if (string.IsNullOrWhiteSpace(medicion.Unidad) || medicion.Unidad.Length > 10)
        {
            throw new ArgumentException("Falta la unidad (máximo 10 letras).");
        }
        if (medicion.Motivo == null || !ReglasNodos.Motivos.Contains(medicion.Motivo))
        {
            throw new ArgumentException("El motivo debe ser alerta, cambio, latido o comando.");
        }
        if (medicion.Seq < 0 || medicion.UptimeMs < 0)
        {
            throw new ArgumentException("seq y uptime_ms no pueden ser negativos.");
        }
    }
}
