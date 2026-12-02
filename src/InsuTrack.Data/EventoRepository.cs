using System.Data;
using InsuTrack.Entities;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Acceso a la tabla eventos (alertas con inicio y fin).
/// </summary>
public class EventoRepository
{
    private readonly DbConnectionFactory _connectionFactory;

    public EventoRepository(DbConnectionFactory connectionFactory)
    {
        _connectionFactory = connectionFactory;
    }

    /// <summary>
    /// Abre una alerta (sp_abrir_evento) y regresa su id.
    /// </summary>
    public async Task<int> AbrirAsync(Evento evento)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_abrir_evento", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = evento.Nodo });
        command.Parameters.Add(new MySqlParameter("p_tipo", MySqlDbType.VarChar) { Value = evento.Tipo });
        command.Parameters.Add(new MySqlParameter("p_valor", MySqlDbType.Decimal) { Value = (object?)evento.Valor ?? DBNull.Value });
        command.Parameters.Add(new MySqlParameter("p_detalle", MySqlDbType.VarChar) { Value = (object?)evento.Detalle ?? DBNull.Value });

        var resultado = await command.ExecuteScalarAsync();
        return Convert.ToInt32(resultado);
    }

    /// <summary>
    /// Cierra la alerta abierta de ese tipo (sp_cerrar_evento). Regresa su id, o null si no había ninguna abierta.
    /// </summary>
    public async Task<int?> CerrarAsync(Evento evento)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_cerrar_evento", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = evento.Nodo });
        command.Parameters.Add(new MySqlParameter("p_tipo", MySqlDbType.VarChar) { Value = evento.Tipo });
        command.Parameters.Add(new MySqlParameter("p_valor", MySqlDbType.Decimal) { Value = (object?)evento.Valor ?? DBNull.Value });

        var resultado = await command.ExecuteScalarAsync();
        if (resultado == null || resultado == DBNull.Value)
        {
            return null;
        }
        return Convert.ToInt32(resultado);
    }

    /// <summary>
    /// Las alertas más recientes, abiertas y cerradas.
    /// </summary>
    public async Task<List<Evento>> ListarAsync(int limite)
    {
        var lista = new List<Evento>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_listar_eventos", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_limite", MySqlDbType.Int32) { Value = limite });

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            lista.Add(new Evento
            {
                Id = reader.GetInt32(reader.GetOrdinal("evento_id")),
                Nodo = reader.GetString(reader.GetOrdinal("nodo_id")),
                Tipo = reader.GetString(reader.GetOrdinal("tipo")),
                Valor = Lector.Numero(reader, "valor_pico"),
                Detalle = Lector.Texto(reader, "detalle"),
                InicioAt = Lector.Fecha(reader, "inicio_at"),
                FinAt = Lector.Fecha(reader, "fin_at"),
                DuracionS = Lector.Entero(reader, "duracion_s")
            });
        }

        return lista;
    }
}
