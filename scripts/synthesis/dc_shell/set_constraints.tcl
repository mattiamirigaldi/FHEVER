# Constraints for core_v_mini_mcu (X-HEEP + Vicuna), TSMC 65nm

# SYSTEM CLOCK: default 100 MHz, override with CLK_PERIOD=<ns>
set SYSTEM_CLK_PERIOD 10
set SYSTEM_CLK_UNCERTAINTY 0

if {[info exists ::env(CLK_PERIOD)]} {
    set PERIOD $::env(CLK_PERIOD)
} else {
    set PERIOD $SYSTEM_CLK_PERIOD
}
puts "=== CLK_PERIOD = $PERIOD ns ==="

create_clock -name SYSTEM_CLK -period $PERIOD [get_ports clk_i]
set_clock_uncertainty $SYSTEM_CLK_UNCERTAINTY [get_clocks SYSTEM_CLK]

# JTAG and SPI-slave clocks: slow, asynchronous to the system clock
set JTAG_PERIOD 100
create_clock -name JTAG_CLK -period $JTAG_PERIOD [get_ports jtag_tck_i]
set SPI_SLAVE_SCK [get_ports -quiet {spi_slave_sck_i spi_slave_sck_io}]
if {[sizeof_collection $SPI_SLAVE_SCK]} {
    create_clock -name SPI_SLAVE_CLK -period $JTAG_PERIOD $SPI_SLAVE_SCK
    set_clock_groups -asynchronous -group SYSTEM_CLK -group JTAG_CLK -group SPI_SLAVE_CLK
} else {
    set_clock_groups -asynchronous -group SYSTEM_CLK -group JTAG_CLK
}

# --- IO constraints: 0 so the internal critical path is exposed ---
set INPUT_DELAY  0
set OUTPUT_DELAY 0

set CLK_PORTS [get_ports -quiet {clk_i jtag_tck_i spi_slave_sck_i spi_slave_sck_io}]
set_input_delay  $INPUT_DELAY  -clock SYSTEM_CLK [remove_from_collection [all_inputs] $CLK_PORTS]
set_output_delay $OUTPUT_DELAY -clock SYSTEM_CLK [all_outputs]

# Reset is asynchronous
set_false_path -from [get_ports rst_ni]

# I2S serial clock output is derived from clk_i (clock-as-data to an output
# port, -396 ns artefact): not a functional register-to-register path
set_false_path -to [get_ports -quiet i2s_sck_o]
