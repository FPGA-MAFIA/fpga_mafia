//-----------------------------------------------------------------------------
// Title            : fabric reference model software test tasks
// Project          : mafia_asap
//-----------------------------------------------------------------------------
// File             : fabric_ref_sw_tasks.vh
// Original Author  : Noam Rahat
// Code Owner       : Noam Rahat
// Created          : 8/2026
//-----------------------------------------------------------------------------
// Description :
// Program loading, run control and result checking for fabric_ref_top_tb.
// Included from inside the test bench module, same convention as
// fabric_ref_tasks.vh.
//-----------------------------------------------------------------------------

// =============================
// program loading
//
// Both gcc output files carry an @address directive, so $readmemh drops every
// byte at its absolute address. The same image is then copied into all nine
// tiles, which is exactly what issue #454 is about: one binary, nine cores.
//
// The image is zero filled first, so every byte a core can address is a real
// value rather than X. That matches an FPGA block RAM, which powers up at
// zero, and it matters for software: a core that spins on a shared flag until
// it turns non zero needs that flag to start out readably zero. Left as X the
// compare resolves unpredictably and the spin falls straight through.
// =============================
task automatic load_program(input string test);
    string dir;
    dir = {"../../../target/fabric_ref/tests/", test, "/gcc_files/"};

    foreach (image[i]) image[i] = 8'h00;

    $readmemh({dir, "inst_mem.sv"}, image);
    $readmemh({dir, "data_mem.sv"}, image);

    for (int t = 0; t < N_TILES; t++) begin
        for (int o = 0; o < MEM_BLOCK_SIZE; o++) begin
            dut.u_mem.imem_block.mem[t][o] = image[o];
            dut.u_mem.dmem_block.mem[t][o] = image[MEM_BLOCK_SIZE + o];
        end
    end
    $display("[INFO] loaded %s into all %0d tiles", test, N_TILES);
endtask

// =============================
// run control
// =============================
task automatic wait_for_all_tiles_done();
    while (tile_done !== {N_TILES{1'b1}}) begin
        @(posedge clk);
    end
    $display("[INFO] every tile reached its ebreak at time %0t", $time());
endtask

// =============================
// back door memory reads, used by the checkers
// =============================
function automatic logic [31:0] dmem_word(input int tile_idx, input logic [15:0] offset);
    return {dut.u_mem.dmem_block.mem[tile_idx][offset + 3],
            dut.u_mem.dmem_block.mem[tile_idx][offset + 2],
            dut.u_mem.dmem_block.mem[tile_idx][offset + 1],
            dut.u_mem.dmem_block.mem[tile_idx][offset + 0]};
endfunction

function automatic logic [31:0] vga_word(input logic [15:0] offset);
    return {dut.u_mem.vga_block.mem[0][offset + 3],
            dut.u_mem.vga_block.mem[0][offset + 2],
            dut.u_mem.vga_block.mem[0][offset + 1],
            dut.u_mem.vga_block.mem[0][offset + 0]};
endfunction

function automatic logic [7:0] vga_byte(input int offset);
    return dut.u_mem.vga_block.mem[0][offset];
endfunction

// =============================
// screen snapshot
//
// Same unpacking as print_vga_ref_screen in rv32i_ref_tasks.vh. The frame
// buffer is 640x480 with one bit per pixel, and four consecutive bytes belong
// to four different rows, so the walk is block of 320 bytes, then row within
// the block, then byte column, then bit.
// =============================
task automatic print_vga_ref_screen(input string test);
    integer fd;
    string  draw;
    fd = $fopen({"../../../target/fabric_ref/tests/", test, "/ref_screen.log"}, "w");
    if (!fd) begin
        $error("[FAIL] could not open ref_screen.log for %s", test);
        return;
    end
    for (int i = 0; i < SIZE_VGA_MEM; i += 320) begin        // blocks of 4 rows
        for (int j = 0; j < 4; j++) begin                    // row in the block
            for (int k = 0; k < 320; k += 4) begin           // byte column
                for (int l = 0; l < 8; l++) begin            // bit in the byte
                    draw = (dut.u_mem.vga_block.mem[0][i+k+j][l] === 1'b1) ? "x" : " ";
                    $fwrite(fd, "%s", draw);
                end
            end
            $fwrite(fd, "\n");
        end
    end
    $fclose(fd);
    $display("[INFO] screen snapshot written to target/fabric_ref/tests/%s/ref_screen.log", test);
endtask

// =============================
// checkers
// =============================
task automatic check_word(input string       check_name,
                          input logic [31:0] got,
                          input logic [31:0] exp);
    checks_run++;
    if (got !== exp) begin
        checks_failed++;
        $error("[FAIL] %s : got 0x%08h expected 0x%08h", check_name, got, exp);
    end
    else begin
        $display("[PASS] %s : 0x%08h", check_name, got);
    end
endtask

// The software checks its own assumptions and leaves a status in the last word of
// its scratch pad, and the offending value in the word before it. The codes are in
// tests/fabric_ref_sw.h.
localparam logic [31:0] SW_STATUS_PASS   = 32'h0000900D;
localparam logic [15:0] SW_DETAIL_OFFSET = 16'hFFF8;
localparam logic [15:0] SW_STATUS_OFFSET = 16'hFFFC;

task automatic check_sw_status();
    for (int p = 0; p < N_TILES; p++) begin
        if (dmem_word(p, SW_STATUS_OFFSET) !== SW_STATUS_PASS) begin
            $display("[INFO] tile 0x%02h software status 0x%08h, detail 0x%08h",
                     tile_id_from_idx(p),
                     dmem_word(p, SW_STATUS_OFFSET), dmem_word(p, SW_DETAIL_OFFSET));
        end
        check_word($sformatf("tile%0d_sw_status", p), dmem_word(p, SW_STATUS_OFFSET), SW_STATUS_PASS);
    end
endtask

// Every tile must have finished, and none of them by an unexpected route.
task automatic check_all_tiles_finished();
    check_word("all_tiles_reached_ebreak", {{(32-N_TILES){1'b0}}, tile_ebreak},
                                            {{(32-N_TILES){1'b0}}, {N_TILES{1'b1}}});
    check_word("no_tile_hit_an_ecall",     {{(32-N_TILES){1'b0}}, tile_ecall}, 32'b0);
    check_word("no_illegal_instruction",   {{(32-N_TILES){1'b0}}, tile_illegal}, 32'b0);
endtask

// =============================
// final status
// =============================
task automatic print_final_status(input string test);
    $display("=======================================================");
    if (checks_failed == 0) begin
        $display("[INFO] Test Passed - %s - %0d checks, 0 failures", test, checks_run);
    end
    else begin
        $error("Test failed - %s - %0d of %0d checks failed", test, checks_failed, checks_run);
    end
    $display("=======================================================");
endtask

// =============================
// per test checkers
// =============================
task automatic check_software(input string test);
    check_all_tiles_finished();
    check_sw_status();
    if (test == "fabric_alive") begin
        `include "fabric_alive_chk.sv"
    end
    else if (test == "non_local_rd_wr") begin
        `include "non_local_rd_wr_chk.sv"
    end
    else if (test == "dist_sum") begin
        `include "dist_sum_chk.sv"
    end
    else if (test == "vga_draw") begin
        `include "vga_draw_chk.sv"
    end
    else if (test == "vga_banner") begin
        `include "vga_banner_chk.sv"
    end
    else begin
        $error("[ERROR] : no checker for test %s", test);
    end
endtask
