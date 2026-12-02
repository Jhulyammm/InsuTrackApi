using System.Data;
using InsuTrack.Entities;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Acceso a la tabla mediciones con ADO.NET y procedimientos almacenados (como la plantilla).
/// </summary>
public class MedicionRepository
{
    private readonly DbConnectionFactory _connectionFactory;

    public MedicionRepository(DbConnectionFactory connectionFactory)
    {
        _connectionFactory = connectionFactory;
    }

    /// <summary>
    /// Llama a sp_insertar_medicion y regresa el id que quedó en la tabla.
    /// </summary>
    public async Task<long> InsertarAsync(Medicion medicion)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_insertar_medicion", connection)
        {
            CommandType = CommandType.StoredProcedure
        };

        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = medicion.Nodo });
        command.Parameters.Add(new MySqlParameter("p_sensor", MySqlDbType.VarChar) { Value = medicion.Sensor });
        command.Parameters.Add(new MySqlParameter("p_variable", MySqlDbType.VarChar) { Value = medicion.Variable });
        command.Parameters.Add(new MySqlParameter("p_valor", MySqlDbType.Double) { Value = medicion.Valor });
        command.Parameters.Add(new MySqlParameter("p_unidad", MySqlDbType.VarChar) { Value = medicion.Unidad });
        command.Parameters.Add(new MySqlParameter("p_seq", MySqlDbType.Int64) { Value = (object?)medicion.Seq ?? DBNull.Value });
        command.Parameters.Add(new MySqlParameter("p_uptime", MySqlDbType.Int64) { Value = (object?)medicion.UptimeMs ?? DBNull.Value });
        command.Parameters.Add(new MySqlParameter("p_motivo", MySqlDbType.VarChar) { Value = (object?)medicion.Motivo ?? DBNull.Value });

        var resultado = await command.ExecuteScalarAsync();
        return Convert.ToInt64(resultado);
    }

    /// <summary>
    /// Las últimas lecturas guardadas. nodo o variable en null significa "todos".
    /// </summary>
    public async Task<List<Medicion>> ListarAsync(string? nodo, string? variable, int limite)
    {
        var lista = new List<Medicion>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_listar_mediciones", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = (object?)nodo ?? DBNull.Value });
        command.Parameters.Add(new MySqlParameter("p_variable", MySqlDbType.VarChar) { Value = (object?)variable ?? DBNull.Value });
        command.Parameters.Add(new MySqlParameter("p_limite", MySqlDbType.Int32) { Value = limite });

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            lista.Add(new Medicion
            {
                Id = reader.GetInt64(reader.GetOrdinal("id")),
                Nodo = reader.GetString(reader.GetOrdinal("nodo")),
                Sensor = reader.GetString(reader.GetOrdinal("sensor")),
                Variable = reader.GetString(reader.GetOrdinal("variable")),
                Valor = reader.GetDouble(reader.GetOrdinal("valor")),
                Unidad = reader.GetString(reader.GetOrdinal("unidad")),
                Seq = Lector.Entero(reader, "seq"),
                UptimeMs = Lector.Entero(reader, "uptime_ms"),
                Motivo = Lector.Texto(reader, "motivo"),
                Topico = Lector.Texto(reader, "topico"),
                RecibidoAt = Lector.Fecha(reader, "recibido_at")
            });
        }

        return lista;
    }

    /// <summary>
    /// El último valor guardado de cada variable de cada nodo.
    /// </summary>
    public async Task<List<Medicion>> UltimasPorVariableAsync()
    {
        var lista = new List<Medicion>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_ultimas_mediciones", connection)
        {
            CommandType = CommandType.StoredProcedure
        };

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            lista.Add(new Medicion
            {
                Nodo = reader.GetString(reader.GetOrdinal("nodo")),
                Variable = reader.GetString(reader.GetOrdinal("variable")),
                Valor = reader.GetDouble(reader.GetOrdinal("valor")),
                Unidad = reader.GetString(reader.GetOrdinal("unidad")),
                Motivo = Lector.Texto(reader, "motivo"),
                RecibidoAt = Lector.Fecha(reader, "recibido_at")
            });
        }

        return lista;
    }
}
