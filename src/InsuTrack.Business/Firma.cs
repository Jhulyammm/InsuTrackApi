using System.Security.Cryptography;
using System.Text;

namespace InsuTrack.Business;

/// <summary>
/// Calcula y verifica firmas HMAC-SHA256 con la llave de cada nodo.
/// </summary>
public static class Firma
{
    /// <summary>
    /// Regresa la firma HMAC-SHA256 del texto en hexadecimal.
    /// </summary>
    public static string Calcular(string llave, string texto)
    {
        using var hmac = new HMACSHA256(Encoding.UTF8.GetBytes(llave));
        byte[] resultado = hmac.ComputeHash(Encoding.UTF8.GetBytes(texto));
        return Convert.ToHexString(resultado).ToLowerInvariant();
    }

    /// <summary>
    /// Indica si la firma recibida corresponde al texto.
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
