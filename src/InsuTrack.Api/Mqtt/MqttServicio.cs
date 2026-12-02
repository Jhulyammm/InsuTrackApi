using System.Text;
using InsuTrack.Business;
using MQTTnet;
using MQTTnet.Protocol;

namespace InsuTrack.Api.Mqtt;

/// <summary>
/// Conexión de la API con HiveMQ. Corre todo el tiempo en segundo plano:
/// - escucha lo que publican los nodos (telemetría en vivo, estado y respuestas a comandos),
/// - publica los comandos firmados que pide el tablero.
/// Si se cae la conexión, vuelve a intentar cada 5 segundos.
/// </summary>
public class MqttServicio : BackgroundService
{
    private readonly IConfiguration _configuration;
    private readonly ProcesadorMqtt _procesador;
    private readonly ILogger<MqttServicio> _logger;
    private IMqttClient? _cliente;

    public MqttServicio(IConfiguration configuration, ProcesadorMqtt procesador, ILogger<MqttServicio> logger)
    {
        _configuration = configuration;
        _procesador = procesador;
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

        // En un broker público el ClientId no se puede repetir, por eso lleva una parte al azar.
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
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "[MQTT] Error al procesar un mensaje de {Topico}", topico);
        }
    }

    /// <summary>
    /// Publica un mensaje (lo usa el controlador de comandos).
    /// </summary>
    public async Task PublicarAsync(string topico, string mensaje, bool retener)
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
    }
}
