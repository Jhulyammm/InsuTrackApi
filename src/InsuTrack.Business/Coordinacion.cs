namespace InsuTrack.Business;

/// <summary>
/// Reglas de coordinación entre nodos: cuando un nodo entra en alerta, la API pide una lectura a los nodos
/// que pueden confirmar o descartar lo que pasó.
/// </summary>
public class Coordinacion
{
    public static readonly Dictionary<string, string[]> Reglas = new()
    {
        ["tapa_abierta"] = new[] { "N4", "N1" },
        ["luz"] = new[] { "N2" },
        ["golpe"] = new[] { "N5" },
        ["inclinacion"] = new[] { "N5" }
    };

    private static readonly TimeSpan Espera = TimeSpan.FromSeconds(20);
    private readonly Dictionary<string, DateTime> _ultimaVez = new();
    private readonly object _candado = new();

    /// <summary>
    /// Nodos a los que hay que pedir lectura por la alerta de un nodo; vacío si no hay regla
    /// o si la misma alerta ya se coordinó hace menos de 20 s (el nodo la vuelve a publicar al reconectarse).
    /// </summary>
    public string[] Destinos(string nodoOrigen, string tipoAlerta)
    {
        if (!Reglas.TryGetValue(tipoAlerta, out string[]? destinos))
        {
            return Array.Empty<string>();
        }

        lock (_candado)
        {
            string clave = $"{nodoOrigen}|{tipoAlerta}";
            if (_ultimaVez.TryGetValue(clave, out DateTime antes) && DateTime.Now - antes < Espera)
            {
                return Array.Empty<string>();
            }
            _ultimaVez[clave] = DateTime.Now;
        }

        return destinos.Where(d => d != nodoOrigen).ToArray();
    }
}
