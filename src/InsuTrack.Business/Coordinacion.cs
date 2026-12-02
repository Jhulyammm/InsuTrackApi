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

    // Alertas que hacen sonar el buzzer del N3, y con qué patrón: "tapa" (abierta) o "temp" (temperatura fuera de rango).
    public static readonly Dictionary<string, string> Alarmas = new()
    {
        ["tapa_abierta"] = "tapa",
        ["luz"] = "tapa",
        ["temperatura_alta"] = "temp",
        ["temperatura_baja"] = "temp"
    };

    private readonly Dictionary<string, string> _alarmasActivas = new();   // nodo que alertó -> patrón
    private string _alarmaEnviada = "off";                                 // lo último que se le mandó al N3

    /// <summary>
    /// Anota el estado nuevo de un nodo y regresa lo que hay que mandarle al N3 (tapa, temp u off),
    /// o null si el N3 ya sabe lo que tiene que hacer. Si hay temperatura y tapa a la vez, gana temperatura.
    /// </summary>
    public string? CambioDeAlarma(string nodoOrigen, string estado)
    {
        if (estado == "online")
        {
            return null;   // se acaba de conectar: el estado real llega en el mensaje siguiente
        }

        lock (_candado)
        {
            if (estado.StartsWith("alerta:") && Alarmas.TryGetValue(estado.Substring("alerta:".Length), out string? patron))
            {
                _alarmasActivas[nodoOrigen] = patron;
            }
            else
            {
                _alarmasActivas.Remove(nodoOrigen);   // normal, offline o una alerta que no suena
            }

            string deseada = _alarmasActivas.ContainsValue("temp") ? "temp"
                           : _alarmasActivas.ContainsValue("tapa") ? "tapa" : "off";
            if (deseada == _alarmaEnviada)
            {
                return null;
            }
            _alarmaEnviada = deseada;
            return deseada;
        }
    }

    /// <summary>
    /// Si el comando no salió, se olvida lo que se creía enviado para que el siguiente cambio sí se mande.
    /// </summary>
    public void AlarmaNoSalio()
    {
        lock (_candado)
        {
            _alarmaEnviada = "?";
        }
    }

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
