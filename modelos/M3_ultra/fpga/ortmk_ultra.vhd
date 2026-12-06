-- O_RTMk — M3 ultra: diseño de la FPGA (Digilent Cmod A7-35T, reloj de 12 MHz).
--
-- Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
--
-- Un solo archivo (UFBR compila un archivo y toma como superior la primera entidad): la entidad
-- «ortmk_ultra» se declara al principio y su arquitectura va al final, después de las auxiliares.
--
--   ufbr ports modelos/M3_ultra/fpga/ortmk_ultra.vhd
--   export UFBR_DATA=modelos/M3_ultra/fpga/placa      (tarjeta con los 48 pines DIP; la del catálogo solo trae LED y botón)
--   ufbr map   modelos/M3_ultra/fpga/ortmk_ultra.vhd --board digilent-cmod-a7-35-dip
--   ufbr build modelos/M3_ultra/fpga/ortmk_ultra.vhd --board digilent-cmod-a7-35-dip --program
--
-- Qué hace (el ordenador solo carga el diseño, fija consignas y recoge datos):
--   · Sensor de línea TCD1304 (fM = 1 MHz) y ADC AD7980 de 16 bits: lee los 3694 píxeles de cada
--     lectura y SUMA N lecturas en una BRAM de 24 bits por píxel (promedio sin pasar por el PC).
--   · ADS1220 (24 bits, SPI): alterna los dos termistores (interior y exterior), ratiométrico.
--   · Dos PID en coma fija sobre los códigos del ADS1220: láser (2 PWM, solo calienta) y Peltier
--     (DRV8874 en modo PH/EN: dirección + PWM). El PC traduce la consigna de °C a código.
--   · I2C: MS5837-02BA (presión de la muestra, D1/D2) y BME280 (aire de la sala), en bucle; y lecturas
--     de hasta 4 bytes a petición del PC (coeficientes de calibración).
--   · Piezoeléctricos: el comparador de ventana da un pulso por transitorio; se cuentan con su
--     instante (ms).
--   · Bomba peristáltica, dos válvulas y el LED de medida, por registros.
--   · UART a 1 Mbaud con el FTDI de la placa. Tramas del PC: A5 cmd dir d3 d2 d1 d0
--       cmd 57 («W»): escribe el registro dir;  cmd 52 («R»): lo lee → 5A dir d3 d2 d1 d0
--       cmd 46 («F»): envía la suma de la última adquisición → 5B, 3694 × 3 bytes (MSB primero)

-- =====================================================================================================
-- Entidad superior
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity ortmk_ultra is
    -- Pines del zócalo DIP de la Cmod A7 (tarjeta digilent-cmod-a7-35-dip, en fpga/placa): agrupados por
    -- periférico para que cada módulo de la protoboard quede enfrente de sus pines.
    -- ufbr: port=ccd_fm resource=pio1
    -- ufbr: port=ccd_sh resource=pio2
    -- ufbr: port=ccd_icg resource=pio3
    -- ufbr: port=adc_cnv resource=pio4
    -- ufbr: port=adc_sck resource=pio5
    -- ufbr: port=adc_sdo resource=pio6
    -- ufbr: port=ads_cs_n resource=pio7
    -- ufbr: port=ads_sclk resource=pio8
    -- ufbr: port=ads_din resource=pio9
    -- ufbr: port=ads_dout resource=pio10
    -- ufbr: port=ads_drdy_n resource=pio11
    -- ufbr: port=i2c_scl resource=pio12
    -- ufbr: port=i2c_sda resource=pio13
    -- ufbr: port=piezo_evt resource=pio14
    -- ufbr: port=laser_pwm(0) resource=pio17
    -- ufbr: port=laser_pwm(1) resource=pio18
    -- ufbr: port=tec_ph resource=pio19
    -- ufbr: port=tec_en resource=pio20
    -- ufbr: port=led_med resource=pio21
    -- ufbr: port=bomba resource=pio26
    -- ufbr: port=valvula_in resource=pio27
    -- ufbr: port=valvula_out resource=pio28
    port (
        clk          : in  std_logic;                    -- reloj de 12 MHz de la placa
        btn          : in  std_logic_vector(1 downto 0); -- btn(0): parada de emergencia (apaga láser y Peltier)
        led          : out std_logic_vector(1 downto 0); -- led(0): vivo, led(1): adquiriendo
        uart_txd_in  : in  std_logic;                    -- UART desde el PC
        uart_rxd_out : out std_logic;                    -- UART hacia el PC
        -- sensor de línea y ADC
        ccd_fm, ccd_sh, ccd_icg : out std_logic;
        adc_cnv, adc_sck : out std_logic;
        adc_sdo      : in  std_logic;
        -- ADS1220 (termistores)
        ads_cs_n, ads_sclk, ads_din : out std_logic;
        ads_dout, ads_drdy_n : in std_logic;
        -- I2C (MS5837 y BME280), con pull-ups de 4,7 kΩ en la protoboard
        i2c_scl, i2c_sda : inout std_logic;
        -- actuadores
        laser_pwm    : out std_logic_vector(1 downto 0); -- entrada de habilitación de los dos drivers del láser
        tec_ph, tec_en : out std_logic;                  -- DRV8874: dirección y PWM
        led_med      : out std_logic;                    -- LED ámbar de medida
        bomba, valvula_in, valvula_out : out std_logic;  -- por el ULN2003
        -- piezoeléctricos: salida del comparador de ventana (activa en alto)
        piezo_evt    : in  std_logic
    );
end entity;


