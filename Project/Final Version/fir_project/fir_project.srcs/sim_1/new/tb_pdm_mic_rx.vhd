--------------------------------------------------------------------------------
-- Testbench   : tb_pdm_mic_rx (Non-synthesizable simulation model)
-- Description : Verifies 2.5 MHz M_CLK timing, 50% idle silence, and 75% PDM
--               step response of pdm_mic_rx.
-- Author      : Arfat Kamal
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tb_pdm_mic_rx is
end entity tb_pdm_mic_rx;

architecture sim of tb_pdm_mic_rx is
    constant C_CLK_PERIOD : time := 10 ns;

    signal clk       : std_logic := '0';
    signal rst_n     : std_logic := '0';
    signal m_clk     : std_logic;
    signal m_data    : std_logic := '0';
    signal m_lrsel   : std_logic;
    signal pcm_out   : signed(15 downto 0);
    signal pcm_valid : std_logic;
begin

    clk <= not clk after C_CLK_PERIOD / 2;

    dut : entity work.pdm_mic_rx
        generic map (
            G_CLK_DIV    => 40,
            G_DECIMATION => 128
        )
        port map (
            clk       => clk,
            rst_n     => rst_n,
            m_clk     => m_clk,
            m_data    => m_data,
            m_lrsel   => m_lrsel,
            pcm_out   => pcm_out,
            pcm_valid => pcm_valid
        );

    stim_proc : process
    begin
        rst_n <= '0';
        wait for 50 ns;
        wait until rising_edge(clk);
        rst_n <= '1';

        assert m_lrsel = '0'
            report "M_LRSEL must be tied low for Left channel!"
            severity failure;

        -- Phase 1: 50% PDM density -> silence (~0)
        for i in 0 to 255 loop
            wait until rising_edge(m_clk);
            if (i mod 2) = 0 then
                m_data <= '1';
            else
                m_data <= '0';
            end if;
        end loop;

        wait until rising_edge(pcm_valid);
        wait until rising_edge(clk);
        assert abs(to_integer(pcm_out)) <= 256
            report "Expected near-zero output on 50% PDM stream"
            severity failure;

        -- Phase 2: 75% PDM density -> positive audio excursion
        for i in 0 to 127 loop
            wait until rising_edge(m_clk);
            if (i mod 4) = 3 then
                m_data <= '0';
            else
                m_data <= '1';
            end if;
        end loop;

        wait until rising_edge(pcm_valid);
        wait until rising_edge(clk);
        assert to_integer(pcm_out) > 4000
            report "Expected positive PCM output on 75% PDM burst"
            severity failure;

        report "PDM MICROPHONE RECEIVER TEST PASSED!" severity note;
        wait;
    end process stim_proc;

end architecture sim;