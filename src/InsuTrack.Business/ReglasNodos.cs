namespace InsuTrack.Business;

/// <summary>
/// Variables, alertas, motivos y comandos válidos para cada nodo.
/// </summary>
public static class ReglasNodos
{
    // Variables que mide cada nodo.
    public static readonly Dictionary<string, string[]> Variables = new()
    {
        ["N1"] = new[] { "temperatura", "humedad" },
        ["N2"] = new[] { "tapa_abierta", "movimiento" },
        ["N3"] = new[] { "aceleracion", "inclinacion" },
        ["N4"] = new[] { "luz_adc" },
        ["N5"] = new[] { "peso" }
    };

    // Tipos de alerta que puede abrir cada nodo.
    public static readonly Dictionary<string, string[]> Alertas = new()
    {
        ["N1"] = new[] { "temperatura_alta", "temperatura_baja" },
        ["N2"] = new[] { "tapa_abierta" },
        ["N3"] = new[] { "golpe", "inclinacion" },
        ["N4"] = new[] { "luz" },
        ["N5"] = new[] { "peso_incorrecto" }
    };

    // Motivos válidos para guardar una lectura.
    public static readonly string[] Motivos = { "alerta", "cambio", "latido", "comando" };

    // Comandos que la API sabe mandar.
    public static readonly string[] Acciones = { "leer_ahora", "actuador", "api_url", "identificar", "limite", "diagnostico", "alarma" };

    // Valores del comando alarma: solo lo entiende el N3, que hace sonar su buzzer con un patrón distinto
    // para "tapa" (abierta) y para "temp" (temperatura fuera de rango). "off" la apaga.
    public static readonly string[] Alarmas = { "tapa", "temp", "off" };

    public static bool VariableValida(string nodo, string variable)
    {
        return Variables.TryGetValue(nodo, out var lista) && lista.Contains(variable);
    }

    public static bool AlertaValida(string nodo, string tipo)
    {
        return Alertas.TryGetValue(nodo, out var lista) && lista.Contains(tipo);
    }
}