library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- =====================================================================================================
-- UART 8N1
-- =====================================================================================================
entity uart_tx is
    generic (CLKS_PER_BIT : positive := 12);
    port (
        clk   : in  std_logic;
        start : in  std_logic;
        data  : in  std_logic_vector(7 downto 0);
        busy  : out std_logic;
        tx    : out std_logic
    );
end entity;

architecture rtl of uart_tx is
    signal sh    : std_logic_vector(9 downto 0) := (others => '1');
    signal cnt   : integer range 0 to CLKS_PER_BIT - 1 := 0;
    signal nbits : integer range 0 to 10 := 0;
begin
    tx   <= sh(0);
    busy <= '1' when nbits /= 0 else '0';
    process (clk)
    begin
        if rising_edge(clk) then
            if nbits = 0 then
                if start = '1' then
                    sh    <= '1' & data & '0';
                    nbits <= 10;
                    cnt   <= 0;
                end if;
            elsif cnt = CLKS_PER_BIT - 1 then
                cnt   <= 0;
                sh    <= '1' & sh(9 downto 1);
                nbits <= nbits - 1;
            else
                cnt <= cnt + 1;
            end if;
        end if;
    end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity uart_rx is
    generic (CLKS_PER_BIT : positive := 12);
    port (
        clk   : in  std_logic;
        rx    : in  std_logic;
        valid : out std_logic;
        data  : out std_logic_vector(7 downto 0)
    );
end entity;

architecture rtl of uart_rx is
    signal r1, r2 : std_logic := '1';
    signal cnt    : integer range 0 to CLKS_PER_BIT * 2 := 0;
    signal bitn   : integer range 0 to 9 := 0;
    signal busy   : std_logic := '0';
    signal sh     : std_logic_vector(7 downto 0) := (others => '0');
begin
    data <= sh;
    process (clk)
    begin
        if rising_edge(clk) then
            r1    <= rx;
            r2    <= r1;
            valid <= '0';
            if busy = '0' then
                if r2 = '0' then              -- bit de arranque: muestrear a mitad de cada bit
                    busy <= '1';
                    cnt  <= CLKS_PER_BIT / 2;
                    bitn <= 0;
                end if;
            elsif cnt = CLKS_PER_BIT - 1 then
                cnt <= 0;
                if bitn = 0 then
                    if r2 /= '0' then busy <= '0'; end if;  -- falso arranque
                    bitn <= 1;
                elsif bitn <= 8 then
                    sh   <= r2 & sh(7 downto 1);
                    bitn <= bitn + 1;
                else
                    busy <= '0';
                    if r2 = '1' then valid <= '1'; end if;  -- bit de parada correcto
                end if;
            else
                cnt <= cnt + 1;
            end if;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- TCD1304 + AD7980 + suma de N lecturas en BRAM
-- =====================================================================================================
-- fM = clk/12 = 1 MHz; un píxel cada 4 fM = 48 relojes. En cada píxel: CNV alto 9 relojes (750 ns)
-- y 16 bits del AD7980 con SCK = clk/2. La BRAM guarda Σ por píxel (24 bits: hasta 256 lecturas).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tcd1304_acq is
    generic (NPIX : positive := 3694);
    port (
        clk      : in  std_logic;
        start    : in  std_logic;                      -- pulso: adquirir «frames» lecturas
        frames   : in  unsigned(7 downto 0);           -- 1–255
        t_int    : in  unsigned(15 downto 0);          -- periodo del obturador (SH) en µs; 0 = una lectura por trama
        busy     : out std_logic;
        -- sensor
        fm, sh, icg : out std_logic;
        -- ADC
        adc_cnv, adc_sck : out std_logic;
        adc_sdo  : in  std_logic;
        -- lectura de la suma
        rd_addr  : in  unsigned(11 downto 0);
        rd_data  : out unsigned(23 downto 0)
    );
end entity;

architecture rtl of tcd1304_acq is
    type ram_t is array (0 to 4095) of unsigned(23 downto 0);
    signal ram : ram_t;
    signal ram_q, ram_q2 : unsigned(23 downto 0) := (others => '0');
    signal ram_we : std_logic := '0';
    signal ram_wa, ram_ra : unsigned(11 downto 0) := (others => '0');
    signal ram_d : unsigned(23 downto 0) := (others => '0');

    signal div    : integer range 0 to 11 := 0;     -- fM
    signal fm_r   : std_logic := '0';
    signal us_cnt : integer range 0 to 11 := 0;     -- tic de 1 µs
    signal tick_us : std_logic := '0';

    type st_t is (IDLE, ICG_LOW, SH_HIGH, SH_LOW, PIXELS, NEXT_FRAME);
    signal st      : st_t := IDLE;
    signal t       : integer range 0 to 65535 := 0;  -- µs en el estado
    signal pix     : integer range 0 to 4095 := 0;
    signal phase   : integer range 0 to 47 := 0;     -- reloj dentro del píxel
    signal frame_n : unsigned(7 downto 0) := (others => '0');
    signal first   : std_logic := '1';
    signal sh_r, icg_r, cnv_r, sck_r : std_logic := '0';
    signal shift   : std_logic_vector(15 downto 0) := (others => '0');
    signal shint   : integer range 0 to 65535 := 0;
