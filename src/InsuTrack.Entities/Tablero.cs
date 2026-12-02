using System.Text.Json.Serialization;

namespace InsuTrack.Entities;

/// <summary>
/// Todo lo que el tablero necesita en una sola respuesta (GET /api/tablero).
/// Lo "en vivo" viene de MQTT y vive en memoria; lo demás viene de la base.
/// </summary>
public class Tablero
{
    [JsonPropertyName("hora")]
    public DateTime Hora { get; set; }

    [JsonPropertyName("mqtt_conectado")]
    public bool MqttConectado { get; set; }

    [JsonPropertyName("mensajes_vivo")]
    public int MensajesVivo { get; set; }

    [JsonPropertyName("mensajes_rechazados")]
    public int MensajesRechazados { get; set; }

    [JsonPropertyName("indicadores")]
    public Indicadores Indicadores { get; set; } = new();

    [JsonPropertyName("nodos")]
    public List<NodoTablero> Nodos { get; set; } = new();

    [JsonPropertyName("eventos")]
    public List<Evento> Eventos { get; set; } = new();

    [JsonPropertyName("resumen_alertas")]
    public List<ResumenAlerta> ResumenAlertas { get; set; } = new();

    [JsonPropertyName("comandos")]
    public List<Comando> Comandos { get; set; } = new();
}

public class NodoTablero
{
    [JsonPropertyName("nodo")]
    public string Nodo { get; set; } = string.Empty;

    [JsonPropertyName("nombre")]
    public string Nombre { get; set; } = string.Empty;

    // online, offline, normal o alerta:tipo (llega por MQTT). "sin datos" si nunca habló.
    [JsonPropertyName("estado")]
    public string Estado { get; set; } = "sin datos";

    [JsonPropertyName("ultimo_vivo_at")]
    public DateTime? UltimoVivoAt { get; set; }

    [JsonPropertyName("lecturas_vivo")]
    public List<LecturaVivo> LecturasVivo { get; set; } = new();

    [JsonPropertyName("ultima_guardada_at")]
    public DateTime? UltimaGuardadaAt { get; set; }

    [JsonPropertyName("guardadas_24h")]
    public int Guardadas24h { get; set; }

    [JsonPropertyName("alertas_activas")]
    public int AlertasActivas { get; set; }

    [JsonPropertyName("ultimas_guardadas")]
    public List<Medicion> UltimasGuardadas { get; set; } = new();
}

public class LecturaVivo
{
    [JsonPropertyName("variable")]
    public string Variable { get; set; } = string.Empty;

    [JsonPropertyName("valor")]
    public double Valor { get; set; }

    [JsonPropertyName("unidad")]
    public string Unidad { get; set; } = string.Empty;

    [JsonPropertyName("hora")]
    public DateTime Hora { get; set; }
}

/// <summary>
/// Cuántas alertas de un tipo hubo en 24 h y cuántas siguen abiertas (sp_resumen_alertas).
/// </summary>
public class ResumenAlerta
{
    [JsonPropertyName("tipo")]
    public string Tipo { get; set; } = string.Empty;

    [JsonPropertyName("total")]
    public int Total { get; set; }

    [JsonPropertyName("abiertas")]
    public int Abiertas { get; set; }

    [JsonPropertyName("ultimo_inicio")]
    public DateTime? UltimoInicio { get; set; }

    [JsonPropertyName("minutos")]
    public double Minutos { get; set; }

    [JsonPropertyName("valor_max")]
    public double? ValorMax { get; set; }
}

/// <summary>
/// Los 5 indicadores del Discovery (últimas 24 horas).
/// </summary>
public class Indicadores
{
    [JsonPropertyName("temp_actual")]
    public double? TempActual { get; set; }

    [JsonPropertyName("temp_promedio")]
    public double? TempPromedio { get; set; }

    [JsonPropertyName("temp_minima")]
    public double? TempMinima { get; set; }

    [JsonPropertyName("temp_maxima")]
    public double? TempMaxima { get; set; }

    [JsonPropertyName("minutos_fuera_rango")]
    public double MinutosFueraRango { get; set; }

    [JsonPropertyName("aperturas")]
    public int Aperturas { get; set; }

    [JsonPropertyName("incidentes_manejo")]
    public int IncidentesManejo { get; set; }

    [JsonPropertyName("mediciones_guardadas_24h")]
    public int MedicionesGuardadas24h { get; set; }

    [JsonPropertyName("primera_medicion_24h")]
    public DateTime? PrimeraMedicion24h { get; set; }
}
