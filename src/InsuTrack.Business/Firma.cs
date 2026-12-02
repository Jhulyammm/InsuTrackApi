using System.Security.Cryptography;
using System.Text;

namespace InsuTrack.Business;

/// <summary>
/// Firma de los mensajes con HMAC-SHA256.
/// El nodo y la API comparten una llave secreta. Con la llave se calcula una "firma" del texto;
/// si alguien cambia una sola letra del mensaje, o no tiene la llave, la firma ya no coincide.
/// En el broker público cualquiera puede LEER los mensajes, pero nadie puede INVENTAR uno válido.
/// </summary>
public static class Firma
{
    /// <summary>
    /// Regresa la firma en hexadecimal (64 letras), igual que la calcula el NodeMCU.
    /// </summary>
    public static string Calcular(string llave, string texto)
    {
        using var hmac = new HMACSHA256(Encoding.UTF8.GetBytes(llave));
        byte[] resultado = hmac.ComputeHash(Encoding.UTF8.GetBytes(texto));
        return Convert.ToHexString(resultado).ToLowerInvariant();
    }

    /// <summary>
    /// true si la firma que llegó es la correcta para ese texto (no importan mayúsculas).
    /// </summary>
    public static bool EsValida(string llave, string texto, string? firmaRecibida)
    {
        if (string.IsNullOrWhiteSpace(firmaRecibida))
        {
            return false;
        }

        string esperada = Calcular(llave, texto);
        return string.Equals(esperada, firmaRecibida.Trim(), StringComparison.OrdinalIgnoreCase);
    }
}
