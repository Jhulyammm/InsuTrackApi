using System.Text;
using InsuTrack.Business;
using InsuTrack.Entities;
using MQTTnet;
using MQTTnet.Protocol;

namespace InsuTrack.Api.Mqtt;

/// <summary>
/// Servicio en segundo plano que se conecta al broker MQTT, recibe los mensajes de los nodos
/// y publica los comandos.
/// </summary>
public class MqttServicio : BackgroundService
{
    private readonly IConfiguration _configuration;
    private readonly ProcesadorMqtt _procesador;
    private readonly DatosEnVivo _enVivo;
    private readonly ComandoService _comandos;
    private readonly Coordinacion _coordinacion;
    private readonly ILogger<MqttServicio> _logger;
    private IMqttClient? _cliente;

    public MqttServicio(IConfiguration configuration, ProcesadorMqtt procesador, DatosEnVivo enVivo, ComandoService comandos,
                        Coordinacion coordinacion, ILogger<MqttServicio> logger)
    {
        _configuration = configuration;
        _procesador = procesador;
        _enVivo = enVivo;
        _comandos = comandos;
        _coordinacion = coordinacion;
        _logger = logger;
    }

    public bool Conectado => _cliente != null && _cliente.IsConnected;

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (_configuration["Mqtt:Activo"] == "false")
        {
            _logger.LogWarning("[MQTT] Desactivado en appsettings.json (Mqtt:Activo = false).");
            return;
        }

