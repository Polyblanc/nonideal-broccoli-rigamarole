// tb.v - two microphones (left + right) on one SD wire, read by i2s_rx.
//   iverilog -o sim tb.v inmp441.v i2s_rx.v && vvp sim
// Open waves.vcd in GTKWave to see every edge.
`timescale 1ns/1ps
module tb;
    parameter N = 480;               // must match the number of lines in sound.hex
    localparam STARTUP_FRAMES = 4;
    reg  sck = 0;
    wire ws, sd, valid;
    wire signed [23:0] left, right;

    pulldown (sd);                       // the 100k resistor on the board

    always #488 sck = ~sck;              // ~1.024 MHz SCK -> 16 kHz frames

    inmp441 #(.N(N), .STARTUP_SCK(STARTUP_FRAMES*64)) micL (.sck(sck), .ws(ws), .lr(1'b0), .sd(sd));
    inmp441 #(.N(N), .STARTUP_SCK(STARTUP_FRAMES*64)) micR (.sck(sck), .ws(ws), .lr(1'b1), .sd(sd));
    i2s_rx host (.sck(sck), .sd(sd), .ws(ws), .left(left), .right(right), .valid(valid));

    reg [23:0] expect_mem [0:N-1];
    integer frame = 0, got = 0, errors = 0;
    initial begin
        $readmemh("sound.hex", expect_mem);
        $dumpfile("waves.vcd");
        $dumpvars(0, tb);
    end

    always @(posedge sck) if (sd === 1'bx) begin
        $display("BUS FIGHT at %t", $time); errors = errors + 1;
    end

    always @(posedge valid) begin
        if (frame >= STARTUP_FRAMES && got < N) begin
            if (left !== expect_mem[got] || right !== expect_mem[got]) begin
                if (errors < 10) $display("frame %0d: sent %h got L=%h R=%h", got, expect_mem[got], left, right);
                errors = errors + 1;
            end
            got = got + 1;
        end
        frame = frame + 1;
        if (got == N) begin
            $display("frames checked: %0d of %0d, errors: %0d", got, N, errors);
            if (errors == 0) $display("PASS"); else $display("FAIL");
            $finish;
        end
    end
endmodule
