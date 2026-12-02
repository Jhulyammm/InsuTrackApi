using MySqlConnector;

namespace InsuTrack.Data;

/// <summary>
/// Ayudas para leer columnas que pueden venir vacías (NULL) sin repetir el mismo if en todos lados.
/// </summary>
public static class Lector
{
    public static string? Texto(MySqlDataReader reader, string columna)
    {
        int i = reader.GetOrdinal(columna);
        return reader.IsDBNull(i) ? null : reader.GetString(i);
    }

    public static double? Numero(MySqlDataReader reader, string columna)
    {
        int i = reader.GetOrdinal(columna);
        return reader.IsDBNull(i) ? null : Convert.ToDouble(reader.GetValue(i));
    }

    public static long? Entero(MySqlDataReader reader, string columna)
    {
        int i = reader.GetOrdinal(columna);
        return reader.IsDBNull(i) ? null : Convert.ToInt64(reader.GetValue(i));
    }

    public static DateTime? Fecha(MySqlDataReader reader, string columna)
    {
        int i = reader.GetOrdinal(columna);
        return reader.IsDBNull(i) ? null : reader.GetDateTime(i);
    }
}
