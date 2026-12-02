using InsuTrack.Api.Mqtt;
using InsuTrack.Business;
using InsuTrack.Data;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// Controlador del tablero y del estado de la API.
/// </summary>
[ApiController]
[Route("api")]
public class TableroController : ControllerBase
{
    private readonly TableroService _tableroService;
    private readonly TableroRepository _tableroRepository;
    private readonly LlavesNodos _llaves;
    private readonly MqttServicio _mqtt;
    private readonly ILogger<TableroController> _logger;

    public TableroController(TableroService tableroService, TableroRepository tableroRepository, LlavesNodos llaves,
                             MqttServicio mqtt, ILogger<TableroController> logger)
    {
        _tableroService = tableroService;
        _tableroRepository = tableroRepository;
        _llaves = llaves;
        _mqtt = mqtt;
        _logger = logger;
    }

    /// <summary>
    /// GET: api/tablero
    /// Obtiene los datos que muestra el tablero.
    /// </summary>
    [HttpGet("tablero")]
    public async Task<ActionResult<ApiResponse<Tablero>>> Tablero()
    {
        try
        {
            Tablero tablero = await _tableroService.ArmarAsync(_mqtt.Conectado);
            return Ok(ApiResponse<Tablero>.Ok(tablero));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al armar el tablero.");
            return StatusCode(500, ApiResponse<Tablero>.Error("No pude leer la base de datos."));
        }
    }

    /// <summary>
    /// GET: api/estado
    /// Revisa la conexión con MQTT y con la base de datos.
    /// </summary>
    [HttpGet("estado")]
    public async Task<ActionResult<ApiResponse<object>>> Estado()
    {
        bool baseOk = await _tableroRepository.BaseResponde();
        var estado = new
        {
            mqtt = _mqtt.Conectado ? "conectado" : "desconectado",
            base_datos = baseOk ? "ok" : "sin conexión",
            nodos_con_llave = _llaves.Nodos(),
            hora = DateTime.Now
        };
        return Ok(ApiResponse<object>.Ok(estado));
    }
}
