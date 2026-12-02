namespace InsuTrack.Business;

/// <summary>
/// Qué puede mandar cada nodo (sale del CONTRATO.md). Si un mensaje trae otra cosa, se rechaza.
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

    // Por qué una lectura es representativa y se guarda.
    public static readonly string[] Motivos = { "alerta", "cambio", "latido", "comando" };

    // Comandos que la API sabe mandar.
    public static readonly string[] Acciones = { "leer_ahora", "actuador", "api_url" };

    public static bool VariableValida(string nodo, string variable)
    {
        return Variables.TryGetValue(nodo, out var lista) && lista.Contains(variable);
    }

    public static bool AlertaValida(string nodo, string tipo)
    {
        return Alertas.TryGetValue(nodo, out var lista) && lista.Contains(tipo);
    }
}
