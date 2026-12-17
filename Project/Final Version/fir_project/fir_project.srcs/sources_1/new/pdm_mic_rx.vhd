--------------------------------------------------------------------------------
-- Module      : pdm_mic_rx
-- Description : Synthesizable PDM-to-PCM receiver and DC-offset blocker for the
--               Nexys A7-100T on-board ADMP421 MEMS microphone.
--               Generates 2.5 MHz M_CLK from 100 MHz clk, decimates by 128
--               (19.53 kHz PCM output), and removes static DC bias.
-- Author      : Arfat Kamal
--------------------------------------------------------------------------------
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity pdm_mic_rx is
    generic (
        G_CLK_DIV    : positive := 40;  -- 100 MHz / 40 = 2.5 MHz M_CLK (must be even)
        G_DECIMATION : positive := 128  -- 2.5 MHz / 128 = 19.53125 kHz PCM rate
    );
    port (
        clk       : in  std_logic;                      -- 100 MHz system clock
        rst_n     : in  std_logic;                      -- Synchronous active-low reset
        m_clk     : out std_logic;                      -- PDM clock to microphone (pin J5)
        m_data    : in  std_logic;                      -- 1-bit PDM data from mic (pin H5)
        m_lrsel   : out std_logic;                      -- Channel select: '0' = Left (pin F5)
        pcm_out   : out signed(15 downto 0);            -- DC-blocked 16-bit signed audio
        pcm_valid : out std_logic                       -- 1-cycle strobe at 19.53 kHz
    );
end entity pdm_mic_rx;

architecture rtl of pdm_mic_rx is
    constant C_HALF_DIV : natural := G_CLK_DIV / 2;

    signal div_cnt      : natural range 0 to G_CLK_DIV - 1 := 0;
    signal m_clk_reg    : std_logic := '0';
    signal bit_cnt      : natural range 0 to G_DECIMATION - 1 := 0;
    signal ones_acc     : unsigned(7 downto 0) := (others => '0');

    -- Two-stage synchronizer for asynchronous external M_DATA pin
    signal m_data_sync1 : std_logic := '0';
    signal m_data_sync2 : std_logic := '0';

    -- Single-pole IIR DC-offset estimator
    signal dc_est       : signed(15 downto 0) := (others => '0');
begin

    m_lrsel <= '0';
    m_clk   <= m_clk_reg;

    process(clk)
        variable v_ones_total : integer range 0 to G_DECIMATION;
        variable v_centered   : signed(15 downto 0);
        variable v_ac_sample  : signed(16 downto 0);
        variable v_sat_sample : signed(15 downto 0);
    begin
        if rising_edge(clk) then
            if rst_n = '0' then
                div_cnt      <= 0;
                m_clk_reg    <= '0';
                bit_cnt      <= 0;
                ones_acc     <= (others => '0');
                m_data_sync1 <= '0';
                m_data_sync2 <= '0';
                dc_est       <= (others => '0');
                pcm_out      <= (others => '0');
                pcm_valid    <= '0';
            else
                m_data_sync1 <= m_data;
                m_data_sync2 <= m_data_sync1;
                pcm_valid    <= '0';

                if div_cnt < C_HALF_DIV - 1 then
                    div_cnt <= div_cnt + 1;
                elsif div_cnt < G_CLK_DIV - 1 then
                    m_clk_reg <= '1';
                    div_cnt   <= div_cnt + 1;
                else
                    m_clk_reg <= '0';
                    div_cnt   <= 0;

                    if m_data_sync2 = '1' then
                        v_ones_total := to_integer(ones_acc) + 1;
                    else
                        v_ones_total := to_integer(ones_acc);
                    end if;

                    if bit_cnt = G_DECIMATION - 1 then
                        v_centered  := to_signed((v_ones_total - (G_DECIMATION / 2)) * 256, 16);
                        v_ac_sample := resize(v_centered, 17) - resize(dc_est, 17);

                        if v_ac_sample > 32767 then
                            v_sat_sample := to_signed(32767, 16);
                        elsif v_ac_sample < -32768 then
                            v_sat_sample := to_signed(-32768, 16);
                        else
                            v_sat_sample := resize(v_ac_sample, 16);
                        end if;

                        pcm_out   <= v_sat_sample;
                        pcm_valid <= '1';
                        dc_est    <= dc_est + resize(shift_right(v_ac_sample, 6), 16);

                        ones_acc <= (others => '0');
                        bit_cnt  <= 0;
                    else
                        ones_acc <= to_unsigned(v_ones_total, 8);
                        bit_cnt  <= bit_cnt + 1;
                    end if;
                end if;
            end if;
        end if;
    end process;

end architecture rtl;