begin
    fm <= fm_r; sh <= sh_r; icg <= not icg_r;  -- ICG es activo en bajo en el TCD1304
    adc_cnv <= cnv_r; adc_sck <= sck_r;
    busy <= '0' when st = IDLE else '1';
    rd_data <= ram_q2;

    -- BRAM de doble puerto: escritura (suma) y lectura (acumulador / PC).
    process (clk)
    begin
        if rising_edge(clk) then
            if ram_we = '1' then ram(to_integer(ram_wa)) <= ram_d; end if;
            ram_q <= ram(to_integer(ram_ra));
        end if;
    end process;
    ram_ra <= to_unsigned(pix, 12) when st = PIXELS else rd_addr;
    ram_q2 <= ram_q;

    process (clk)
    begin
        if rising_edge(clk) then
            -- fM = 1 MHz y tic de 1 µs
            if div = 5 then fm_r <= not fm_r; end if;
            if div = 11 then div <= 0; else div <= div + 1; end if;
            tick_us <= '0';
            if us_cnt = 11 then us_cnt <= 0; tick_us <= '1'; else us_cnt <= us_cnt + 1; end if;
            ram_we <= '0';

            -- Obturador electrónico: SH periódico mientras se leen los píxeles (t_int > 0).
            if st = PIXELS and t_int /= 0 and tick_us = '1' then
                if shint >= to_integer(t_int) - 1 then shint <= 0; else shint <= shint + 1; end if;
                if shint < 2 then sh_r <= '1'; else sh_r <= '0'; end if;
            end if;

            case st is
                when IDLE =>
                    sh_r <= '0'; icg_r <= '0'; cnv_r <= '0'; sck_r <= '0';
                    if start = '1' then
                        frame_n <= (others => '0');
                        first   <= '1';
                        t <= 0;
                        st <= ICG_LOW;
                    end if;
                when ICG_LOW =>                      -- ICG activo (bajo en el sensor) 1 µs antes de SH
                    icg_r <= '1';
                    if tick_us = '1' then st <= SH_HIGH; t <= 0; end if;
                when SH_HIGH =>                      -- SH alto 2 µs: transfiere la carga
                    sh_r <= '1';
                    if tick_us = '1' then
                        if t = 1 then st <= SH_LOW; t <= 0; else t <= t + 1; end if;
                    end if;
                when SH_LOW =>                       -- 5 µs con ICG activo tras bajar SH
                    sh_r <= '0';
                    if tick_us = '1' then
                        if t = 4 then st <= PIXELS; icg_r <= '0'; pix <= 0; phase <= 0; shint <= 0; else t <= t + 1; end if;
                    end if;
                when PIXELS =>
                    -- 48 relojes por píxel: CNV (0–8), espera, 16 bits (12–43), suma (44–46)
                    if phase = 0 then cnv_r <= '1'; elsif phase = 9 then cnv_r <= '0'; end if;
                    if phase >= 12 and phase < 44 then
                        sck_r <= not sck_r;
                        if sck_r = '0' then shift <= shift(14 downto 0) & adc_sdo; end if;  -- se lee en la subida de SCK (el AD7980 cambia SDO en la bajada)
                    else
                        sck_r <= '0';
                    end if;
                    if phase = 45 then
                        ram_wa <= to_unsigned(pix, 12);
                        if first = '1' then
                            ram_d <= resize(unsigned(shift), 24);
                        else
                            ram_d <= ram_q + resize(unsigned(shift), 24);
                        end if;
                        ram_we <= '1';
                    end if;
                    if phase = 47 then
                        phase <= 0;
                        if pix = NPIX - 1 then st <= NEXT_FRAME; else pix <= pix + 1; end if;
                    else
                        phase <= phase + 1;
                    end if;
                when NEXT_FRAME =>
                    first <= '0';
                    if frame_n + 1 >= frames then
                        st <= IDLE;
                    else
                        frame_n <= frame_n + 1;
                        st <= ICG_LOW;
                    end if;
            end case;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- ADS1220: alterna AIN0–AIN1 (termistor interior) y AIN2–AIN3 (exterior); SPI modo 1, SCLK = 1 MHz
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity ads1220_reader is
    port (
        clk   : in  std_logic;
        cs_n, sclk, din : out std_logic;
        dout  : in  std_logic;
        drdy_n : in std_logic;
        code_in, code_out : out signed(23 downto 0);
        new_in, new_out   : out std_logic            -- pulso al llegar cada lectura
    );
end entity;

architecture rtl of ads1220_reader is
    -- Tramas: RESET; WREG reg1..3 (20 SPS, modo normal, ref. externa ratiométrica REFP0/REFN0).
    -- En cada conversión: WREG reg0 (MUX, ganancia 1, PGA desactivado), START, esperar DRDY, 24 bits.
    type st_t is (POWERUP, SEND, WAIT_DRDY, READ, GAP);
    signal st    : st_t := POWERUP;
    signal cnt   : integer range 0 to 2**20 - 1 := 0;
    signal txbuf : std_logic_vector(39 downto 0) := (others => '0');
    signal nbits : integer range 0 to 40 := 0;
    signal rxbuf : std_logic_vector(23 downto 0) := (others => '0');
    signal ch    : std_logic := '0';                 -- 0 interior, 1 exterior
    signal init  : integer range 0 to 2 := 0;
    signal half  : integer range 0 to 5 := 0;
    signal sck_r, cs_r : std_logic := '0';
    signal after_send : st_t := WAIT_DRDY;
    signal din_r : std_logic := '0';
