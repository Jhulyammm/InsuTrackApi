using System.Data;
using InsuTrack.Entities;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Consultas que solo usa el tablero: estado de cada nodo e indicadores.
/// </summary>
public class TableroRepository
{
    private readonly DbConnectionFactory _connectionFactory;

    public TableroRepository(DbConnectionFactory connectionFactory)
    {
        _connectionFactory = connectionFactory;
    }

    /// <summary>
    /// Un renglón por nodo (sp_estado_nodos). La parte "en vivo" la llena después el servicio.
    /// </summary>
    public async Task<List<NodoTablero>> EstadoNodosAsync()
    {
        var lista = new List<NodoTablero>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_estado_nodos", connection)
        {
            CommandType = CommandType.StoredProcedure
        };

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            lista.Add(new NodoTablero
            {
                Nodo = reader.GetString(reader.GetOrdinal("nodo_id")),
                Nombre = reader.GetString(reader.GetOrdinal("nombre")),
                UltimaGuardadaAt = Lector.Fecha(reader, "ultima_medicion_at"),
                Guardadas24h = (int)(Lector.Entero(reader, "mediciones_24h") ?? 0),
                AlertasActivas = (int)(Lector.Entero(reader, "alertas_activas") ?? 0)
            });
        }

        return lista;
    }

    /// <summary>
    /// Los 5 indicadores (sp_indicadores).
    /// </summary>
    public async Task<Indicadores> IndicadoresAsync()
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_indicadores", connection)
        {
            CommandType = CommandType.StoredProcedure
        };

        await using var reader = await command.ExecuteReaderAsync();
        var indicadores = new Indicadores();
        if (await reader.ReadAsync())
        {
            indicadores.TempActual = Lector.Numero(reader, "temp_actual");
            indicadores.TempPromedio = Lector.Numero(reader, "temp_promedio");
            indicadores.TempMinima = Lector.Numero(reader, "temp_minima");
            indicadores.TempMaxima = Lector.Numero(reader, "temp_maxima");
            indicadores.MinutosFueraRango = Lector.Numero(reader, "minutos_fuera_rango") ?? 0;
            indicadores.Aperturas = (int)(Lector.Entero(reader, "aperturas") ?? 0);
            indicadores.IncidentesManejo = (int)(Lector.Entero(reader, "incidentes_manejo") ?? 0);
            indicadores.MedicionesGuardadas24h = (int)(Lector.Entero(reader, "mediciones_guardadas_24h") ?? 0);
            indicadores.PrimeraMedicion24h = Lector.Fecha(reader, "primera_medicion_24h");
        }

        return indicadores;
    }

    /// <summary>
    /// Un renglón por tipo de alerta (sp_resumen_alertas).
    /// </summary>
    public async Task<List<ResumenAlerta>> ResumenAlertasAsync()
    {
        var lista = new List<ResumenAlerta>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_resumen_alertas", connection)
        {
            CommandType = CommandType.StoredProcedure
        };

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            lista.Add(new ResumenAlerta
            {
                Tipo = reader.GetString(reader.GetOrdinal("tipo")),
                Total = (int)(Lector.Entero(reader, "total") ?? 0),
                Abiertas = (int)(Lector.Entero(reader, "abiertas") ?? 0),
                UltimoInicio = Lector.Fecha(reader, "ultimo_inicio"),
                Minutos = Lector.Numero(reader, "minutos") ?? 0,
                ValorMax = Lector.Numero(reader, "valor_max")
            });
        }

        return lista;
    }

    /// <summary>
    /// Para GET /api/estado: comprueba que la base conteste.
    /// </summary>
    public async Task<bool> BaseResponde()
    {
        try
        {
            await using var connection = _connectionFactory.CreateConnection();
            await connection.OpenAsync();
            await using var command = new MySqlCommand("SELECT 1", connection);
            await command.ExecuteScalarAsync();
            return true;
        }
        catch
        {
            return false;
        }
    }
}
