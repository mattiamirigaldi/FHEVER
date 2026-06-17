// Copyright 2022 OpenHW Group
// Solderpad Hardware License, Version 2.1, see LICENSE.md for details.
// SPDX-License-Identifier: Apache-2.0 WITH SHL-2.1

module x_heep_system
  import obi_pkg::*;
  import reg_pkg::*;
  import fifo_pkg::*;
  import vproc_pkg::*;
#(
    parameter COREV_PULP = 0,
    parameter FPU = 0,
    parameter ZFINX = 0,
    parameter EXT_XBAR_NMASTER = 0,
    parameter X_EXT = 0,  // eXtension interface in cv32e40x
    parameter AO_SPC_NUM = 0,
    //do not touch these parameters
    parameter AO_SPC_NUM_RND = AO_SPC_NUM == 0 ? 0 : AO_SPC_NUM - 1,
    parameter EXT_XBAR_NMASTER_RND = EXT_XBAR_NMASTER == 0 ? 1 : EXT_XBAR_NMASTER,
    parameter EXT_DOMAINS_RND = core_v_mini_mcu_pkg::EXTERNAL_DOMAINS == 0 ? 1 : core_v_mini_mcu_pkg::EXTERNAL_DOMAINS,
    parameter NEXT_INT_RND = core_v_mini_mcu_pkg::NEXT_INT == 0 ? 1 : core_v_mini_mcu_pkg::NEXT_INT

) (
    input logic [NEXT_INT_RND-1:0] intr_vector_ext_i,
    input logic intr_ext_peripheral_i,

    input  obi_req_t  [EXT_XBAR_NMASTER_RND-1:0] ext_xbar_master_req_i,
    output obi_resp_t [EXT_XBAR_NMASTER_RND-1:0] ext_xbar_master_resp_o,

    // External slave ports
    output obi_req_t  ext_core_instr_req_o,
    input  obi_resp_t ext_core_instr_resp_i,
    output obi_req_t  ext_core_data_req_o,
    input  obi_resp_t ext_core_data_resp_i,
    output obi_req_t  ext_debug_master_req_o,
    input  obi_resp_t ext_debug_master_resp_i,
    output obi_req_t  [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_read_req_o,
    input  obi_resp_t [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_read_resp_i,
    output obi_req_t  [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_write_req_o,
    input  obi_resp_t [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_write_resp_i,
    output obi_req_t  [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_addr_req_o,
    input  obi_resp_t [core_v_mini_mcu_pkg::DMA_NUM_MASTER_PORTS-1:0] ext_dma_addr_resp_i,

    output fifo_req_t [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] hw_fifo_req_o,
    input fifo_resp_t [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] hw_fifo_resp_i,

    input reg_req_t  [AO_SPC_NUM_RND:0] ext_ao_peripheral_req_i,
    output reg_rsp_t [AO_SPC_NUM_RND:0] ext_ao_peripheral_resp_o,
    
    output reg_req_t ext_peripheral_slave_req_o,
    input  reg_rsp_t ext_peripheral_slave_resp_i,

    output logic [EXT_DOMAINS_RND-1:0] external_subsystem_powergate_switch_no,
    input  logic [EXT_DOMAINS_RND-1:0] external_subsystem_powergate_switch_ack_ni,
    output logic [EXT_DOMAINS_RND-1:0] external_subsystem_powergate_iso_no,
    output logic [EXT_DOMAINS_RND-1:0] external_subsystem_rst_no,
    output logic [EXT_DOMAINS_RND-1:0] external_ram_banks_set_retentive_no,
    output logic [EXT_DOMAINS_RND-1:0] external_subsystem_clkgate_en_no,

    output logic [31:0] exit_value_o,

    input logic [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] ext_dma_slot_tx_i,
    input logic [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] ext_dma_slot_rx_i,
    input logic [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] ext_dma_stop_i,
    input logic [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] hw_fifo_done_i,

    // eXtension interface
    //if_xif.cpu_compressed xif_compressed_if,
    //if_xif.cpu_issue      xif_issue_if,
    //if_xif.cpu_commit     xif_commit_if,
    //if_xif.cpu_mem        xif_mem_if,
    //if_xif.cpu_mem_result xif_mem_result_if,
    //if_xif.cpu_result     xif_result_if,

    // External SPC interface
    output logic [core_v_mini_mcu_pkg::DMA_CH_NUM-1:0] dma_done_o,

% for pad in total_pad_list:
${pad.x_heep_system_interface}
% endfor
);

  import core_v_mini_mcu_pkg::*;


  localparam EXT_HARTS = 0;

  //do not touch these parameter
  localparam EXT_HARTS_RND = EXT_HARTS == 0 ? 1 : EXT_HARTS;


  logic [EXT_HARTS_RND-1:0] ext_debug_req;
  logic ext_cpu_subsystem_rst_n;
  logic ext_debug_reset_n;

  // PM signals
  logic cpu_subsystem_powergate_switch_n;
  logic cpu_subsystem_powergate_switch_ack_n;
  logic peripheral_subsystem_powergate_switch_n;
  logic peripheral_subsystem_powergate_switch_ack_n;

  // PAD controller
  reg_req_t pad_req;
  reg_rsp_t pad_resp;
% if pads_attributes != None:
  logic [core_v_mini_mcu_pkg::NUM_PAD-1:0][${pads_attributes['bits']}] pad_attributes;
% endif
 % if total_pad_muxed > 0:
  logic [core_v_mini_mcu_pkg::NUM_PAD-1:0][${max_total_pad_mux_bitlengh-1}:0] pad_muxes;
% endif

  logic rst_ngen;

  // Instantiate if_xif with parameters matching cv32e40px_top configuration
  // Explicitely defined otherwise cv32e40px uses default X_NUM_RS=3 (3 source registers)
  if_xif #(
    .X_NUM_RS(3),
    .X_ID_WIDTH(4),
    .X_MEM_WIDTH(32),
    .X_RFR_WIDTH(32),
    .X_RFW_WIDTH(32),
    .X_MISA(32'h0),
    .X_ECS_XS(2'h0)
  ) host_xif ();

  vproc_xif #(
     .X_NUM_RS    ( 3    ),
     .X_ID_WIDTH  ( 4  ),
     .X_MEM_WIDTH ( 32      ),
     .X_RFR_WIDTH ( 32 ),
     .X_RFW_WIDTH ( 32 ),
     .X_MISA      ( 0      )
  ) vcore_xif ();

  //input, output pins from core_v_mini_mcu
% for pad in total_pad_list:
${pad.internal_signals}
% endfor

`ifdef FPGA_SYNTHESIS
  assign cpu_subsystem_powergate_switch_ack_n = cpu_subsystem_powergate_switch_n;
  assign peripheral_subsystem_powergate_switch_ack_n = peripheral_subsystem_powergate_switch_n;
`endif

  core_v_mini_mcu #(
    .COREV_PULP(COREV_PULP),
    .FPU(FPU),
    .ZFINX(ZFINX),
    .EXT_XBAR_NMASTER(EXT_XBAR_NMASTER),
    .X_EXT(X_EXT),
    .AO_SPC_NUM(AO_SPC_NUM),
    .EXT_HARTS(EXT_HARTS)
  ) core_v_mini_mcu_i (

    .rst_ni(rst_ngen),
% for pad in pad_list:
${pad.core_v_mini_mcu_bonding}
% endfor
    .intr_vector_ext_i,
    .intr_ext_peripheral_i,
    .xif_compressed_if(host_xif.cpu_compressed),
    .xif_issue_if(host_xif.cpu_issue),
    .xif_commit_if(host_xif.cpu_commit),
    .xif_mem_if(host_xif.cpu_mem),
    .xif_mem_result_if(host_xif.cpu_mem_result),
    .xif_result_if(host_xif.cpu_result),
    .pad_req_o(pad_req),
    .pad_resp_i(pad_resp),
    .ext_xbar_master_req_i,
    .ext_xbar_master_resp_o,
    .ext_ao_peripheral_slave_req_i(ext_ao_peripheral_req_i),
    .ext_ao_peripheral_slave_resp_o(ext_ao_peripheral_resp_o),
    .ext_core_instr_req_o,
    .ext_core_instr_resp_i,
    .ext_core_data_req_o,
    .ext_core_data_resp_i,
    .ext_debug_master_req_o,
    .ext_debug_master_resp_i,
    .ext_dma_read_req_o,
    .ext_dma_read_resp_i,
    .ext_dma_write_req_o,
    .ext_dma_write_resp_i,
    .ext_dma_addr_req_o,
    .ext_dma_addr_resp_i,
    .hw_fifo_done_i,
    .ext_dma_stop_i,
    .hw_fifo_req_o,
    .hw_fifo_resp_i,
    .ext_peripheral_slave_req_o,
    .ext_peripheral_slave_resp_i,
    .ext_debug_req_o(ext_debug_req),
    .ext_debug_reset_no(ext_debug_reset_n),
    .cpu_subsystem_powergate_switch_no(cpu_subsystem_powergate_switch_n),
    .cpu_subsystem_powergate_switch_ack_ni(cpu_subsystem_powergate_switch_ack_n),
    .peripheral_subsystem_powergate_switch_no(peripheral_subsystem_powergate_switch_n),
    .peripheral_subsystem_powergate_switch_ack_ni(peripheral_subsystem_powergate_switch_ack_n),
    .external_subsystem_powergate_switch_no,
    .external_subsystem_powergate_switch_ack_ni,
    .external_subsystem_powergate_iso_no,
    .external_subsystem_rst_no,
    .ext_cpu_subsystem_rst_no(ext_cpu_subsystem_rst_n),
    .external_ram_banks_set_retentive_no,
    .external_subsystem_clkgate_en_no,
    .exit_value_o,
    .ext_dma_slot_tx_i,
    .ext_dma_slot_rx_i,
    .dma_done_o
  );

  vproc_core #(
    .XIF_ID_W           (4),
    .XIF_MEM_W          (32),
    .DONT_CARE_ZERO     (1'b1)
) v_core (
    .clk_i              (clk_in_x),
    .rst_ni             (rst_ngen),

    .xif_issue_if       (vcore_xif.coproc_issue),
    .xif_commit_if      (vcore_xif.coproc_commit),
    .xif_mem_if         (vcore_xif.coproc_mem),
    .xif_memres_if      (vcore_xif.coproc_mem_result),
    .xif_result_if      (vcore_xif.coproc_result),

    .pending_load_o     (),
    .pending_store_o    (),

    .csr_vtype_o        (),
    .csr_vl_o           (),
    .csr_vlenb_o        (),
    .csr_vstart_o       (),
    .csr_vstart_i       (),
    .csr_vstart_set_i   (),
    .csr_vxrm_o         (),
    .csr_vxrm_i         (),
    .csr_vxrm_set_i     (),
    .csr_vxsat_o        (),
    .csr_vxsat_i        (),
    .csr_vxsat_set_i    (),

    .pend_vreg_wr_map_o ()
);
// XIF issue one-entry buffer: breaks combinational loop CPU <-> Vicuna
logic issue_buf_valid_q;
logic [31:0] issue_instr_q;
logic [1:0]  issue_mode_q;
logic [3:0]  issue_id_q;
logic [2:0][31:0] issue_rs_q;
logic [2:0] issue_rs_valid_q;

logic issue_fire;

assign issue_fire = issue_buf_valid_q & host_xif.issue_valid & vcore_xif.issue_ready;

always_ff @(posedge clk_i or negedge rst_ni) begin
  if (!rst_ni) begin
    issue_buf_valid_q <= 1'b0;
    issue_instr_q     <= '0;
    issue_mode_q      <= '0;
    issue_id_q        <= '0;
    issue_rs_q        <= '0;
    issue_rs_valid_q  <= '0;
  end else begin
    if (!issue_buf_valid_q && host_xif.issue_valid) begin
      issue_buf_valid_q <= 1'b1;
      issue_instr_q     <= host_xif.issue_req.instr;
      issue_mode_q      <= host_xif.issue_req.mode;
      issue_id_q        <= host_xif.issue_req.id;
      issue_rs_q        <= host_xif.issue_req.rs;
      issue_rs_valid_q  <= host_xif.issue_req.rs_valid;
    end else if (issue_fire) begin
      issue_buf_valid_q <= 1'b0;
    end
  end
end

assign vcore_xif.issue_valid         = issue_buf_valid_q & host_xif.issue_valid;
assign host_xif.issue_ready          = issue_fire;

assign vcore_xif.issue_req.instr     = issue_instr_q;
assign vcore_xif.issue_req.mode      = issue_mode_q;
assign vcore_xif.issue_req.id        = issue_id_q;
assign vcore_xif.issue_req.rs        = issue_rs_q;
assign vcore_xif.issue_req.rs_valid  = issue_rs_valid_q;

assign host_xif.issue_resp.accept    = issue_fire ? vcore_xif.issue_resp.accept    : 1'b0;
assign host_xif.issue_resp.writeback = issue_fire ? vcore_xif.issue_resp.writeback : 1'b0;
assign host_xif.issue_resp.dualwrite = issue_fire ? vcore_xif.issue_resp.dualwrite : 1'b0;
assign host_xif.issue_resp.dualread  = issue_fire ? vcore_xif.issue_resp.dualread  : '0;
assign host_xif.issue_resp.loadstore = issue_fire ? vcore_xif.issue_resp.loadstore : 1'b0;
assign host_xif.issue_resp.exc       = issue_fire ? vcore_xif.issue_resp.exc       : 1'b0;

assign vcore_xif.commit_valid       = host_xif.commit_valid;
assign vcore_xif.commit.id          = host_xif.commit.id;
assign vcore_xif.commit.commit_kill = host_xif.commit.commit_kill;

// XIF result one-entry buffer: breaks combinational loop Vicuna result_if <-> CV32E40X result_ready/result_source
logic        result_buf_valid_q;
logic [3:0]  result_id_q;
logic [31:0] result_data_q;
logic [4:0]  result_rd_q;
logic [0:0]  result_we_q;
logic        result_exc_q;
logic [5:0]  result_exccode_q;
logic        result_err_q;
logic        result_dbg_q;

assign vcore_xif.result_ready = !result_buf_valid_q || host_xif.result_ready;

always_ff @(posedge clk_i or negedge rst_ni) begin
  if (!rst_ni) begin
    result_buf_valid_q <= 1'b0;
    result_id_q        <= '0;
    result_data_q      <= '0;
    result_rd_q        <= '0;
    result_we_q        <= '0;
    result_exc_q       <= 1'b0;
    result_exccode_q   <= '0;
    result_err_q       <= 1'b0;
    result_dbg_q       <= 1'b0;
  end else begin
    if (vcore_xif.result_ready) begin
      result_buf_valid_q <= vcore_xif.result_valid;
      result_id_q        <= vcore_xif.result.id;
      result_data_q      <= vcore_xif.result.data;
      result_rd_q        <= vcore_xif.result.rd;
      result_we_q        <= vcore_xif.result.we;
      result_exc_q       <= vcore_xif.result.exc;
      result_exccode_q   <= vcore_xif.result.exccode;
      result_err_q       <= vcore_xif.result.err;
      result_dbg_q       <= vcore_xif.result.dbg;
    end
  end
end

assign host_xif.result_valid   = result_buf_valid_q;
assign host_xif.result.id      = result_id_q;
assign host_xif.result.data    = result_data_q;
assign host_xif.result.rd      = result_rd_q;
assign host_xif.result.we      = result_we_q;
assign host_xif.result.exc     = result_exc_q;
assign host_xif.result.exccode = result_exccode_q;
assign host_xif.result.err     = result_err_q;
assign host_xif.result.dbg     = result_dbg_q;

assign host_xif.mem_valid         = vcore_xif.mem_valid;
assign vcore_xif.mem_ready        = host_xif.mem_ready;
assign host_xif.mem_req.id        = vcore_xif.mem_req.id;
assign host_xif.mem_req.addr      = vcore_xif.mem_req.addr;
assign host_xif.mem_req.mode      = vcore_xif.mem_req.mode;
assign host_xif.mem_req.we        = vcore_xif.mem_req.we;
assign host_xif.mem_req.size      = vcore_xif.mem_req.size;
assign host_xif.mem_req.be        = vcore_xif.mem_req.be;
assign host_xif.mem_req.attr      = vcore_xif.mem_req.attr;
assign host_xif.mem_req.wdata     = vcore_xif.mem_req.wdata;
assign host_xif.mem_req.last      = vcore_xif.mem_req.last;
assign host_xif.mem_req.spec      = vcore_xif.mem_req.spec;
assign vcore_xif.mem_resp.exc     = host_xif.mem_resp.exc;
assign vcore_xif.mem_resp.exccode = host_xif.mem_resp.exccode;
assign vcore_xif.mem_resp.dbg     = host_xif.mem_resp.dbg;
assign vcore_xif.mem_result_valid = host_xif.mem_result_valid;
assign vcore_xif.mem_result.id    = host_xif.mem_result.id;
assign vcore_xif.mem_result.rdata = host_xif.mem_result.rdata;
assign vcore_xif.mem_result.err   = host_xif.mem_result.err;
assign vcore_xif.mem_result.dbg   = host_xif.mem_result.dbg;


  pad_ring pad_ring_i (
% for pad in total_pad_list:
${pad.pad_ring_bonding_bonding}
% endfor
% if pads_attributes != None:
    .pad_attributes_i(pad_attributes)
% else:
    .pad_attributes_i('0)
% endif
  );

${pad_constant_driver_assign}

${pad_mux_process}

  pad_control #(
      .reg_req_t(reg_pkg::reg_req_t),
      .reg_rsp_t(reg_pkg::reg_rsp_t),
      .NUM_PAD  (core_v_mini_mcu_pkg::NUM_PAD)
  ) pad_control_i (
      .clk_i(clk_in_x),
      .rst_ni(rst_ngen),
      .reg_req_i(pad_req),
      .reg_rsp_o(pad_resp)
% if total_pad_muxed > 0 or pads_attributes != None:
      ,
% endif
% if pads_attributes != None:
      .pad_attributes_o(pad_attributes)
% if total_pad_muxed > 0:
      ,
% endif
% endif
% if total_pad_muxed > 0:
      .pad_muxes_o(pad_muxes)
% endif
  );

  rstgen rstgen_i (
    .clk_i(clk_in_x),
    .rst_ni(rst_nin_x),
    .test_mode_i(1'b0),
    .rst_no(rst_ngen),
    .init_no()
  );


endmodule  // x_heep_system
