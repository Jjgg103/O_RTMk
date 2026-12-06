-- Banco de pruebas de ortmk_ultra (GHDL): escribe y lee registros por la UART, hace una adquisición de
-- 2 lecturas con un AD7980 simulado (valor = 1000 + píxel) y comprueba la suma de los primeros píxeles.
--   ghdl -a --std=08 ortmk_ultra.vhd tb_ortmk_ultra.vhd && ghdl -r --std=08 tb_ortmk_ultra --stop-time=200ms
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tb_ortmk_ultra is
end entity;

architecture sim of tb_ortmk_ultra is
    constant TCLK : time := 83.333 ns;   -- 12 MHz
    constant TBIT : time := 1 us;        -- 1 Mbaud
    signal clk : std_logic := '0';
    signal btn : std_logic_vector(1 downto 0) := "00";
    signal led : std_logic_vector(1 downto 0);
    signal pc_tx : std_logic := '1';
    signal pc_rx : std_logic;
    signal fm, sh, icg, cnv, sck, sdo : std_logic := '0';
    signal ads_cs_n, ads_sclk, ads_din : std_logic;
    signal scl, sda : std_logic;
    signal laser : std_logic_vector(1 downto 0);
    signal tph, ten, ledm, bomba, vin, vout : std_logic;
    signal pix_model : integer := 0;
    signal adc_word : std_logic_vector(15 downto 0) := (others => '0');
    signal done : boolean := false;
begin
    clk <= not clk after TCLK / 2 when not done else '0';
    scl <= 'H'; sda <= 'H';   -- pull-ups

    dut : entity work.ortmk_ultra port map (
        clk => clk, btn => btn, led => led, uart_txd_in => pc_tx, uart_rxd_out => pc_rx,
        ccd_fm => fm, ccd_sh => sh, ccd_icg => icg, adc_cnv => cnv, adc_sck => sck, adc_sdo => sdo,
        ads_cs_n => ads_cs_n, ads_sclk => ads_sclk, ads_din => ads_din, ads_dout => '1', ads_drdy_n => '1',
        i2c_scl => scl, i2c_sda => sda, laser_pwm => laser, tec_ph => tph, tec_en => ten, led_med => ledm,
        bomba => bomba, valvula_in => vin, valvula_out => vout, piezo_evt => '0');

    -- AD7980 simulado: en la bajada de CNV deja el MSB; cada bajada de SCK saca el siguiente bit.
    -- El píxel se cuenta con las conversiones desde el último ICG.
    adc : process
    begin
        wait until falling_edge(cnv) or falling_edge(sck) or falling_edge(icg);
        if icg = '0' and icg'event then
            pix_model <= 0;
        elsif cnv'event then
            adc_word <= std_logic_vector(to_unsigned(1000 + pix_model, 16));
            sdo <= to_unsigned(1000 + pix_model, 16)(15);
            pix_model <= pix_model + 1;
        else
            adc_word <= adc_word(14 downto 0) & '0';
            sdo <= adc_word(14);
        end if;
    end process;

    stim : process
        procedure send(b : std_logic_vector(7 downto 0)) is
        begin
            pc_tx <= '0'; wait for TBIT;
            for i in 0 to 7 loop pc_tx <= b(i); wait for TBIT; end loop;
            pc_tx <= '1'; wait for TBIT;
        end procedure;
        procedure recv(b : out std_logic_vector(7 downto 0)) is
        begin
            -- La FPGA puede empezar a responder durante nuestro bit de parada: si la línea ya está baja,
            -- el bit de arranque ya empezó (se muestrea algo tarde, pero dentro del bit).
            if pc_rx /= '0' then wait until pc_rx = '0'; end if;
            wait for TBIT / 2;
            for i in 0 to 7 loop wait for TBIT; b(i) := pc_rx; end loop;
            wait for TBIT;
        end procedure;
        procedure frame(cmd, addr : std_logic_vector(7 downto 0); d : std_logic_vector(31 downto 0)) is
        begin
            send(x"A5"); send(cmd); send(addr);
            send(d(31 downto 24)); send(d(23 downto 16)); send(d(15 downto 8)); send(d(7 downto 0));
        end procedure;
        variable b : std_logic_vector(7 downto 0);
        variable w : std_logic_vector(47 downto 0);
        variable v : unsigned(23 downto 0);
    begin
        wait for 5 us;
        -- 1) Leer el identificador (registro 0): «ORU3».
        frame(x"52", x"00", x"00000000");
        for i in 0 to 5 loop recv(b); w := w(39 downto 0) & b; end loop;
        assert w = x"5A00" & x"4F525533" report "registro 0 incorrecto" severity failure;
        report "registro 0 = ORU3: correcto";
        -- 2) Escribir y releer el número de lecturas (registro 2 = 2).
        frame(x"57", x"02", x"00000002");
        for i in 0 to 5 loop recv(b); end loop;
        frame(x"52", x"02", x"00000000");
        for i in 0 to 5 loop recv(b); w := w(39 downto 0) & b; end loop;
        assert w(31 downto 0) = x"00000002" report "registro 2 no se escribio" severity failure;
        -- 3) Adquirir (registro 1, bit 6) y esperar a que termine (2 × 3694 × 4 µs ≈ 30 ms).
        frame(x"57", x"01", x"00000040");
        for i in 0 to 5 loop recv(b); end loop;
        wait for 1 ms;
        assert led(1) = '1' report "la adquisicion no arranco" severity failure;
        wait until led(1) = '0' for 60 ms;
        assert led(1) = '0' report "la adquisicion no termino" severity failure;
        report "adquisicion de 2 lecturas terminada";
        -- 4) Volcar la suma y comprobar los tres primeros píxeles: 2 × (1000 + p).
        send(x"A5"); send(x"46"); send(x"00");
        send(x"00"); send(x"00"); send(x"00"); send(x"00");
        recv(b);
        assert b = x"5B" report "falta la cabecera 5B" severity failure;
        for p in 0 to 2 loop
            recv(b); v(23 downto 16) := unsigned(b);
            recv(b); v(15 downto 8) := unsigned(b);
            recv(b); v(7 downto 0) := unsigned(b);
            assert v = to_unsigned(2 * (1000 + p), 24)
                report "pixel " & integer'image(p) & ": suma " & integer'image(to_integer(v)) severity failure;
        end loop;
        report "suma de los pixeles 0-2 correcta (2000, 2002, 2004): PRUEBA SUPERADA";
        done <= true;
        wait;
    end process;
end architecture;
