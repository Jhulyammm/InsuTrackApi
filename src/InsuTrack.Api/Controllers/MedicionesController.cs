using InsuTrack.Business;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// POST: el NodeMCU manda una lectura representativa (firmada).
/// GET:  cualquiera puede consultar lo guardado (lo usan el tablero y las pruebas con Thunder Client).
/// </summary>
[ApiController]
[Route("api/[controller]")]
public class MedicionesController : ControllerBase
{
    private readonly MedicionService _medicionService;
    private readonly ILogger<MedicionesController> _logger;

    public MedicionesController(MedicionService medicionService, ILogger<MedicionesController> logger)
    {
        _medicionService = medicionService;
        _logger = logger;
    }

    /// <summary>
    /// POST: api/mediciones
    /// Encabezados: X-Nodo (N1..N5) y X-Firma (HMAC del cuerpo). Cuerpo: JSON de la medición.
    /// </summary>
    [HttpPost]
    public async Task<ActionResult<ApiResponse<object>>> Recibir()
    {
        // Se lee el cuerpo como texto porque la firma se calcula sobre el texto exacto que mandó el nodo.
        using var lector = new StreamReader(Request.Body);
        string cuerpo = await lector.ReadToEndAsync();
        string? nodo = Request.Headers["X-Nodo"];
        string? firma = Request.Headers["X-Firma"];

        try
        {
            long id = await _medicionService.GuardarDesdeNodoAsync(nodo, firma, cuerpo);
            _logger.LogInformation("[HTTP] {Nodo} guardó la medición id={Id}: {Cuerpo}", nodo, id, cuerpo);
            return StatusCode(201, ApiResponse<object>.Ok(new { id }, "Medición guardada."));
        }
        catch (UnauthorizedAccessException ex)
        {
            _logger.LogWarning("[HTTP] Rechazada ({Nodo}): {Motivo}", nodo, ex.Message);
            return StatusCode(401, ApiResponse<object>.Error(ex.Message));
        }
        catch (ArgumentException ex)
        {
            _logger.LogWarning("[HTTP] Dato inválido ({Nodo}): {Motivo}", nodo, ex.Message);
            return BadRequest(ApiResponse<object>.Error(ex.Message));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al guardar la medición.");
            return StatusCode(500, ApiResponse<object>.Error("Error interno al guardar la medición."));
        }
    }

    /// <summary>
    /// GET: api/mediciones?nodo=N1&amp;variable=temperatura&amp;limite=20
    /// </summary>
    [HttpGet]
    public async Task<ActionResult<ApiResponse<List<Medicion>>>> Listar(string? nodo, string? variable, int limite = 20)
    {
        try
        {
            var lista = await _medicionService.ListarAsync(nodo, variable, limite);
            return Ok(ApiResponse<List<Medicion>>.Ok(lista, $"{lista.Count} mediciones."));
        }
        catch (ArgumentException ex)
        {
            return BadRequest(ApiResponse<List<Medicion>>.Error(ex.Message));
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "Error al listar mediciones.");
            return StatusCode(500, ApiResponse<List<Medicion>>.Error("Error interno al consultar la base."));
        }
    }
}
