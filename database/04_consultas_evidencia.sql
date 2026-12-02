-- 04_consultas_evidencia.sql
-- Consultas para las capturas del reporte y para enseñar la base en la demo. Se corren una por una.
USE iot_reto;

-- Q1. Las últimas 20 lecturas guardadas (todas llegaron por HTTP desde un nodo).
SELECT id, nodo, variable, valor, unidad, motivo, seq, recibido_at
FROM mediciones ORDER BY id DESC LIMIT 20;

-- Q2. Por qué se guardó cada lectura: alerta, cambio, latido o comando.
SELECT nodo, motivo, COUNT(*) AS lecturas
FROM mediciones WHERE motivo IS NOT NULL
GROUP BY nodo, motivo ORDER BY nodo, motivo;

-- Q3. Alertas abiertas en este momento.
SELECT evento_id, nodo_id, tipo, valor_pico, inicio_at,
       TIMESTAMPDIFF(SECOND, inicio_at, NOW()) AS segundos_abierta
FROM eventos WHERE fin_at IS NULL ORDER BY inicio_at;

-- Q4. Historial de alertas con su duración.
SELECT e.evento_id, n.nombre, e.tipo, e.inicio_at, e.fin_at,
       TIMESTAMPDIFF(SECOND, e.inicio_at, IFNULL(e.fin_at, NOW())) AS duracion_s
FROM eventos e JOIN nodos n ON n.nodo_id = e.nodo_id
ORDER BY e.evento_id DESC LIMIT 20;

-- Q5. Comandos mandados a los nodos y si contestaron.
SELECT cmd_id, nodo_id, tipo, JSON_UNQUOTE(JSON_EXTRACT(payload, '$.valor')) AS valor,
       estado, creado_at, respondido_at
FROM comandos ORDER BY creado_at DESC LIMIT 20;

-- Q6. Último contacto guardado de cada nodo (C1 del Avance 2, versión simple).
SELECT n.nodo_id, n.nombre, MAX(m.recibido_at) AS ultima_lectura_guardada
FROM nodos n LEFT JOIN mediciones m ON m.nodo = n.nodo_id
GROUP BY n.nodo_id, n.nombre ORDER BY n.nodo_id;

-- Q7. Los 5 indicadores del tablero (mismo cálculo que usa la API).
CALL sp_indicadores();
