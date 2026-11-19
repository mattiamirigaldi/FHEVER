// Copyright 2022 EPFL and Politecnico di Torino.
// Solderpad Hardware License, Version 2.1, see LICENSE.md for details.
// SPDX-License-Identifier: Apache-2.0 WITH SHL-2.1
//
// File: sram_wrapper.sv
// Author: Michele Caon, Luigi Giuffrida, Vincenzo Petrolo
// Date: 10/10/2024
// Description: SRAM wrapper for TSMC 65nm SRAM macros

module sram_wrapper #(
  parameter int unsigned NumWords = 32'd1024,  // Number of Words in data array
  parameter int unsigned DataWidth = 32'd32,  // Data signal width, multiple of 8
  // DEPENDENT PARAMETERS, DO NOT OVERWRITE!
  parameter int unsigned AddrWidth = (NumWords > 32'd1) ? unsigned'($clog2(NumWords)) : 32'd1,
  localparam int unsigned DataByteWidth = DataWidth/8
) (
  input  logic                 clk_i,
  input  logic                 rst_ni,
  // input ports
  input  logic                 req_i,
  input  logic                 we_i,
  input  logic [AddrWidth-1:0] addr_i, // word address
  input  logic [DataWidth-1:0] wdata_i,
  input  logic [DataByteWidth-1:0] be_i,
  input  logic                 set_retentive_ni,
  input  logic                 pwrgate_ni,
  output logic                 pwrgate_ack_no,
  // output ports
  output logic [DataWidth-1:0] rdata_o
);

// INTERNAL SIGNALS
logic [DataWidth-1:0] bit_we;
logic [DataWidth-1:0] bist_bit_we;

// Power gating
assign pwrgate_ack_no = pwrgate_ni;

generate
  for (genvar i = 0; i < DataByteWidth; i++) begin : byte_enable
    assign bit_we[8*i+7-:8]      = {8{be_i[i]}};
    assign bist_bit_we[8*i+7-:8] = {8{1'b1}};
  end
endgenerate

 generate
  if (NumWords == 1024) begin // 4kiB
    TS1N65LPLL1024X32M8 sram_i (
			.BIST(1'b0),          // BIST disabled -> always in Normal Mode
      .AWT(1'b0),           // Asynchronous Write-Through to let output  pins  receive  the  value  from  input  pins  in  specified  time  delay  (regardless of clock) -> disabled
			.CLK(clk_i),          // clock
      .CEB(~req_i),         // chip enable active low
      .WEB(~we_i),          // write enable active low
			.A(addr_i),           // address
      .D(wdata_i),          // data to be written
      .BWEB(~bit_we),       // bit write-enable, active low
			.AM('0),              // address input for BIST
      .DM('0),              // data input for BIST
      .BWEBM(bist_bit_we),  // bit write enable for BIST
			.Q(rdata_o),          // data that is read 
			.TSEL(2'b01),         // Timing selection (set as suggested by documentation)
			.CEBM(1'b1),          // chip enable for BIST
      .WEBM(1'b1)           // write enable for BIST
    );
  end else if (NumWords == 2048) begin // 8kiB
    TS1N65LPLL2048X32M8 sram_i (
			.BIST(1'b0),          // BIST disabled -> always in Normal Mode
      .AWT(1'b0),           // Asynchronous Write-Through to let output  pins  receive  the  value  from  input  pins  in  specified  time  delay  (regardless of clock) -> disabled
			.CLK(clk_i),          // clock
      .CEB(~req_i),         // chip enable active low
      .WEB(~we_i),          // write enable active low
			.A(addr_i),           // address
      .D(wdata_i),          // data to be written
      .BWEB(~bit_we),       // bit write-enable, active low
			.AM('0),              // address input for BIST
      .DM('0),              // data input for BIST
      .BWEBM(bist_bit_we),  // bit write enable for BIST
			.Q(rdata_o),          // data that is read 
			.TSEL(2'b01),         // Timing selection (set as suggested by documentation)
			.CEBM(1'b1),          // chip enable for BIST
      .WEBM(1'b1)           // write enable for BIST
    );
  end else if (NumWords == 4096) begin // 16kiB
    TS1N65LPLL4096X32M8 sram_i (
			.BIST(1'b0),          // BIST disabled -> always in Normal Mode
      .AWT(1'b0),           // Asynchronous Write-Through to let output  pins  receive  the  value  from  input  pins  in  specified  time  delay  (regardless of clock) -> disabled
			.CLK(clk_i),          // clock
      .CEB(~req_i),         // chip enable active low
      .WEB(~we_i),          // write enable active low
			.A(addr_i),           // address
      .D(wdata_i),          // data to be written
      .BWEB(~bit_we),       // bit write-enable, active low
			.AM('0),              // address input for BIST
      .DM('0),              // data input for BIST
      .BWEBM(bist_bit_we),  // bit write enable for BIST
			.Q(rdata_o),          // data that is read 
			.TSEL(2'b01),         // Timing selection (set as suggested by documentation)
			.CEBM(1'b1),          // chip enable for BIST
      .WEBM(1'b1)           // write enable for BIST
    );
  end else if (NumWords == 8192) begin // 32kiB
    TS1N65LPLL8192X32M16 sram_i (
			.BIST(1'b0),          // BIST disabled -> always in Normal Mode
      .AWT(1'b0),           // Asynchronous Write-Through to let output  pins  receive  the  value  from  input  pins  in  specified  time  delay  (regardless of clock) -> disabled
			.CLK(clk_i),          // clock
      .CEB(~req_i),         // chip enable active low
      .WEB(~we_i),          // write enable active low
			.A(addr_i),           // address
      .D(wdata_i),          // data to be written
      .BWEB(~bit_we),       // bit write-enable, active low
			.AM('0),              // address input for BIST
      .DM('0),              // data input for BIST
      .BWEBM(bist_bit_we),  // bit write enable for BIST
			.Q(rdata_o),          // data that is read 
			.TSEL(2'b01),         // Timing selection (set as suggested by documentation)
			.CEBM(1'b1),          // chip enable for BIST
      .WEBM(1'b1)           // write enable for BIST
    );
  end
 endgenerate

endmodule