begin
    sclk <= sck_r; cs_n <= not cs_r; din <= din_r;
    process (clk)
    begin
        if rising_edge(clk) then
            new_in <= '0'; new_out <= '0';
            case st is
                when POWERUP =>                           -- 50 ms tras el arranque
                    if cnt = 600000 then
                        cnt <= 0;
                        cs_r <= '1';
                        if init = 0 then
                            txbuf <= x"06" & x"00000000"; nbits <= 8; after_send <= POWERUP; init <= 1;
                        else
                            -- WREG desde reg1, 3 registros: 0x00 (20 SPS, modo normal, conversión única), 0x40 (REFP0/REFN0), 0x00
                            txbuf <= x"46" & x"00" & x"40" & x"00" & x"00"; nbits <= 32; after_send <= GAP; init <= 2;
                        end if;
                        st <= SEND;
                    else
                        cnt <= cnt + 1;
                    end if;
                when SEND =>                              -- SCLK = clk/12: 6 relojes por semiperiodo
                    if half = 5 then
                        half <= 0;
                        if sck_r = '0' then
                            sck_r <= '1';                 -- modo 1: DIN cambia en la subida y el ADS1220 lo lee en la bajada
                            din_r <= txbuf(39);
                            txbuf <= txbuf(38 downto 0) & '0';
                        else
                            sck_r <= '0';
                            if nbits = 1 then
                                nbits <= 0;
                                if after_send /= WAIT_DRDY then cs_r <= '0'; end if;
                                st <= after_send;
                                cnt <= 0;
                            else
                                nbits <= nbits - 1;
                            end if;
                        end if;
                    else
                        half <= half + 1;
                    end if;
                when GAP =>                               -- configurar MUX y arrancar la conversión
                    if cnt = 120 then
                        cnt <= 0;
                        cs_r <= '1';
                        if ch = '0' then
                            txbuf <= x"40" & x"01" & x"08" & x"0000"; -- WREG reg0 = 0000 000 1 (AIN0–AIN1, PGA fuera) ; START
                        else
                            txbuf <= x"40" & x"51" & x"08" & x"0000"; -- AIN2–AIN3
                        end if;
                        nbits <= 24; after_send <= WAIT_DRDY;
                        st <= SEND;
                    else
                        cnt <= cnt + 1;
                    end if;
                when WAIT_DRDY =>
                    if drdy_n = '0' then
                        st <= READ; nbits <= 24; txbuf <= (others => '0'); half <= 0;
                    end if;
                when READ =>
                    if half = 5 then
                        half <= 0;
                        if sck_r = '0' then
                            sck_r <= '1';
                        else
                            sck_r <= '0';
                            rxbuf <= rxbuf(22 downto 0) & dout;   -- DOUT cambia en la subida: se lee en la bajada
                            if nbits = 1 then
                                cs_r <= '0';
                                st <= GAP; cnt <= 0;
                                if ch = '0' then
                                    code_in <= signed(rxbuf(22 downto 0) & dout); new_in <= '1';
                                else
                                    code_out <= signed(rxbuf(22 downto 0) & dout); new_out <= '1';
                                end if;
                                ch <= not ch;
                            else
                                nbits <= nbits - 1;
                            end if;
                        end if;
                    else
                        half <= half + 1;
                    end if;
            end case;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- I2C maestro de bytes (≈ 100 kHz): START, escribir un byte, leer un byte (ACK/NACK), STOP
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity i2c_byte is
    port (
        clk    : in  std_logic;
        cmd    : in  std_logic_vector(2 downto 0);   -- 001 START, 010 WRITE, 011 READ+ACK, 100 READ+NACK, 101 STOP
        go     : in  std_logic;
        wdata  : in  std_logic_vector(7 downto 0);
        rdata  : out std_logic_vector(7 downto 0);
        ack_n  : out std_logic;                      -- '1' si el esclavo no respondió
        done   : out std_logic;
        scl_o, sda_o : out std_logic;                -- '0' = tirar a masa, '1' = soltar (pull-up)
        sda_i  : in  std_logic
    );
end entity;

architecture rtl of i2c_byte is
    constant Q : integer := 29;                      -- cuarto de periodo: 12 MHz / (4·30) = 100 kHz
    signal q_cnt : integer range 0 to Q := 0;
    signal step  : integer range 0 to 40 := 0;
    signal busy  : std_logic := '0';
    signal c     : std_logic_vector(2 downto 0) := "000";
    signal sh    : std_logic_vector(7 downto 0) := (others => '0');
    signal scl_r, sda_r : std_logic := '1';
begin
    scl_o <= scl_r; sda_o <= sda_r; rdata <= sh;
    process (clk)
    begin
        if rising_edge(clk) then
            done <= '0';
            if busy = '0' then
                if go = '1' then busy <= '1'; c <= cmd; sh <= wdata; step <= 0; q_cnt <= 0; end if;
            elsif q_cnt /= Q then
                q_cnt <= q_cnt + 1;
            else
                q_cnt <= 0;
                step <= step + 1;
                case c is
                    when "001" =>                      -- START (también repetido): SDA alto, SCL alto, SDA bajo, SCL bajo
                        case step is
                            when 0 => sda_r <= '1';
                            when 1 => scl_r <= '1';
                            when 2 => sda_r <= '0';
                            when 3 => scl_r <= '0';
                            when others => busy <= '0'; done <= '1';
                        end case;
                    when "101" =>                      -- STOP
                        case step is
                            when 0 => sda_r <= '0';
                            when 1 => scl_r <= '1';
                            when 2 => sda_r <= '1';
                            when others => busy <= '0'; done <= '1';
                        end case;
                    when others =>                     -- 8 bits + ACK, 4 cuartos por bit
                        if step < 36 then
                            case step mod 4 is
                                when 0 =>
                                    if step < 32 then
                                        if c = "010" then sda_r <= sh(7); else sda_r <= '1'; end if;
                                    else                -- noveno bit: ACK
                                        if c = "010" then sda_r <= '1';
                                        elsif c = "011" then sda_r <= '0';
                                        else sda_r <= '1'; end if;
                                    end if;
                                when 1 => scl_r <= '1';
                                when 2 =>
                                    if step < 32 then
                                        sh <= sh(6 downto 0) & sda_i;
                                    else
                                        ack_n <= sda_i;
                                    end if;
                                when others => scl_r <= '0';
                            end case;
                        else
                            busy <= '0'; done <= '1';
                        end if;
                end case;
            end if;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- Secuenciador I2C: MS5837-02BA (0x76) y BME280 (0x77) en bucle, más lecturas pedidas por el PC
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity i2c_sensores is
    port (
        clk : in std_logic;
        scl_o, sda_o : out std_logic;
        sda_i : in std_logic;
        ms_d1, ms_d2 : out std_logic_vector(23 downto 0);   -- presión y temperatura crudas del MS5837
        bme_raw : out std_logic_vector(47 downto 0);        -- 0xF7–0xFC del BME280: presión y temperatura crudas
        -- petición del PC: dirección (7 bits), registro y número de bytes (1–4)
        req      : in  std_logic;
        req_addr : in  std_logic_vector(6 downto 0);
        req_reg  : in  std_logic_vector(7 downto 0);
        req_n    : in  unsigned(2 downto 0);
        req_data : out std_logic_vector(31 downto 0);
        req_done : out std_logic;
        nack_cnt : out unsigned(15 downto 0)
    );
