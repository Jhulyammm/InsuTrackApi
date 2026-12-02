using InsuTrack.Business;
using InsuTrack.Entities;
using Microsoft.AspNetCore.Mvc;

namespace InsuTrack.Api.Controllers;

/// <summary>
/// Controlador para recibir y consultar las mediciones de los nodos.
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
    /// Registra una medición firmada por un nodo. Encabezados: X-Nodo, X-Firma.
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
    /// Obtiene las mediciones guardadas, con filtro opcional por nodo y variable.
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
