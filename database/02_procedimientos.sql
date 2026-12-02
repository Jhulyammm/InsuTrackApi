-- 02_procedimientos.sql
-- Procedimientos que usa la API. Cada uno se borra y se vuelve a crear, así que se puede correr varias veces.
USE iot_reto;

DELIMITER $$

-- Guarda una medición que llegó por HTTP.
-- Si el nodo reintenta el mismo mensaje (mismo seq y uptime), no se duplica:
-- se regresa el id que ya existía.
DROP PROCEDURE IF EXISTS sp_insertar_medicion $$
CREATE PROCEDURE sp_insertar_medicion(
  IN p_nodo     VARCHAR(10),
  IN p_sensor   VARCHAR(30),
  IN p_variable VARCHAR(30),
  IN p_valor    DOUBLE,
  IN p_unidad   VARCHAR(10),
  IN p_seq      BIGINT,
  IN p_uptime   BIGINT,
  IN p_motivo   VARCHAR(10)
)
BEGIN
  DECLARE v_id BIGINT DEFAULT NULL;

  IF p_seq IS NOT NULL AND p_uptime IS NOT NULL THEN
    SELECT id INTO v_id FROM mediciones
    WHERE nodo = p_nodo AND variable = p_variable AND seq = p_seq AND uptime_ms = p_uptime
    LIMIT 1;
  END IF;

  IF v_id IS NULL THEN
    INSERT INTO mediciones (nodo, sensor, variable, valor, unidad, id_mensaje, topico, seq, uptime_ms, motivo)
    VALUES (p_nodo, p_sensor, p_variable, p_valor, p_unidad,
            CONCAT(p_nodo, '-', IFNULL(p_seq, 0)), 'http', p_seq, p_uptime, p_motivo);
    SET v_id = LAST_INSERT_ID();
  END IF;

  SELECT v_id AS id;
END $$

-- Abre una alerta. Si ya hay una abierta del mismo tipo en ese nodo,
-- regresa esa (así un reintento del nodo no crea dos).
DROP PROCEDURE IF EXISTS sp_abrir_evento $$
CREATE PROCEDURE sp_abrir_evento(
  IN p_nodo    CHAR(2),
  IN p_tipo    VARCHAR(20),
  IN p_valor   DECIMAL(8,2),
  IN p_detalle VARCHAR(200)
)
BEGIN
  DECLARE v_id INT DEFAULT NULL;

  SELECT evento_id INTO v_id FROM eventos
  WHERE nodo_id = p_nodo AND tipo = p_tipo AND fin_at IS NULL
  ORDER BY evento_id DESC LIMIT 1;

  IF v_id IS NULL THEN
    INSERT INTO eventos (nodo_id, tipo, severidad, inicio_at, calidad_tiempo, valor_pico, detalle)
    VALUES (p_nodo, p_tipo, 'alarma', NOW(), 'servidor', p_valor, p_detalle);
    SET v_id = LAST_INSERT_ID();
  END IF;

  SELECT v_id AS id;
END $$

-- Cierra la alerta abierta más reciente de ese tipo en ese nodo.
-- Regresa el id cerrado (o NULL si no había ninguna abierta).
DROP PROCEDURE IF EXISTS sp_cerrar_evento $$
CREATE PROCEDURE sp_cerrar_evento(
  IN p_nodo  CHAR(2),
  IN p_tipo  VARCHAR(20),
  IN p_valor DECIMAL(8,2)
)
BEGIN
  DECLARE v_id INT DEFAULT NULL;

  SELECT evento_id INTO v_id FROM eventos
  WHERE nodo_id = p_nodo AND tipo = p_tipo AND fin_at IS NULL
  ORDER BY evento_id DESC LIMIT 1;

  IF v_id IS NOT NULL THEN
    UPDATE eventos SET fin_at = NOW() WHERE evento_id = v_id;
  END IF;

  SELECT v_id AS id;
END $$

-- Siguiente número de comando para un nodo (1, 2, 3...).
-- El nodo solo acepta un comando si su número es mayor al último que aceptó.
DROP PROCEDURE IF EXISTS sp_siguiente_contador $$
CREATE PROCEDURE sp_siguiente_contador(IN p_nodo CHAR(2))
BEGIN
  SELECT IFNULL(MAX(CAST(SUBSTRING_INDEX(cmd_id, '-', -1) AS UNSIGNED)), 0) + 1 AS contador
  FROM comandos
  WHERE nodo_id = p_nodo;
