// inmp441.v - behavioural model of the INMP441 I2S microphone's digital side.
//
// Same state machine as c/inmp441.c, written as hardware:
//   * the only clock is SCK, which comes from the host
//   * on the RISING edge we sample WS          (inputs are read on rising)
//   * on the FALLING edge we move SD to the next bit (outputs change on falling)
//   * SD is 1'bz (released) whenever it is not our turn; the board needs a
//     pull-down so the released wire reads 0.
//
// In the real chip the sample comes from a sigma-delta ADC and decimation
// filter. Here it comes from a ROM loaded with $readmemh (see sound.hex).
module inmp441 #(
    parameter MEMFILE     = "sound.hex",
    parameter N           = 480,     // number of samples in MEMFILE
    parameter STARTUP_SCK = 256      // SCK cycles of zeros after power-up
) (
    input  wire sck,
    input  wire ws,
    input  wire lr,     // tie to 0 (left) or 1 (right)
    output wire sd
);
    reg [23:0] rom [0:N-1];
    initial $readmemh(MEMFILE, rom);

    reg        ws_seen = 1'b1;   // WS at the last rising edge
    reg        ws_prev = 1'b1;   // WS at the rising edge before that
    reg        driving = 1'b0;   // do we own SD in this slot?
    reg [4:0]  bitn    = 5'd31;  // bit number in the slot, 0..31
    reg [23:0] shift   = 24'd0;  // MSB (shift[23]) is what we put on SD
    reg [31:0] sck_count = 0;
    integer    idx = 0;          // which ROM sample is next

    // ---- rising edge: look at WS ----
    always @(posedge sck) begin
        ws_prev   <= ws_seen;
        ws_seen   <= ws;
        sck_count <= sck_count + 1;
    end

    // ---- falling edge: move SD ----
    always @(negedge sck) begin
        if (ws_seen != ws_prev) begin              // a new slot starts
            bitn    <= 5'd0;
            driving <= (ws_seen == lr);
            if (ws_seen == lr) begin
                if (sck_count >= STARTUP_SCK && idx < N) begin
                    shift <= rom[idx];
                    idx   <= idx + 1;
                end else
                    shift <= 24'd0;
            end
        end else begin
            if (bitn != 5'd31) bitn <= bitn + 5'd1;
            shift <= {shift[22:0], 1'b0};          // next bit moves to the top
        end
    end

    assign sd = (driving && bitn < 5'd24) ? shift[23] : 1'bz;
endmodule
