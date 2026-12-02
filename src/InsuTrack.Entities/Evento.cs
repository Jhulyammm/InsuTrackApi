using System.Text.Json.Serialization;

namespace InsuTrack.Entities;

/// <summary>
/// Una alerta con inicio y fin (temperatura fuera de rango, tapa abierta, golpe, luz, peso).
/// El nodo avisa por HTTP (POST /api/eventos) cuando empieza y cuando termina.
/// </summary>
public class Evento
{
    [JsonPropertyName("id")]
    public int Id { get; set; }

    [JsonPropertyName("nodo")]
    public string Nodo { get; set; } = string.Empty;

    [JsonPropertyName("tipo")]
    public string Tipo { get; set; } = string.Empty;

    // Solo cuando llega del nodo: "inicio" o "fin".
    [JsonPropertyName("estado")]
    public string? Estado { get; set; }

    [JsonPropertyName("valor")]
    public double? Valor { get; set; }

    [JsonPropertyName("detalle")]
    public string? Detalle { get; set; }

    [JsonPropertyName("inicio_at")]
    public DateTime? InicioAt { get; set; }

    [JsonPropertyName("fin_at")]
    public DateTime? FinAt { get; set; }

    [JsonPropertyName("duracion_s")]
    public long? DuracionS { get; set; }
}