end entity;

architecture rtl of i2c_sensores is
    signal cmd : std_logic_vector(2 downto 0) := "000";
    signal go, done, ack_n : std_logic := '0';
    signal wdata, rdata : std_logic_vector(7 downto 0) := (others => '0');
    -- Programa: cada paso es (orden, byte); los valores leídos se guardan en «acc».
    type st_t is (NEXT_OP, ISSUE, WAITD, DELAY);
    signal st : st_t := DELAY;
    signal pc : integer range 0 to 63 := 0;
    signal wait_cnt : integer range 0 to 2**21 - 1 := 0;
    signal acc : std_logic_vector(47 downto 0) := (others => '0');
    signal job : integer range 0 to 4 := 0;     -- 0 MS D1, 1 MS D2, 2 BME init, 3 BME lectura, 4 petición PC
    signal pend_req : std_logic := '0';
    signal nacks : unsigned(15 downto 0) := (others => '0');
    signal nread : integer range 0 to 6 := 0;
    signal want  : integer range 0 to 6 := 0;
    signal bme_ok : std_logic := '0';
begin
    nack_cnt <= nacks;
    u_i2c : entity work.i2c_byte port map (clk => clk, cmd => cmd, go => go, wdata => wdata, rdata => rdata, ack_n => ack_n,
                                           done => done, scl_o => scl_o, sda_o => sda_o, sda_i => sda_i);
    process (clk)
        -- Pasos de cada trabajo: devuelve (orden, byte) o «fin» con orden 000.
        procedure paso(j : integer; p : integer; signal o : out std_logic_vector(2 downto 0); signal b : out std_logic_vector(7 downto 0)) is
        begin
            o <= "000"; b <= x"00";
            case j is
                when 0 | 1 =>   -- MS5837: orden de conversión, 10 ms, leer ADC (3 bytes)
                    case p is
                        when 0 => o <= "001";
                        when 1 => o <= "010"; b <= x"EC";
                        when 2 => o <= "010"; if j = 0 then b <= x"48"; else b <= x"58"; end if;
                        when 3 => o <= "101";
                        when 4 => o <= "111";                       -- espera de 10 ms
                        when 5 => o <= "001";
                        when 6 => o <= "010"; b <= x"EC";
                        when 7 => o <= "010"; b <= x"00";
                        when 8 => o <= "001";
                        when 9 => o <= "010"; b <= x"ED";
                        when 10 => o <= "011";
                        when 11 => o <= "011";
                        when 12 => o <= "100";
                        when 13 => o <= "101";
                        when others => null;
                    end case;
                when 2 =>       -- BME280: ctrl_meas = 0x27 (normal, ×1, ×1)
                    case p is
                        when 0 => o <= "001";
                        when 1 => o <= "010"; b <= x"EE";
                        when 2 => o <= "010"; b <= x"F4";
                        when 3 => o <= "010"; b <= x"27";
                        when 4 => o <= "101";
                        when others => null;
                    end case;
                when 3 =>       -- BME280: 6 bytes desde 0xF7
                    case p is
                        when 0 => o <= "001";
                        when 1 => o <= "010"; b <= x"EE";
                        when 2 => o <= "010"; b <= x"F7";
                        when 3 => o <= "001";
                        when 4 => o <= "010"; b <= x"EF";
                        when 5 | 6 | 7 | 8 | 9 => o <= "011";
                        when 10 => o <= "100";
                        when 11 => o <= "101";
                        when others => null;
                    end case;
                when others =>  -- petición del PC
                    case p is
                        when 0 => o <= "001";
                        when 1 => o <= "010"; b <= req_addr & '0';
                        when 2 => o <= "010"; b <= req_reg;
                        when 3 => o <= "001";
                        when 4 => o <= "010"; b <= req_addr & '1';
                        when 5 | 6 | 7 | 8 => o <= "011";            -- el último se cambia a NACK abajo
                        when 9 => o <= "101";
                        when others => null;
                    end case;
            end case;
        end procedure;
        variable o : std_logic_vector(2 downto 0);
    begin
        if rising_edge(clk) then
            go <= '0'; req_done <= '0';
            if req = '1' then pend_req <= '1'; end if;
            case st is
                when DELAY =>
                    if wait_cnt = 0 then st <= NEXT_OP; else wait_cnt <= wait_cnt - 1; end if;
                when NEXT_OP =>
                    paso(job, pc, cmd, wdata);
                    st <= ISSUE;
                when ISSUE =>
                    o := cmd;
                    -- En la petición del PC: tras «want» lecturas, la última con NACK y luego STOP.
                    if job = 4 and pc >= 5 and pc <= 8 then
                        if pc - 5 >= want then
                            pc <= 9; st <= NEXT_OP;
                        elsif pc - 5 = want - 1 then
                            cmd <= "100"; go <= '1'; st <= WAITD;
                        else
                            go <= '1'; st <= WAITD;
                        end if;
                    elsif o = "000" then          -- fin del trabajo: guardar y pasar al siguiente
                        case job is
                            when 0 => ms_d1 <= acc(23 downto 0);
                            when 1 => ms_d2 <= acc(23 downto 0);
                            when 2 => bme_ok <= '1';
                            when 3 => bme_raw <= acc;
                            when others => req_data <= acc(31 downto 0); req_done <= '1'; pend_req <= '0';
                        end case;
                        pc <= 0; acc <= (others => '0');
                        if pend_req = '1' and job /= 4 then
                            job <= 4; want <= to_integer(req_n);
                        elsif job = 0 then job <= 1;
                        elsif job = 1 then
                            if bme_ok = '1' then job <= 3; else job <= 2; end if;
                        else job <= 0;
                        end if;
                        wait_cnt <= 1200; st <= DELAY;
                    elsif o = "111" then
                        wait_cnt <= 120000; pc <= pc + 1; st <= DELAY;   -- 10 ms
                    else
                        go <= '1'; st <= WAITD;
                    end if;
                when WAITD =>
                    if done = '1' then
                        if cmd = "011" or cmd = "100" then acc <= acc(39 downto 0) & rdata; end if;
                        if cmd = "010" and ack_n = '1' then nacks <= nacks + 1; end if;
                        pc <= pc + 1; st <= NEXT_OP;
                    end if;
            end case;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- PID en coma fija + PWM. err = consigna − código (códigos del ADS1220); salida en cuentas de PWM.
