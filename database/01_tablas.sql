-- 01_tablas.sql
-- Tablas que usa la API. Se puede correr varias veces sin borrar datos:
-- nodos, eventos y comandos ya existen desde el Avance 2 y CREATE TABLE IF NOT EXISTS no las toca.
USE iot_reto;

-- Los 5 NodeMCU. La MAC identifica cada placa, como en la actividad WhoAmI.
CREATE TABLE IF NOT EXISTS nodos (
  nodo_id              CHAR(2)      PRIMARY KEY,
  nombre               VARCHAR(60)  NOT NULL,
  ubicacion            VARCHAR(100) NOT NULL,
  modo_energia         VARCHAR(20)  NOT NULL,
  intervalo_lectura_s  INT          NOT NULL,
  mac_address          VARCHAR(17)  NULL,
  responsable          VARCHAR(40)  NULL,
  sensor               VARCHAR(40)  NULL,
  actuador             VARCHAR(40)  NULL,
  UNIQUE KEY uq_nodos_mac (mac_address)
);

-- Si nodos ya existía sin estas columnas, se agregan.
-- MySQL no tiene ADD COLUMN IF NOT EXISTS, por eso primero se revisa information_schema.
SET @falta := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
               WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'nodos' AND COLUMN_NAME = 'mac_address');
SET @sql := IF(@falta, 'ALTER TABLE nodos ADD COLUMN mac_address VARCHAR(17) NULL', 'SELECT ''mac_address ya existe''');
PREPARE paso FROM @sql; EXECUTE paso; DEALLOCATE PREPARE paso;

SET @falta := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
               WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'nodos' AND COLUMN_NAME = 'responsable');
SET @sql := IF(@falta, 'ALTER TABLE nodos ADD COLUMN responsable VARCHAR(40) NULL', 'SELECT ''responsable ya existe''');
PREPARE paso FROM @sql; EXECUTE paso; DEALLOCATE PREPARE paso;

SET @falta := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
               WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'nodos' AND COLUMN_NAME = 'sensor');
SET @sql := IF(@falta, 'ALTER TABLE nodos ADD COLUMN sensor VARCHAR(40) NULL', 'SELECT ''sensor ya existe''');
PREPARE paso FROM @sql; EXECUTE paso; DEALLOCATE PREPARE paso;

SET @falta := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
               WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'nodos' AND COLUMN_NAME = 'actuador');
SET @sql := IF(@falta, 'ALTER TABLE nodos ADD COLUMN actuador VARCHAR(40) NULL', 'SELECT ''actuador ya existe''');
PREPARE paso FROM @sql; EXECUTE paso; DEALLOCATE PREPARE paso;

-- Dos nodos no pueden tener la misma MAC.
SET @falta := (SELECT COUNT(*) = 0 FROM information_schema.STATISTICS
               WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'nodos' AND INDEX_NAME = 'uq_nodos_mac');
SET @sql := IF(@falta, 'ALTER TABLE nodos ADD UNIQUE KEY uq_nodos_mac (mac_address)', 'SELECT ''uq_nodos_mac ya existe''');
PREPARE paso FROM @sql; EXECUTE paso; DEALLOCATE PREPARE paso;

-- Lecturas que los nodos mandaron por HTTP. Lo que llega por MQTT no se guarda.
CREATE TABLE IF NOT EXISTS mediciones (
  id           BIGINT       NOT NULL AUTO_INCREMENT,
  nodo         VARCHAR(10)  NOT NULL,
  sensor       VARCHAR(30)  NOT NULL,
  viaje        VARCHAR(20)  NULL,
  variable     VARCHAR(30)  NOT NULL,
  valor        DOUBLE       NOT NULL,
  unidad       VARCHAR(10)  NOT NULL,
  id_mensaje   VARCHAR(40)  NOT NULL,
  topico       VARCHAR(120) NOT NULL,
  medida_at    DATETIME     NULL,
  seq          BIGINT       NULL,
  uptime_ms    BIGINT       NULL,
  mac          VARCHAR(17)  NULL,
  recibido_at  DATETIME(3)  NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
  motivo       VARCHAR(10)  NULL,
  PRIMARY KEY (id)
);

-- La columna motivo, si falta.
SET @falta_motivo := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
                      WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'mediciones' AND COLUMN_NAME = 'motivo');
SET @sql := IF(@falta_motivo, 'ALTER TABLE mediciones ADD COLUMN motivo VARCHAR(10) NULL', 'SELECT ''motivo ya existe''');
PREPARE paso FROM @sql;
EXECUTE paso;
DEALLOCATE PREPARE paso;

-- Alertas con inicio y fin.
CREATE TABLE IF NOT EXISTS eventos (
  evento_id       INT AUTO_INCREMENT PRIMARY KEY,
  viaje_id        INT          NULL,
  nodo_id         CHAR(2)      NOT NULL,
  seq             INT          NULL,
  message_id      VARCHAR(40)  NULL,
  sensor_id       VARCHAR(16)  NULL,
  tipo            VARCHAR(20)  NOT NULL,
  severidad       VARCHAR(12)  NOT NULL,
  reloj_nodo_at   DATETIME     NULL,
  inicio_at       DATETIME     NOT NULL,
  fin_at          DATETIME     NULL,
  calidad_tiempo  VARCHAR(12)  NOT NULL,
  valor_pico      DECIMAL(8,2) NULL,
  detalle         VARCHAR(200) NULL,
  UNIQUE (nodo_id, seq),
  FOREIGN KEY (nodo_id) REFERENCES nodos(nodo_id)
);

-- Comandos que la API manda a los nodos por MQTT, con su vencimiento y respuesta.
CREATE TABLE IF NOT EXISTS comandos (
  cmd_id         VARCHAR(40)  PRIMARY KEY,
  nodo_id        CHAR(2)      NOT NULL,
  tipo           VARCHAR(20)  NOT NULL,
  payload        JSON,
  creado_at      DATETIME     NOT NULL,
  vence_at       DATETIME     NOT NULL,
  estado         VARCHAR(12)  NOT NULL DEFAULT 'pendiente',
  respondido_at  DATETIME,
  FOREIGN KEY (nodo_id) REFERENCES nodos(nodo_id)
);
