using System.Data;
using InsuTrack.Entities;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Acceso a la tabla comandos (órdenes que la API manda a los nodos).
/// </summary>
public class ComandoRepository
{
    private readonly DbConnectionFactory _connectionFactory;

    public ComandoRepository(DbConnectionFactory connectionFactory)
    {
        _connectionFactory = connectionFactory;
    }

    /// <summary>
    /// El siguiente número de comando para ese nodo (sp_siguiente_contador).
    /// </summary>
    public async Task<int> SiguienteContadorAsync(string nodo)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_siguiente_contador", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = nodo });

        var resultado = await command.ExecuteScalarAsync();
        return Convert.ToInt32(resultado);
    }

    /// <summary>
    /// Guarda el comando antes de publicarlo (sp_registrar_comando).
    /// </summary>
    public async Task RegistrarAsync(Comando comando)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_registrar_comando", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_cmd_id", MySqlDbType.VarChar) { Value = comando.CmdId });
        command.Parameters.Add(new MySqlParameter("p_nodo", MySqlDbType.VarChar) { Value = comando.Nodo });
        command.Parameters.Add(new MySqlParameter("p_tipo", MySqlDbType.VarChar) { Value = comando.Accion });
        command.Parameters.Add(new MySqlParameter("p_valor", MySqlDbType.VarChar) { Value = comando.Valor });
        command.Parameters.Add(new MySqlParameter("p_contador", MySqlDbType.Int32) { Value = comando.Contador });

        await command.ExecuteScalarAsync();
    }

    /// <summary>
    /// Cambia el estado del comando: enviado, ok o rechazado. Regresa false si no existía.
    /// </summary>
    public async Task<bool> ActualizarEstadoAsync(string cmdId, string estado)
    {
        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_actualizar_comando", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_cmd_id", MySqlDbType.VarChar) { Value = cmdId });
        command.Parameters.Add(new MySqlParameter("p_estado", MySqlDbType.VarChar) { Value = estado });

        var resultado = await command.ExecuteScalarAsync();
        return Convert.ToInt32(resultado) > 0;
    }

    /// <summary>
    /// Los comandos más recientes con su estado.
    /// </summary>
    public async Task<List<Comando>> ListarAsync(int limite)
    {
        var lista = new List<Comando>();

        await using var connection = _connectionFactory.CreateConnection();
        await connection.OpenAsync();

        await using var command = new MySqlCommand("sp_listar_comandos", connection)
        {
            CommandType = CommandType.StoredProcedure
        };
        command.Parameters.Add(new MySqlParameter("p_limite", MySqlDbType.Int32) { Value = limite });

        await using var reader = await command.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            string cmdId = reader.GetString(reader.GetOrdinal("cmd_id"));
            lista.Add(new Comando
            {
                CmdId = cmdId,
                Nodo = reader.GetString(reader.GetOrdinal("nodo_id")),
                Accion = reader.GetString(reader.GetOrdinal("tipo")),
                Valor = Lector.Texto(reader, "valor") ?? "-",
                Contador = int.TryParse(cmdId.Split('-').Last(), out int n) ? n : 0,
                Estado = reader.GetString(reader.GetOrdinal("estado")),
                CreadoAt = Lector.Fecha(reader, "creado_at"),
                RespondidoAt = Lector.Fecha(reader, "respondido_at")
            });
        }

        return lista;
    }
}
