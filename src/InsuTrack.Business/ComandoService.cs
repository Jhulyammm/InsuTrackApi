using InsuTrack.Data;
using InsuTrack.Entities;
using Microsoft.Extensions.Configuration;

namespace InsuTrack.Business;

/// <summary>
/// Prepara y firma los comandos que se mandan a los nodos y registra sus respuestas.
/// </summary>
public class ComandoService
{
    private readonly ComandoRepository _repository;
    private readonly LlavesNodos _llaves;
    private readonly string _prefijo;

    public ComandoService(ComandoRepository repository, LlavesNodos llaves, IConfiguration configuration)
    {
        _repository = repository;
        _llaves = llaves;
        _prefijo = configuration["Mqtt:Prefijo"] ?? "insutrack/equipo";
    }

    /// <summary>
    /// Valida la solicitud, firma un comando por nodo y lo guarda como pendiente.
    /// </summary>
    public async Task<List<Comando>> PrepararAsync(ComandoEntrada entrada)
    {
        string accion = (entrada.Accion ?? "").Trim().ToLowerInvariant();
        if (!ReglasNodos.Acciones.Contains(accion))
        {
            throw new ArgumentException("Acción no permitida. Usa leer_ahora, actuador, identificar, limite, diagnostico, alarma o api_url.");
        }

        string valor = ValidarValor(accion, entrada.Valor);

        List<string> nodos;
        if ((entrada.Nodo ?? "").Trim().ToLowerInvariant() == "todos")
        {
            nodos = _llaves.Nodos();
        }
        else
        {
            string nodo = (entrada.Nodo ?? "").Trim().ToUpperInvariant();
            if (_llaves.Obtener(nodo) == null)
            {
                throw new ArgumentException($"No existe el nodo '{entrada.Nodo}'.");
            }
            nodos = new List<string> { nodo };
        }

        var comandos = new List<Comando>();
        foreach (string nodo in nodos)
        {
            int contador = await _repository.SiguienteContadorAsync(nodo);
            string textoFirmado = $"{nodo}|{accion}|{valor}|{contador}";
            string firma = Firma.Calcular(_llaves.Obtener(nodo)!, textoFirmado);

            var comando = new Comando
            {
                CmdId = $"{nodo}-{contador}",
                Nodo = nodo,
                Accion = accion,
                Valor = valor,
                Contador = contador,
                Estado = "pendiente",
                Topico = $"{_prefijo}/{nodo}/comando",
                Mensaje = $"{accion}|{valor}|{contador}|{firma}",
                Retener = accion == "api_url"
            };

            await _repository.RegistrarAsync(comando);
            comandos.Add(comando);
        }

        return comandos;
    }

    public async Task MarcarAsync(string cmdId, string estado)
    {
        await _repository.ActualizarEstadoAsync(cmdId, estado);
    }

    /// <summary>
    /// Registra la respuesta de un nodo a un comando.
    /// </summary>
    public async Task<string> RegistrarRespuestaAsync(string nodo, string texto)
    {
        string[] partes = texto.Split('|');
        if (partes.Length != 2 || !int.TryParse(partes[0], out int contador))
        {
            return "respuesta con formato raro: " + texto;
        }

        string resultado = partes[1];
        string cmdId = $"{nodo}-{contador}";

        if (resultado == "repetido")
        {
            return $"{cmdId} repetido (ya se había aplicado)";
        }

        string estado = resultado == "ok" || resultado.StartsWith("ok ") ? "ok" : "rechazado";
        await _repository.ActualizarEstadoAsync(cmdId, estado);
        return $"{cmdId} -> {estado} ({resultado})";
    }

    public async Task<List<Comando>> ListarAsync(int limite)
    {
        return await _repository.ListarAsync(limite);
    }

    private static string ValidarValor(string accion, string? valor)
    {
        valor = (valor ?? "").Trim();

        if (accion == "leer_ahora" || accion == "identificar" || accion == "diagnostico")
        {
            return "-";
        }
        if (accion == "limite")
        {
            if (!double.TryParse(valor, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out double numero)
                || !double.IsFinite(numero) || numero <= 0 || numero > 10000)
            {
                throw new ArgumentException("Para 'limite' el valor es un número mayor que 0 y hasta 10000 (con punto decimal).");
            }
            return numero.ToString("0.##", System.Globalization.CultureInfo.InvariantCulture);
        }
        if (accion == "actuador")
        {
            valor = valor.ToLowerInvariant();
            if (valor != "on" && valor != "off" && valor != "auto")
            {
                throw new ArgumentException("Para 'actuador' el valor es on, off o auto.");
            }
            return valor;
        }

        if (accion == "alarma")
        {
            valor = valor.ToLowerInvariant();
            if (!ReglasNodos.Alarmas.Contains(valor))
            {
                throw new ArgumentException("Para 'alarma' el valor es tapa, temp u off.");
            }
            return valor;
        }

        // api_url
        if (!(valor.StartsWith("http://") || valor.StartsWith("https://")) || valor.Contains('|') || valor.Length > 150)
        {
            throw new ArgumentException("La URL debe empezar con http:// o https://, sin '|' y de menos de 150 letras.");
        }
        return valor.TrimEnd('/');
    }
}
