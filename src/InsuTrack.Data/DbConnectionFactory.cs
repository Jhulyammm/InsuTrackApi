using Microsoft.Extensions.Configuration;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Fábrica de conexiones a MySQL (como la de la plantilla, pero con MySqlConnector en lugar de SqlClient,
/// porque la base del equipo en el servidor 10.14.255.112 es MySQL).
/// La cadena de conexión sale de appsettings.json y la contraseña de secretos.json.
/// </summary>
public class DbConnectionFactory
{
    private readonly string _connectionString;

    public DbConnectionFactory(IConfiguration configuration)
    {
        _connectionString = configuration.GetConnectionString("DefaultConnection")
            ?? throw new InvalidOperationException("No se encontró la cadena de conexión 'DefaultConnection'.");
    }

    /// <summary>
    /// Crea una conexión nueva. Quien la usa la abre y la cierra con 'await using'.
    /// </summary>
    public MySqlConnection CreateConnection()
    {
        return new MySqlConnection(_connectionString);
    }
}