-- u = (kp·err + Σ ki·err) / 2^16, con la integral limitada para no saturarse (anti-windup).
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity pid_pwm is
    generic (PWM_BITS : positive := 12);
    port (
        clk      : in  std_logic;
        enable   : in  std_logic;
        sample   : in  std_logic;                      -- pulso: nueva lectura
        meas     : in  signed(23 downto 0);
        setpoint : in  signed(23 downto 0);
        kp, ki   : in  signed(15 downto 0);
        out_min, out_max : in signed(15 downto 0);     -- en cuentas de PWM (con signo: la Peltier puede invertir)
        duty     : out signed(15 downto 0);
        pwm      : out std_logic;                      -- |duty|
        dir      : out std_logic                       -- '1' si duty < 0
    );
end entity;

architecture rtl of pid_pwm is
    signal integ : signed(47 downto 0) := (others => '0');
    signal u     : signed(15 downto 0) := (others => '0');
    signal cnt   : unsigned(PWM_BITS - 1 downto 0) := (others => '0');
    signal mag   : unsigned(15 downto 0) := (others => '0');
    signal stage : integer range 0 to 2 := 0;
    signal err   : signed(24 downto 0) := (others => '0');
    signal p_t, i_t : signed(40 downto 0) := (others => '0');
begin
    duty <= u;
    dir  <= u(15);
    process (clk)
        variable sum : signed(47 downto 0);
        variable lim_hi, lim_lo : signed(47 downto 0);
        variable ni : signed(47 downto 0);
    begin
        if rising_edge(clk) then
            cnt <= cnt + 1;
            if mag > resize(cnt, 16) then pwm <= '1'; else pwm <= '0'; end if;
            if enable = '0' then
                integ <= (others => '0'); u <= (others => '0'); mag <= (others => '0'); stage <= 0;
            else
                case stage is
                    when 0 =>
                        if sample = '1' then
                            err <= resize(setpoint, 25) - resize(meas, 25);
                            stage <= 1;
                        end if;
                    when 1 =>
                        p_t <= resize(err * kp, 41);
                        i_t <= resize(err * ki, 41);
                        stage <= 2;
                    when 2 =>
                        lim_hi := shift_left(resize(out_max, 48), 16);
                        lim_lo := shift_left(resize(out_min, 48), 16);
                        ni := integ + resize(i_t, 48);
                        if ni > lim_hi then ni := lim_hi; elsif ni < lim_lo then ni := lim_lo; end if;
                        integ <= ni;
                        sum := ni + resize(p_t, 48);
                        if sum > lim_hi then sum := lim_hi; elsif sum < lim_lo then sum := lim_lo; end if;
                        u <= resize(shift_right(sum, 16), 16);
                        if sum(47) = '1' then
                            mag <= unsigned(resize(-shift_right(sum, 16), 16));
                        else
                            mag <= unsigned(resize(shift_right(sum, 16), 16));
                        end if;
                        stage <= 0;
                end case;
            end if;
        end if;
    end process;
end architecture;

-- =====================================================================================================
-- Arquitectura de la entidad superior (declarada al principio del archivo)
-- =====================================================================================================
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

