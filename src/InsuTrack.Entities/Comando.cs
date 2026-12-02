using System.Text.Json.Serialization;

namespace InsuTrack.Entities;

/// <summary>
/// Una orden que la API le manda a un nodo por MQTT, firmada con la llave del nodo.
/// </summary>
public class Comando
{
    [JsonPropertyName("cmd_id")]
    public string CmdId { get; set; } = string.Empty;

    [JsonPropertyName("nodo")]
    public string Nodo { get; set; } = string.Empty;

    [JsonPropertyName("accion")]
    public string Accion { get; set; } = string.Empty;

    [JsonPropertyName("valor")]
    public string Valor { get; set; } = "-";

    [JsonPropertyName("contador")]
    public int Contador { get; set; }

    // pendiente, enviado, ok o rechazado
    [JsonPropertyName("estado")]
    public string Estado { get; set; } = "pendiente";

    [JsonPropertyName("creado_at")]
    public DateTime? CreadoAt { get; set; }

    [JsonPropertyName("respondido_at")]
    public DateTime? RespondidoAt { get; set; }

    // Se publican por MQTT; no se guardan en la base.
    [JsonPropertyName("respuesta")]
    public string? Respuesta { get; set; }

    [JsonPropertyName("topico")]
    public string? Topico { get; set; }

    [JsonPropertyName("mensaje")]
    public string? Mensaje { get; set; }

    [JsonIgnore]
    public bool Retener { get; set; }
}

/// <summary>
/// Lo que manda el tablero para pedir un comando. Nodo puede ser "todos".
/// </summary>
public class ComandoEntrada
{
    [JsonPropertyName("nodo")]
    public string Nodo { get; set; } = string.Empty;

    [JsonPropertyName("accion")]
    public string Accion { get; set; } = string.Empty;

    [JsonPropertyName("valor")]
    public string? Valor { get; set; }
}