        while (!stoppingToken.IsCancellationRequested)
        {
            if (!Conectado)
            {
                try
                {
                    await ConectarAsync(stoppingToken);
                }
                catch (Exception ex) when (!stoppingToken.IsCancellationRequested)
                {
                    _logger.LogWarning("[MQTT] No pude conectar: {Mensaje}. Reintento en 5 s.", ex.Message);
                }
            }

            try
            {
                await Task.Delay(5000, stoppingToken);
            }
            catch (TaskCanceledException)
            {
                break;
            }
        }
    }

    private async Task ConectarAsync(CancellationToken token)
    {
        string servidor = _configuration["Mqtt:Servidor"] ?? "broker.hivemq.com";
        int puerto = int.Parse(_configuration["Mqtt:Puerto"] ?? "1883");
        string prefijo = _configuration["Mqtt:Prefijo"] ?? "insutrack/equipo";

        _cliente?.Dispose();
        var cliente = new MqttClientFactory().CreateMqttClient();
        cliente.ApplicationMessageReceivedAsync += AlRecibirMensaje;

        var opciones = new MqttClientOptionsBuilder()
            .WithTcpServer(servidor, puerto)
            .WithClientId("insutrack-api-" + Guid.NewGuid().ToString("N").Substring(0, 6))
            .WithCleanSession(true)
            .Build();

        await cliente.ConnectAsync(opciones, token);

        var suscripcion = new MqttClientSubscribeOptionsBuilder()
            .WithTopicFilter(f => f.WithTopic($"{prefijo}/+/telemetria"))
            .WithTopicFilter(f => f.WithTopic($"{prefijo}/+/estado"))
            .WithTopicFilter(f => f.WithTopic($"{prefijo}/+/respuesta"))
            .Build();
        await cliente.SubscribeAsync(suscripcion, token);

        _cliente = cliente;
        _logger.LogInformation("[MQTT] Conectado a {Servidor}:{Puerto}, escuchando {Prefijo}/+/telemetria, estado y respuesta.",
            servidor, puerto, prefijo);
    }

    private async Task AlRecibirMensaje(MqttApplicationMessageReceivedEventArgs e)
    {
        string topico = e.ApplicationMessage.Topic;
        string payload = Encoding.UTF8.GetString(e.ApplicationMessage.Payload);

        try
        {
            string resultado = await _procesador.ProcesarAsync(topico, payload, e.ApplicationMessage.Retain);
            _logger.LogInformation("[MQTT] {Resultado}", resultado);

            string[] partes = topico.Split('/');
            string texto = payload.Split('\n')[0].Trim();
            if (!e.ApplicationMessage.Retain && partes.Length >= 2 && partes[^1] == "estado"
                && texto.StartsWith("alerta:") && !resultado.StartsWith("RECHAZADO"))
            {
                // Fuera del manejador: publicar con QoS 1 aquí adentro puede trabar la recepción.
                _ = Task.Run(() => CoordinarAsync(partes[^2], texto.Substring("alerta:".Length)));
            }

            // Alarma en el buzzer del N3: solo con estados firmados y en vivo (no retenidos ni rechazados).
            if (!e.ApplicationMessage.Retain && partes.Length >= 2 && partes[^1] == "estado" && !resultado.StartsWith("RECHAZADO"))
            {
                _ = Task.Run(() => AvisarAlarmaAsync(partes[^2], texto));
            }
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "[MQTT] Error al procesar un mensaje de {Topico}", topico);
        }
    }

    /// <summary>
    /// Publica un mensaje en el broker y lo anota en la bitácora.
    /// </summary>
    /// <summary>
    /// Pide una lectura a los nodos que pueden confirmar la alerta de otro nodo.
    /// </summary>
    private async Task CoordinarAsync(string nodoOrigen, string tipoAlerta)
    {
        foreach (string destino in _coordinacion.Destinos(nodoOrigen, tipoAlerta))
        {
            try
            {
                var comandos = await _comandos.PrepararAsync(new ComandoEntrada { Nodo = destino, Accion = "leer_ahora" });
                foreach (var comando in comandos)
                {
                    await PublicarAsync(comando.Topico!, comando.Mensaje!, comando.Retener, $"por {nodoOrigen} {tipoAlerta}");
                    await _comandos.MarcarAsync(comando.CmdId, "enviado");
                }
                _logger.LogInformation("[COORDINACION] {Origen} {Tipo} -> leer_ahora a {Destino}", nodoOrigen, tipoAlerta, destino);
            }
            catch (Exception ex)
            {
                _logger.LogWarning("[COORDINACION] No pude pedir lectura al {Destino}: {Mensaje}", destino, ex.Message);
            }
        }
    }

    /// <summary>
    /// Le manda al N3 la alarma que le toca (tapa, temp u off) cuando cambia el estado de otro nodo.
    /// </summary>
    private async Task AvisarAlarmaAsync(string nodoOrigen, string estado)
    {
        string? valor = _coordinacion.CambioDeAlarma(nodoOrigen, estado);
        if (valor == null)
        {
            return;
        }

        try
        {
            var comandos = await _comandos.PrepararAsync(new ComandoEntrada { Nodo = "N3", Accion = "alarma", Valor = valor });
            foreach (var comando in comandos)
            {
                await PublicarAsync(comando.Topico!, comando.Mensaje!, comando.Retener, $"por {nodoOrigen} {estado}");
                await _comandos.MarcarAsync(comando.CmdId, "enviado");
            }
            _logger.LogInformation("[ALARMA] {Origen} {Estado} -> alarma {Valor} al N3", nodoOrigen, estado, valor);
        }
        catch (Exception ex)
        {
            _coordinacion.AlarmaNoSalio();
            _logger.LogWarning("[ALARMA] No pude avisarle al N3: {Mensaje}", ex.Message);
        }
    }

    public async Task PublicarAsync(string topico, string mensaje, bool retener, string? motivo = null)
    {
        if (_cliente == null || !_cliente.IsConnected)
        {
            throw new InvalidOperationException("La API no está conectada al broker MQTT.");
        }

        var aplicacion = new MqttApplicationMessageBuilder()
            .WithTopic(topico)
            .WithPayload(mensaje)
            .WithRetainFlag(retener)
            .WithQualityOfServiceLevel(MqttQualityOfServiceLevel.AtLeastOnce)
            .Build();

        await _cliente.PublishAsync(aplicacion);
        _logger.LogInformation("[MQTT] Comando publicado en {Topico}: {Mensaje}", topico, mensaje);

        int corte = mensaje.LastIndexOf('|');
        string[] partes = topico.Split('/');
        _enVivo.AnotarMensaje(new InsuTrack.Entities.MensajeMqtt
        {
            Hora = DateTime.Now,
            Direccion = "salida",
            Nodo = partes.Length >= 2 ? partes[partes.Length - 2] : "?",
            Topico = topico,
            Texto = corte < 0 ? mensaje : mensaje.Substring(0, corte),
            Firma = corte < 0 ? "" : mensaje.Substring(corte + 1, Math.Min(10, mensaje.Length - corte - 1)) + "…",
            Resultado = "enviado",
            Detalle = motivo ?? (retener ? "retenido en el broker" : "")
        });
    }
}