END $$

-- Registra un comando que la API está por publicar. Vence en 1 minuto.
DROP PROCEDURE IF EXISTS sp_registrar_comando $$
CREATE PROCEDURE sp_registrar_comando(
  IN p_cmd_id   VARCHAR(40),
  IN p_nodo     CHAR(2),
  IN p_tipo     VARCHAR(20),
  IN p_valor    VARCHAR(200),
  IN p_contador INT
)
BEGIN
  INSERT INTO comandos (cmd_id, nodo_id, tipo, payload, creado_at, vence_at, estado)
  VALUES (p_cmd_id, p_nodo, p_tipo, JSON_OBJECT('valor', p_valor, 'contador', p_contador),
          NOW(), NOW() + INTERVAL 1 MINUTE, 'pendiente');
  SELECT ROW_COUNT() AS filas;
END $$

-- Cambia el estado de un comando: enviado, ok, rechazado.
DROP PROCEDURE IF EXISTS sp_actualizar_comando $$
CREATE PROCEDURE sp_actualizar_comando(IN p_cmd_id VARCHAR(40), IN p_estado VARCHAR(12))
BEGIN
  UPDATE comandos
  SET estado = p_estado,
      respondido_at = IF(p_estado IN ('ok', 'rechazado'), NOW(), respondido_at)
  WHERE cmd_id = p_cmd_id;
  SELECT ROW_COUNT() AS filas;
END $$

-- Consultas para el tablero y para las evidencias (GET de la API).
DROP PROCEDURE IF EXISTS sp_listar_mediciones $$
CREATE PROCEDURE sp_listar_mediciones(
  IN p_nodo     VARCHAR(10),
  IN p_variable VARCHAR(30),
  IN p_limite   INT
)
BEGIN
  -- p_nodo o p_variable en NULL significa "todos".
  SELECT id, nodo, sensor, variable, valor, unidad, seq, uptime_ms, motivo, topico, recibido_at
  FROM mediciones
  WHERE (p_nodo IS NULL OR nodo = p_nodo)
    AND (p_variable IS NULL OR variable = p_variable)
  ORDER BY id DESC
  LIMIT p_limite;
END $$

DROP PROCEDURE IF EXISTS sp_listar_eventos $$
CREATE PROCEDURE sp_listar_eventos(IN p_limite INT)
BEGIN
  SELECT e.evento_id, e.nodo_id, e.tipo, e.valor_pico, e.detalle, e.inicio_at, e.fin_at,
         TIMESTAMPDIFF(SECOND, e.inicio_at, IFNULL(e.fin_at, NOW())) AS duracion_s
  FROM eventos e
  ORDER BY e.evento_id DESC
  LIMIT p_limite;
END $$

DROP PROCEDURE IF EXISTS sp_listar_comandos $$
CREATE PROCEDURE sp_listar_comandos(IN p_limite INT)
BEGIN
  SELECT cmd_id, nodo_id, tipo,
         JSON_UNQUOTE(JSON_EXTRACT(payload, '$.valor')) AS valor,
         estado, creado_at, respondido_at
  FROM comandos
  ORDER BY creado_at DESC, cmd_id DESC
  LIMIT p_limite;
END $$

-- Un renglón por nodo: cuándo guardó su última lectura y cuántas alertas tiene abiertas.
DROP PROCEDURE IF EXISTS sp_estado_nodos $$
CREATE PROCEDURE sp_estado_nodos()
BEGIN
  SELECT n.nodo_id, n.nombre,
         (SELECT MAX(m.recibido_at) FROM mediciones m WHERE m.nodo = n.nodo_id) AS ultima_medicion_at,
         (SELECT COUNT(*) FROM mediciones m
           WHERE m.nodo = n.nodo_id AND m.recibido_at >= NOW() - INTERVAL 1 DAY) AS mediciones_24h,
         (SELECT COUNT(*) FROM eventos e WHERE e.nodo_id = n.nodo_id AND e.fin_at IS NULL) AS alertas_activas
  FROM nodos n
  ORDER BY n.nodo_id;
END $$

