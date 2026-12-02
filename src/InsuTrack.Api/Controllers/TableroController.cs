using InsuTrack.Api.Mqtt;
using InsuTrack.Business;
using InsuTrack.Data;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// GET api/tablero: todo lo que pinta la página del tablero, en una sola llamada (la página la pide cada 3 s).
/// GET api/estado:  revisión rápida de que la API, la base y MQTT estén vivos.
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
