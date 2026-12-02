using InsuTrack.Business;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// POST: el NodeMCU avisa que empezó o terminó una alerta (firmado).
/// GET:  historial de alertas.
/// </summary>
[ApiController]
[Route("api/[controller]")]
public class EventosController : ControllerBase
{
    private readonly EventoService _eventoService;
    private readonly ILogger<EventosController> _logger;

    public EventosController(EventoService eventoService, ILogger<EventosController> logger)
    {
        _eventoService = eventoService;
        _logger = logger;
    }

    /// <summary>
    /// POST: api/eventos  (mismos encabezados que mediciones)
    /// </summary>
    [HttpPost]
    public async Task<ActionResult<ApiResponse<object>>> Recibir()
    {
        using var lector = new StreamReader(Request.Body);
        string cuerpo = await lector.ReadToEndAsync();
        string? nodo = Request.Headers["X-Nodo"];
        string? firma = Request.Headers["X-Firma"];

        try
        {
            int? id = await _eventoService.GuardarDesdeNodoAsync(nodo, firma, cuerpo);
            _logger.LogInformation("[HTTP] {Nodo} evento id={Id}: {Cuerpo}", nodo, id, cuerpo);
            return StatusCode(201, ApiResponse<object>.Ok(new { id }, "Evento registrado."));
        }
        catch (UnauthorizedAccessException ex)
        {
            _logger.LogWarning("[HTTP] Evento rechazado ({Nodo}): {Motivo}", nodo, ex.Message);
            return StatusCode(401, ApiResponse<object>.Error(ex.Message));
        }
        catch (ArgumentException ex)
        {
            _logger.LogWarning("[HTTP] Evento inválido ({Nodo}): {Motivo}", nodo, ex.Message);
            return BadRequest(ApiResponse<object>.Error(ex.Message));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al guardar el evento.");
            return StatusCode(500, ApiResponse<object>.Error("Error interno al guardar el evento."));
        }
    }

    /// <summary>
    /// GET: api/eventos?limite=20
    /// </summary>
    [HttpGet]
    public async Task<ActionResult<ApiResponse<List<Evento>>>> Listar(int limite = 20)
    {
        try
        {
            var lista = await _eventoService.ListarAsync(limite);
            return Ok(ApiResponse<List<Evento>>.Ok(lista, $"{lista.Count} eventos."));
        }
        catch (ArgumentException ex)
        {
            return BadRequest(ApiResponse<List<Evento>>.Error(ex.Message));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al listar eventos.");
            return StatusCode(500, ApiResponse<List<Evento>>.Error("Error interno al consultar la base."));
        }
    }
}
