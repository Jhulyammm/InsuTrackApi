using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Lo último que llegó por MQTT de cada nodo. Vive en memoria (no se guarda en la base):
/// así el tablero muestra el valor en vivo aunque esa lectura no fuera representativa.
/// Usa un candado (lock) porque el servicio de MQTT escribe y el tablero lee al mismo tiempo.
/// </summary>
public class DatosEnVivo
{
    private readonly object _candado = new();
    private readonly Dictionary<string, string> _estados = new();
    private readonly Dictionary<string, DateTime> _ultimoContacto = new();
    private readonly Dictionary<string, Dictionary<string, LecturaVivo>> _lecturas = new();
    private int _mensajesVivo;
    private int _mensajesRechazados;

    public void GuardarLectura(string nodo, string variable, double valor, string unidad)
    {
        lock (_candado)
        {
            if (!_lecturas.ContainsKey(nodo))
            {
                _lecturas[nodo] = new Dictionary<string, LecturaVivo>();
            }
            _lecturas[nodo][variable] = new LecturaVivo
            {
                Variable = variable,
                Valor = valor,
                Unidad = unidad,
                Hora = DateTime.Now
            };
            _ultimoContacto[nodo] = DateTime.Now;
            _mensajesVivo++;
        }
    }

    /// <summary>
    /// contactoNuevo = false cuando el mensaje es "offline" (lo publica el broker cuando el nodo se cae)
    /// o cuando es retenido (el broker lo reenvía al reconectarse la API): eso no prueba que el nodo siga vivo.
    /// </summary>
    public void GuardarEstado(string nodo, string estado, bool contactoNuevo)
    {
        lock (_candado)
        {
            _estados[nodo] = estado;
            if (contactoNuevo)
            {
                _ultimoContacto[nodo] = DateTime.Now;
            }
        }
    }

    public void ContarRechazado()
    {
        lock (_candado)
        {
            _mensajesRechazados++;
        }
    }

    /// <summary>
    /// Copia la parte en vivo al renglón del tablero de ese nodo.
    /// </summary>
    public void LlenarNodo(NodoTablero nodo)
    {
        lock (_candado)
        {
            if (_estados.TryGetValue(nodo.Nodo, out string? estado))
            {
                nodo.Estado = estado;
            }
            if (_ultimoContacto.TryGetValue(nodo.Nodo, out DateTime hora))
            {
                nodo.UltimoVivoAt = hora;
            }
            if (_lecturas.TryGetValue(nodo.Nodo, out var lecturas))
            {
                nodo.LecturasVivo = lecturas.Values.OrderBy(l => l.Variable).ToList();
            }
        }
    }

    public int MensajesVivo()
    {
        lock (_candado) { return _mensajesVivo; }
    }

    public int MensajesRechazados()
    {
        lock (_candado) { return _mensajesRechazados; }
    }
}
