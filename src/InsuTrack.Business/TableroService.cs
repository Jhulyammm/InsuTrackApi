using InsuTrack.Data;
using InsuTrack.Entities;

namespace InsuTrack.Business;

/// <summary>
/// Arma la respuesta del tablero con los datos de la base y los datos en vivo de MQTT.
/// </summary>
public class TableroService
{
    private readonly TableroRepository _tablero;
    private readonly MedicionRepository _mediciones;
    private readonly EventoRepository _eventos;
    private readonly ComandoRepository _comandos;
    private readonly DatosEnVivo _enVivo;

    public TableroService(TableroRepository tablero, MedicionRepository mediciones, EventoRepository eventos,
                          ComandoRepository comandos, DatosEnVivo enVivo)
    {
        _tablero = tablero;
        _mediciones = mediciones;
        _eventos = eventos;
        _comandos = comandos;
        _enVivo = enVivo;
    }

    public async Task<Tablero> ArmarAsync(bool mqttConectado)
    {
        var tablero = new Tablero
        {
            Hora = DateTime.Now,
            MqttConectado = mqttConectado,
            MensajesVivo = _enVivo.MensajesVivo(),
            MensajesRechazados = _enVivo.MensajesRechazados(),
            Indicadores = await _tablero.IndicadoresAsync(),
            Nodos = await _tablero.EstadoNodosAsync(),
            Eventos = await _eventos.ListarAsync(15),
            ResumenAlertas = await _tablero.ResumenAlertasAsync(),
            Comandos = await _comandos.ListarAsync(30),
            MqttRecientes = _enVivo.MensajesRecientes()
        };

        foreach (Comando comando in tablero.Comandos)
        {
            comando.Respuesta = _enVivo.RespuestaDe(comando.CmdId);
        }

        List<Medicion> ultimas = await _mediciones.UltimasPorVariableAsync();
        foreach (NodoTablero nodo in tablero.Nodos)
        {
            nodo.UltimasGuardadas = ultimas.Where(m => m.Nodo == nodo.Nodo).ToList();
            _enVivo.LlenarNodo(nodo);
        }

        return tablero;
    }
}
