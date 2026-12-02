using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Guarda en memoria lo último que llegó por MQTT de cada nodo y la bitácora de mensajes.
/// </summary>
public class DatosEnVivo
{
    private readonly object _candado = new();
    private readonly Dictionary<string, string> _estados = new();
    private readonly Dictionary<string, DateTime> _ultimoContacto = new();
    private readonly Dictionary<string, Dictionary<string, LecturaVivo>> _lecturas = new();
    private int _mensajesVivo;
    private int _mensajesRechazados;

    private readonly Dictionary<string, string> _respuestas = new();

    private const int MaximoBitacora = 60;
    private readonly List<MensajeMqtt> _bitacora = new();

    /// <summary>
    /// Guarda lo que contestó un nodo a un comando (por ejemplo, su diagnóstico).
    /// </summary>
    public void GuardarRespuesta(string cmdId, string respuesta)
    {
        lock (_candado)
        {
            _respuestas[cmdId] = respuesta;
        }
    }

    public string? RespuestaDe(string cmdId)
    {
        lock (_candado)
        {
            return _respuestas.TryGetValue(cmdId, out string? r) ? r : null;
        }
    }

    /// <summary>
    /// Anota un mensaje MQTT en la bitácora.
    /// </summary>
    public void AnotarMensaje(MensajeMqtt mensaje)
    {
        lock (_candado)
        {
            _bitacora.Add(mensaje);
            if (_bitacora.Count > MaximoBitacora)
            {
                _bitacora.RemoveAt(0);
            }
        }
    }

    /// <summary>
    /// Copia de la bitácora, del más nuevo al más viejo.
    /// </summary>
    public List<MensajeMqtt> MensajesRecientes()
    {
        lock (_candado)
        {
            var copia = new List<MensajeMqtt>(_bitacora);
            copia.Reverse();
            return copia;
        }
    }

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

            // Si el broker avisó "offline" pero la placa sigue mandando lecturas firmadas, el aviso llegó tarde.
            if (_estados.TryGetValue(nodo, out string? estado) && estado == "offline")
            {
                _estados[nodo] = "online";
            }
            _ultimoContacto[nodo] = DateTime.Now;
            _mensajesVivo++;
        }
    }

    /// <summary>
    /// Guarda el estado de un nodo y, si contactoNuevo es true, la hora de su último contacto.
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
