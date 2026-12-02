using Microsoft.Extensions.Configuration;

namespace InsuTrack.Business;

/// <summary>
/// Llaves secretas de cada nodo, leídas de la sección LlavesNodos de la configuración.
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
    /// Lista de los nodos que tienen llave.
    /// </summary>
    public List<string> Nodos()
    {
        return _llaves.Keys.OrderBy(n => n).ToList();
    }
}
