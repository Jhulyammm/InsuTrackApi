using InsuTrack.Api.Mqtt;
using InsuTrack.Business;
using InsuTrack.Data;

var builder = WebApplication.CreateBuilder(args);

// secretos.json NO se entrega: trae la contraseña de la base, las llaves de los nodos y la clave del tablero.
// Se copia de secretos.ejemplo.json y se llena en cada máquina.
builder.Configuration.AddJsonFile("secretos.json", optional: true, reloadOnChange: false);

// Inyección de dependencias (igual que la plantilla, por capas).
// Todo es Singleton: estas clases no guardan datos de una petición a otra,
// y además las usa el servicio de MQTT, que vive todo el tiempo.

// 1. Capa Data: conexiones y repositorios
builder.Services.AddSingleton<DbConnectionFactory>();
builder.Services.AddSingleton<MedicionRepository>();
builder.Services.AddSingleton<EventoRepository>();
builder.Services.AddSingleton<ComandoRepository>();
builder.Services.AddSingleton<TableroRepository>();

// 2. Capa Business: reglas, firma y lo que llega en vivo
builder.Services.AddSingleton<LlavesNodos>();
builder.Services.AddSingleton<DatosEnVivo>();
builder.Services.AddSingleton<MedicionService>();
builder.Services.AddSingleton<EventoService>();
builder.Services.AddSingleton<ComandoService>();
builder.Services.AddSingleton<TableroService>();
builder.Services.AddSingleton<ProcesadorMqtt>();

// 3. MQTT: un solo cliente que corre en segundo plano y que también usan los controladores
builder.Services.AddSingleton<MqttServicio>();
builder.Services.AddHostedService(proveedor => proveedor.GetRequiredService<MqttServicio>());

// 4. Controladores
builder.Services.AddControllers();

var app = builder.Build();

// Aviso si faltan las llaves: sin ellas la API rechaza todo lo que mandan los nodos.
var llaves = app.Services.GetRequiredService<LlavesNodos>();
if (llaves.Nodos().Count == 0)
{
    app.Logger.LogWarning("No hay llaves de nodos: copia secretos.ejemplo.json como secretos.json y llénalo.");
}
else
{
    app.Logger.LogInformation("Nodos con llave: {Nodos}", string.Join(", ", llaves.Nodos()));
}

// El tablero son archivos estáticos en wwwroot (index.html, tablero.js, estilos.css).
app.UseDefaultFiles();
app.UseStaticFiles();

app.MapControllers();

app.Run();
