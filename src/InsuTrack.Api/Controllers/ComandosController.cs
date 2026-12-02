using InsuTrack.Api.Mqtt;
using InsuTrack.Business;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// Controlador para mandar comandos a los nodos y consultar su estado.
/// </summary>
[ApiController]
[Route("api/[controller]")]
public class ComandosController : ControllerBase
{
    private readonly ComandoService _comandoService;
    private readonly MqttServicio _mqtt;
    private readonly IConfiguration _configuration;
    private readonly ILogger<ComandosController> _logger;

    public ComandosController(ComandoService comandoService, MqttServicio mqtt, IConfiguration configuration,
                              ILogger<ComandosController> logger)
    {
        _comandoService = comandoService;
        _mqtt = mqtt;
        _configuration = configuration;
        _logger = logger;
    }

    /// <summary>
    /// POST: api/comandos
    /// Manda un comando firmado a uno o a todos los nodos. Encabezados: X-Clave.
    /// </summary>
    [HttpPost]
    public async Task<ActionResult<ApiResponse<List<Comando>>>> Enviar([FromBody] ComandoEntrada entrada)
    {
        string? clave = _configuration["ClaveTablero"];
        if (string.IsNullOrEmpty(clave) || Request.Headers["X-Clave"] != clave)
        {
            return StatusCode(401, ApiResponse<List<Comando>>.Error("Clave del tablero incorrecta."));
        }
        if (!_mqtt.Conectado)
        {
            return StatusCode(503, ApiResponse<List<Comando>>.Error("La API no está conectada al broker MQTT; intenta en unos segundos."));
        }

        try
        {
            List<Comando> comandos = await _comandoService.PrepararAsync(entrada);
            foreach (Comando comando in comandos)
            {
                await _mqtt.PublicarAsync(comando.Topico!, comando.Mensaje!, comando.Retener);
                await _comandoService.MarcarAsync(comando.CmdId, "enviado");
                comando.Estado = "enviado";
            }
            return StatusCode(201, ApiResponse<List<Comando>>.Ok(comandos, "Comando enviado; el nodo contesta en unos segundos."));
        }
        catch (ArgumentException ex)
        {
            return BadRequest(ApiResponse<List<Comando>>.Error(ex.Message));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al mandar el comando.");
            return StatusCode(500, ApiResponse<List<Comando>>.Error("Error interno al mandar el comando."));
        }
    }

    /// <summary>
    /// GET: api/comandos?limite=10
    /// Obtiene los comandos más recientes con su estado.
    /// </summary>
    [HttpGet]
    public async Task<ActionResult<ApiResponse<List<Comando>>>> Listar(int limite = 10)
    {
        try
        {
            var lista = await _comandoService.ListarAsync(Math.Clamp(limite, 1, 100));
            return Ok(ApiResponse<List<Comando>>.Ok(lista, $"{lista.Count} comandos."));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al listar comandos.");
            return StatusCode(500, ApiResponse<List<Comando>>.Error("Error interno al consultar la base."));
        }
    }
}