architecture rtl of ortmk_ultra is
    constant NPIX : integer := 3694;
    type regs_t is array (0 to 31) of std_logic_vector(31 downto 0);
    signal regs : regs_t := (
        2 => x"00000010",            -- 16 lecturas por adquisición
        others => (others => '0'));
    -- UART
    signal rx_valid, tx_start, tx_busy : std_logic := '0';
    signal rx_data, tx_data : std_logic_vector(7 downto 0) := (others => '0');
    type frame_t is array (0 to 6) of std_logic_vector(7 downto 0);
    signal fr : frame_t := (others => (others => '0'));
    signal fr_n : integer range 0 to 7 := 0;
    signal rx_timeout : integer range 0 to 2**16 - 1 := 0;
    type tx_st_t is (T_IDLE, T_REG, T_FRAME_HDR, T_FRAME, T_WAIT);
    signal tx_st : tx_st_t := T_IDLE;
    signal tx_buf : std_logic_vector(47 downto 0) := (others => '0');
    signal tx_left : integer range 0 to 6 := 0;
    signal pix_rd : integer range 0 to 4095 := 0;
    signal byte_k : integer range 0 to 3 := 0;
    signal pix_word : unsigned(23 downto 0) := (others => '0');
    signal rd_wait : integer range 0 to 3 := 0;
    -- adquisición
    signal acq_start, acq_busy : std_logic := '0';
    signal acq_rd_addr : unsigned(11 downto 0) := (others => '0');
    signal acq_rd_data : unsigned(23 downto 0);
    -- temperatura y control
    signal code_in, code_out : signed(23 downto 0) := (others => '0');
    signal new_in, new_out : std_logic := '0';
    signal duty_l, duty_t : signed(15 downto 0);
    signal pwm_l, pwm_t, dir_t : std_logic;
    signal en_l, en_t : std_logic;
    -- I2C
    signal scl_o, sda_o : std_logic;
    signal ms_d1, ms_d2 : std_logic_vector(23 downto 0) := (others => '0');
    signal bme_raw : std_logic_vector(47 downto 0) := (others => '0');
    signal i2c_req, i2c_req_done : std_logic := '0';
    signal i2c_req_data : std_logic_vector(31 downto 0);
    signal i2c_nacks : unsigned(15 downto 0);
    -- piezos y reloj de milisegundos
    signal ms_div : integer range 0 to 11999 := 0;
    signal ms_cnt : unsigned(31 downto 0) := (others => '0');
    signal pz1, pz2, pz3 : std_logic := '0';
    signal pz_count : unsigned(31 downto 0) := (others => '0');
    signal pz_last  : unsigned(31 downto 0) := (others => '0');
    signal alive : unsigned(23 downto 0) := (others => '0');
    signal stop_all : std_logic;
    signal zero16, tec_min : signed(15 downto 0);
