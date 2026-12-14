// i2s_rx.v - the host side (what an ESP32/FPGA does): makes WS, reads SD.
// Synthesizable. SCK comes in from a clock divider or PLL.
//   frame = 64 SCK: cnt 0..31 -> WS low (left), 32..63 -> WS high (right)
//   data bits arrive at slot positions 1..24 (position 0 is a 1-SCK gap)
module i2s_rx (
    input  wire        sck,
    input  wire        sd,
    output reg         ws = 1'b1,
    output reg  signed [23:0] left  = 0,
    output reg  signed [23:0] right = 0,
    output reg         valid = 1'b0   // 1 for one SCK when a stereo frame is done
);
    reg [5:0]  cnt = 6'd63;
    reg [23:0] sh  = 0;
    wire [4:0] pos = cnt[4:0];

    always @(negedge sck) begin       // change WS on the falling edge
        cnt <= cnt + 6'd1;
        ws  <= (cnt + 6'd1) >= 6'd32; // i.e. bit 5 of the next count
    end

    always @(posedge sck) begin       // read SD on the rising edge
        valid <= 1'b0;
        if (pos >= 5'd1 && pos <= 5'd24) begin
            sh <= {sh[22:0], sd};
            if (pos == 5'd24) begin
                if (!cnt[5]) left <= {sh[22:0], sd};
                else begin right <= {sh[22:0], sd}; valid <= 1'b1; end
            end
        end
    end
endmodule
