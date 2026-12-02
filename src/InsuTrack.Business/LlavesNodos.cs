using Microsoft.Extensions.Configuration;

namespace InsuTrack.Business;

/// <summary>
/// Las llaves secretas de cada nodo. Se leen de la sección "LlavesNodos" de secretos.json,
/// que NO se sube al repositorio ni va en el reporte.
/// </summary>
public class LlavesNodos
{
    private readonly Dictionary<string, string> _llaves = new();

    public LlavesNodos(IConfiguration configuration)
    {
        foreach (var hijo in configuration.GetSection("LlavesNodos").GetChildren())
        {
            if (!string.IsNullOrWhiteSpace(hijo.Value))
            {
                _llaves[hijo.Key.ToUpperInvariant()] = hijo.Value;
            }
        }
    }

    /// <summary>
    /// La llave del nodo, o null si ese nodo no existe.
    /// </summary>
    public string? Obtener(string? nodo)
    {
        if (string.IsNullOrWhiteSpace(nodo))
        {
            return null;
        }
        return _llaves.TryGetValue(nodo.Trim().ToUpperInvariant(), out string? llave) ? llave : null;
    }

    /// <summary>
    /// Los nodos que tienen llave: N1, N2, ...
    /// </summary>
    public List<string> Nodos()
    {
        return _llaves.Keys.OrderBy(n => n).ToList();
    }
}
