using Microsoft.Extensions.Configuration;
using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Fábrica de conexiones a MySQL con MySqlConnector.
/// Obtiene la cadena de conexión desde la configuración.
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
    /// Crea y devuelve una nueva conexión a MySQL.
    /// </summary>
    public MySqlConnection CreateConnection()
    {
        return new MySqlConnection(_connectionString);
    }
}
