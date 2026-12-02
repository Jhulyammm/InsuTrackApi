-- 03_datos.sql
-- Los 5 nodos con la MAC de su placa. Cada sketch imprime su MAC al arrancar, para comprobarla.
-- Si el nodo ya existe, solo se actualizan sus datos.
USE iot_reto;

INSERT INTO nodos (nodo_id, nombre, ubicacion, modo_energia, intervalo_lectura_s,
                   mac_address, responsable, sensor, actuador) VALUES
  ('N1', 'Temperatura y humedad', 'Centro de la caja', 'activo', 5, '48:3F:DA:0C:DA:22', 'Carolina', 'DHT11',                 'Ventilador o LED'),
  ('N2', 'Tapa y movimiento',     'Tapa de la caja',   'activo', 1, '30:83:98:86:04:44', 'Andres',   'Boton de tapa y PIR',   'LED RGB'),
  ('N3', 'Golpes e inclinacion',  'Fondo de la caja',  'activo', 1, 'BC:DD:C2:24:6A:32', 'Jhulyam',  'Acelerometro ADXL345',  'Buzzer'),
  ('N4', 'Luz dentro de la caja', 'Junto a la tapa',   'activo', 1, '08:3A:8D:D3:83:EB', 'Daniela',  'Fotorresistencia LDR',  'LED'),
  ('N5', 'Peso de la carga',      'Base de la caja',   'activo', 2, '30:83:98:86:2B:77', 'Jimena',   'Celda de carga HX711',  'LED RGB')
AS nuevo
ON DUPLICATE KEY UPDATE
  nombre = nuevo.nombre,
  ubicacion = nuevo.ubicacion,
  modo_energia = nuevo.modo_energia,
  intervalo_lectura_s = nuevo.intervalo_lectura_s,
  mac_address = nuevo.mac_address,
  responsable = nuevo.responsable,
  sensor = nuevo.sensor,
  actuador = nuevo.actuador;

SELECT * FROM nodos ORDER BY nodo_id;
