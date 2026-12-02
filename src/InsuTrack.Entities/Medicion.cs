using System.Text.Json.Serialization;

namespace InsuTrack.Entities;

/// <summary>
/// Una lectura de un sensor. El nodo la manda por HTTP (POST /api/mediciones)
/// solo cuando es representativa; la API la guarda en la tabla mediciones.
/// </summary>
public class Medicion
{
    [JsonPropertyName("id")]
    public long Id { get; set; }

    [JsonPropertyName("nodo")]
    public string Nodo { get; set; } = string.Empty;

    [JsonPropertyName("sensor")]
    public string Sensor { get; set; } = string.Empty;

    [JsonPropertyName("variable")]
    public string Variable { get; set; } = string.Empty;

    [JsonPropertyName("valor")]
    public double Valor { get; set; }

    [JsonPropertyName("unidad")]
    public string Unidad { get; set; } = string.Empty;

    [JsonPropertyName("seq")]
    public long? Seq { get; set; }

    [JsonPropertyName("uptime_ms")]
    public long? UptimeMs { get; set; }

    // Por qué el nodo decidió mandarla: alerta, cambio, latido o comando.
    [JsonPropertyName("motivo")]
    public string? Motivo { get; set; }

    [JsonPropertyName("topico")]
    public string? Topico { get; set; }

    [JsonPropertyName("recibido_at")]
    public DateTime? RecibidoAt { get; set; }
}