-- El último valor guardado de cada variable de cada nodo.
DROP PROCEDURE IF EXISTS sp_ultimas_mediciones $$
CREATE PROCEDURE sp_ultimas_mediciones()
BEGIN
  SELECT m.nodo, m.variable, m.valor, m.unidad, m.motivo, m.recibido_at
  FROM mediciones m
  JOIN (SELECT nodo, variable, MAX(id) AS id FROM mediciones GROUP BY nodo, variable) u
    ON u.id = m.id
  ORDER BY m.nodo, m.variable;
END $$

-- Un renglón por tipo de alerta (últimas 24 h y las que siguen abiertas): lo usa la hoja de recepción del tablero.
DROP PROCEDURE IF EXISTS sp_resumen_alertas $$
CREATE PROCEDURE sp_resumen_alertas()
BEGIN
  SELECT tipo,
         COUNT(*) AS total,
         SUM(fin_at IS NULL) AS abiertas,
         MAX(inicio_at) AS ultimo_inicio,
         ROUND(SUM(TIMESTAMPDIFF(SECOND, inicio_at, IFNULL(fin_at, NOW()))) / 60, 1) AS minutos,
         MAX(valor_pico) AS valor_max
  FROM eventos
  WHERE inicio_at >= NOW() - INTERVAL 1 DAY OR fin_at IS NULL
  GROUP BY tipo;
END $$

-- Los 5 indicadores del Discovery, calculados sobre las últimas 24 horas.
DROP PROCEDURE IF EXISTS sp_indicadores $$
CREATE PROCEDURE sp_indicadores()
BEGIN
  SELECT
    -- 1. Temperatura actual de la caja (última que guardó el N1)
    (SELECT valor FROM mediciones WHERE nodo = 'N1' AND variable = 'temperatura'
      ORDER BY id DESC LIMIT 1) AS temp_actual,
    -- 2. Promedio, mínima y máxima del recorrido
    (SELECT ROUND(AVG(valor), 1) FROM mediciones WHERE nodo = 'N1' AND variable = 'temperatura'
      AND recibido_at >= NOW() - INTERVAL 1 DAY) AS temp_promedio,
    (SELECT MIN(valor) FROM mediciones WHERE nodo = 'N1' AND variable = 'temperatura'
      AND recibido_at >= NOW() - INTERVAL 1 DAY) AS temp_minima,
    (SELECT MAX(valor) FROM mediciones WHERE nodo = 'N1' AND variable = 'temperatura'
      AND recibido_at >= NOW() - INTERVAL 1 DAY) AS temp_maxima,
    -- 3. Minutos fuera de rango (suma de lo que duraron las alertas de temperatura)
    (SELECT ROUND(IFNULL(SUM(TIMESTAMPDIFF(SECOND, inicio_at, IFNULL(fin_at, NOW()))), 0) / 60, 1)
      FROM eventos WHERE tipo IN ('temperatura_alta', 'temperatura_baja')
      AND inicio_at >= NOW() - INTERVAL 1 DAY) AS minutos_fuera_rango,
    -- 4. Veces que se abrió la caja (tapa del N2 o luz del N4)
    (SELECT COUNT(*) FROM eventos WHERE tipo IN ('tapa_abierta', 'luz')
      AND inicio_at >= NOW() - INTERVAL 1 DAY) AS aperturas,
    -- 5. Incidentes de manejo (golpes e inclinación del N3, peso incorrecto del N5)
    (SELECT COUNT(*) FROM eventos WHERE tipo IN ('golpe', 'inclinacion', 'peso_incorrecto')
      AND inicio_at >= NOW() - INTERVAL 1 DAY) AS incidentes_manejo,
    -- Extra: cuántas lecturas se guardaron (para comparar contra las que pasaron por MQTT)
    (SELECT COUNT(*) FROM mediciones WHERE recibido_at >= NOW() - INTERVAL 1 DAY) AS mediciones_guardadas_24h,
    -- Desde cuándo hay datos (la base no tiene "viaje": el tablero muestra desde la primera lectura de las últimas 24 h)
    (SELECT MIN(recibido_at) FROM mediciones WHERE recibido_at >= NOW() - INTERVAL 1 DAY) AS primera_medicion_24h,
    NOW() AS calculado_at;
END $$

DELIMITER ;
