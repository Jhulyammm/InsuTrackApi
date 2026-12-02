using InsuTrack.Api.Mqtt;
using InsuTrack.Business;
using InsuTrack.Data;

var builder = WebApplication.CreateBuilder(args);

// Secretos locales: contraseña de la base, llaves de los nodos y clave del tablero.
builder.Configuration.AddJsonFile("secretos.json", optional: true, reloadOnChange: false);

// Inyección de dependencias por capas

// 1. Capa Data: conexiones y repositorios
builder.Services.AddSingleton<DbConnectionFactory>();
builder.Services.AddSingleton<MedicionRepository>();
builder.Services.AddSingleton<EventoRepository>();
builder.Services.AddSingleton<ComandoRepository>();
builder.Services.AddSingleton<TableroRepository>();

// 2. Capa Business: servicios y reglas de negocio
builder.Services.AddSingleton<LlavesNodos>();
builder.Services.AddSingleton<DatosEnVivo>();
builder.Services.AddSingleton<MedicionService>();
builder.Services.AddSingleton<EventoService>();
builder.Services.AddSingleton<ComandoService>();
builder.Services.AddSingleton<TableroService>();
builder.Services.AddSingleton<ProcesadorMqtt>();
builder.Services.AddSingleton<Coordinacion>();

// 3. Cliente MQTT en segundo plano
builder.Services.AddSingleton<MqttServicio>();
builder.Services.AddHostedService(proveedor => proveedor.GetRequiredService<MqttServicio>());

// 4. Controladores
builder.Services.AddControllers();

var app = builder.Build();

// Avisa si no hay llaves de nodos configuradas.
var llaves = app.Services.GetRequiredService<LlavesNodos>();
if (llaves.Nodos().Count == 0)
{
    app.Logger.LogWarning("No hay llaves de nodos: copia secretos.ejemplo.json como secretos.json y llénalo.");
}
else
{
    app.Logger.LogInformation("Nodos con llave: {Nodos}", string.Join(", ", llaves.Nodos()));
}

// Archivos estáticos del tablero en wwwroot.
app.UseDefaultFiles();
app.UseStaticFiles();

app.MapControllers();

app.Run();