begin
    -- ---- UART ----
    u_rx : entity work.uart_rx generic map (CLKS_PER_BIT => 12) port map (clk => clk, rx => uart_txd_in, valid => rx_valid, data => rx_data);
    u_tx : entity work.uart_tx generic map (CLKS_PER_BIT => 12) port map (clk => clk, start => tx_start, data => tx_data, busy => tx_busy, tx => uart_rxd_out);

    -- ---- adquisición ----
    u_acq : entity work.tcd1304_acq generic map (NPIX => NPIX)
        port map (clk => clk, start => acq_start, frames => unsigned(regs(2)(7 downto 0)), t_int => unsigned(regs(3)(15 downto 0)),
                  busy => acq_busy, fm => ccd_fm, sh => ccd_sh, icg => ccd_icg, adc_cnv => adc_cnv, adc_sck => adc_sck,
                  adc_sdo => adc_sdo, rd_addr => acq_rd_addr, rd_data => acq_rd_data);

    -- ---- temperatura ----
    u_ads : entity work.ads1220_reader port map (clk => clk, cs_n => ads_cs_n, sclk => ads_sclk, din => ads_din, dout => ads_dout,
                                                 drdy_n => ads_drdy_n, code_in => code_in, code_out => code_out, new_in => new_in, new_out => new_out);
    stop_all <= btn(0);
    zero16 <= (others => '0');
    tec_min <= -signed(regs(23)(15 downto 0));
    en_l <= regs(1)(4) and not stop_all;
    en_t <= regs(1)(5) and not stop_all;
    -- Láser: solo calienta (salida 0…máx).
    u_pid_l : entity work.pid_pwm generic map (PWM_BITS => 12)
        port map (clk => clk, enable => en_l, sample => new_in, meas => code_in, setpoint => signed(regs(16)(23 downto 0)),
                  kp => signed(regs(17)(15 downto 0)), ki => signed(regs(18)(15 downto 0)),
                  out_min => zero16, out_max => signed(regs(19)(15 downto 0)), duty => duty_l, pwm => pwm_l, dir => open);
    -- Peltier: enfría o calienta (±máx); con el NTC, el código crece al enfriarse: el signo de las ganancias lo pone el PC.
    u_pid_t : entity work.pid_pwm generic map (PWM_BITS => 10)
        port map (clk => clk, enable => en_t, sample => new_out, meas => code_out, setpoint => signed(regs(20)(23 downto 0)),
                  kp => signed(regs(21)(15 downto 0)), ki => signed(regs(22)(15 downto 0)),
                  out_min => tec_min, out_max => signed(regs(23)(15 downto 0)), duty => duty_t, pwm => pwm_t, dir => dir_t);
    laser_pwm <= pwm_l & pwm_l;
    tec_en <= pwm_t;
    tec_ph <= dir_t;
    led_med <= regs(1)(0);
    bomba <= regs(1)(1);
    valvula_in <= regs(1)(2);
    valvula_out <= regs(1)(3);

    -- ---- I2C ----
    u_i2c : entity work.i2c_sensores port map (clk => clk, scl_o => scl_o, sda_o => sda_o, sda_i => i2c_sda, ms_d1 => ms_d1, ms_d2 => ms_d2,
                                               bme_raw => bme_raw, req => i2c_req, req_addr => regs(12)(22 downto 16),
                                               req_reg => regs(12)(15 downto 8), req_n => unsigned(regs(12)(2 downto 0)),
                                               req_data => i2c_req_data, req_done => i2c_req_done, nack_cnt => i2c_nacks);
    i2c_scl <= '0' when scl_o = '0' else 'Z';
    i2c_sda <= '0' when sda_o = '0' else 'Z';

    -- ---- piezos, milisegundos y LED de vida ----
    process (clk)
    begin
        if rising_edge(clk) then
            if ms_div = 11999 then ms_div <= 0; ms_cnt <= ms_cnt + 1; else ms_div <= ms_div + 1; end if;
            pz1 <= piezo_evt; pz2 <= pz1; pz3 <= pz2;
            if pz2 = '1' and pz3 = '0' then pz_count <= pz_count + 1; pz_last <= ms_cnt; end if;
            alive <= alive + 1;
        end if;
    end process;
    led(0) <= alive(23);
    led(1) <= acq_busy;

    -- ---- registros y protocolo ----
    process (clk)
        variable addr : integer range 0 to 255;
        variable rv : std_logic_vector(31 downto 0);
    begin
        if rising_edge(clk) then
            acq_start <= '0'; tx_start <= '0'; i2c_req <= '0';
            -- registros de solo lectura
            regs(0)  <= x"4F52" & x"5533";             -- «ORU3»: O_RTMk ultra, versión 3
            regs(4)  <= x"0000000" & "000" & acq_busy;
            regs(5)  <= std_logic_vector(resize(code_in, 32));
            regs(6)  <= std_logic_vector(resize(code_out, 32));
            regs(7)  <= std_logic_vector(resize(duty_l, 32));
            regs(8)  <= std_logic_vector(resize(duty_t, 32));
            regs(9)  <= x"00" & ms_d1;
            regs(10) <= x"00" & ms_d2;
            regs(11) <= bme_raw(47 downto 16);
            if i2c_req_done = '1' then regs(13) <= i2c_req_data; end if;
            regs(14) <= std_logic_vector(pz_count);
            regs(15) <= std_logic_vector(pz_last);
            regs(24) <= std_logic_vector(ms_cnt);
            regs(25) <= x"0000" & bme_raw(15 downto 0);
            regs(26) <= x"0000" & std_logic_vector(i2c_nacks);

            -- recepción de tramas de 7 bytes (A5 cmd dir d3 d2 d1 d0), con tiempo límite
            if rx_valid = '1' then
                rx_timeout <= 0;
                if fr_n = 0 and rx_data /= x"A5" then
                    null;
                else
                    fr(fr_n) <= rx_data;
                    if fr_n = 6 then fr_n <= 0; else fr_n <= fr_n + 1; end if;
                end if;
            elsif fr_n /= 0 then
                if rx_timeout = 2**16 - 1 then fr_n <= 0; else rx_timeout <= rx_timeout + 1; end if;
            end if;

            if rx_valid = '1' and fr_n = 6 and tx_st = T_IDLE then
                addr := to_integer(unsigned(fr(2)));
                if fr(1) = x"57" and addr < 32 then          -- «W»
                    if addr = 1 or addr = 2 or addr = 3 or addr = 12 or (addr >= 16 and addr <= 23) then
                        regs(addr) <= fr(3) & fr(4) & fr(5) & rx_data;
                    end if;
                    if addr = 1 and rx_data(6) = '1' then acq_start <= '1'; end if;    -- bit 6: adquirir
                    if addr = 12 then i2c_req <= '1'; end if;
                    tx_buf <= x"5A" & fr(2) & x"00000000"; tx_left <= 6; tx_st <= T_REG;  -- eco
                elsif fr(1) = x"52" and addr < 32 then       -- «R»
                    rv := regs(addr);
                    tx_buf <= x"5A" & fr(2) & rv; tx_left <= 6; tx_st <= T_REG;
                elsif fr(1) = x"46" then                     -- «F»: volcar la suma
                    pix_rd <= 0; tx_st <= T_FRAME_HDR;
                end if;
            end if;

            case tx_st is
                when T_IDLE => null;
                when T_REG =>
                    if tx_busy = '0' and tx_start = '0' then
                        if tx_left = 0 then
                            tx_st <= T_IDLE;
                        else
                            tx_data <= tx_buf(47 downto 40); tx_start <= '1';
                            tx_buf <= tx_buf(39 downto 0) & x"00"; tx_left <= tx_left - 1;
                        end if;
                    end if;
                when T_FRAME_HDR =>
                    if tx_busy = '0' and tx_start = '0' then
                        tx_data <= x"5B"; tx_start <= '1';
                        acq_rd_addr <= to_unsigned(0, 12); rd_wait <= 3; tx_st <= T_WAIT;
                    end if;
                when T_WAIT =>                               -- latencia de la BRAM
                    if rd_wait = 0 then pix_word <= acq_rd_data; byte_k <= 0; tx_st <= T_FRAME; else rd_wait <= rd_wait - 1; end if;
                when T_FRAME =>
                    if tx_busy = '0' and tx_start = '0' then
                        case byte_k is
                            when 0 => tx_data <= std_logic_vector(pix_word(23 downto 16));
                            when 1 => tx_data <= std_logic_vector(pix_word(15 downto 8));
                            when others => tx_data <= std_logic_vector(pix_word(7 downto 0));
                        end case;
                        tx_start <= '1';
                        if byte_k = 2 then
                            if pix_rd = NPIX - 1 then
                                tx_st <= T_IDLE;
                            else
                                pix_rd <= pix_rd + 1;
                                acq_rd_addr <= to_unsigned(pix_rd + 1, 12); rd_wait <= 3; tx_st <= T_WAIT;
                            end if;
                        else
                            byte_k <= byte_k + 1;
                        end if;
                    end if;
            end case;
        end if;
    end process;
end architecture;
